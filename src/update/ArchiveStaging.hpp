#pragma once
#include "ArchiveApi.hpp"
#include "UpdatePackage.hpp"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryFile>
#include <map>
#include <memory>
#include <zlib.h>
#ifdef Q_OS_MACOS
#include <unistd.h>
#endif

namespace desktop {
inline constexpr qint64 engineArchiveLimit = 128 * 1024 * 1024;
inline constexpr qint64 desktopArchiveLimit = 1536LL * 1024 * 1024;

inline bool safeArchivePath(const QString& path) {
    static const QRegularExpression portable("\\A[A-Za-z0-9_.+@ -]+(?:/[A-Za-z0-9_.+@ -]+)*\\z");
    static const QRegularExpression reserved(
        "\\A(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:[.]|\\z)",
        QRegularExpression::CaseInsensitiveOption);
    if (path.size() > 512 || !portable.match(path).hasMatch()) return false;
    for (const auto& part : path.split('/')) {
        if (part.size() > 128 || part.startsWith(' ') || part.endsWith(' ') ||
            part.endsWith('.') || reserved.match(part).hasMatch()) return false;
    }
    return true;
}

inline bool desktopArchivePath(const QString& path) {
    const auto top = path.section('/', 0, 0);
    const auto leaf = path.section('/', -1).toLower();
#ifdef Q_OS_MACOS
    if (path == "RomM-On-Demand Desktop.app/Contents/Frameworks/libromm.1.dylib") return true;
#endif
    if (leaf == "romm.dll" || leaf.startsWith("libromm.") || leaf.endsWith(".previous"))
        return false;
#ifdef Q_OS_MACOS
    return path.startsWith("RomM-On-Demand Desktop.app/Contents/") ||
           path == "Contents/MacOS/romm-on-demand-desktop";
#elif defined(Q_OS_WIN)
    static const QSet<QString> directories{
        "generic", "iconengines", "imageformats", "networkinformation", "platforms",
        "styles", "tls", "translations", "licenses"};
    return directories.contains(top) || (!path.contains('/') &&
        (path == "romm-on-demand-desktop.exe" || path == "romm-engine-maintenance.exe" ||
         path == "romm-on-demand-desktop.ico" || path == "qt.conf" || leaf.endsWith(".dll")));
#else
    return path == "bin/romm-on-demand-desktop" || path == "bin/romm-engine-maintenance" ||
           path == "bin/qt.conf" || path == "romm-on-demand-desktop.svg" ||
           path == "romm-on-demand-desktop.desktop" || path.startsWith("lib/") || path.startsWith("plugins/") ||
           path.startsWith("share/") || path.startsWith("licenses/");
#endif
}

// Inflate before parsing tar so headers, extensions, padding and file data
// all count toward the same decompression limit.
inline void inflateArchive(QFile& input, QTemporaryFile& output, qint64 maximum) {
    z_stream stream{};
    if (inflateInit2(&stream, MAX_WBITS + 16) != Z_OK)
        throw std::runtime_error("Cannot initialize gzip staging");
    struct EndStream { z_stream& stream; ~EndStream() { inflateEnd(&stream); } } guard{stream};
    QByteArray compressed(65536, '\0');
    QByteArray expanded(65536, '\0');
    qint64 total = 0;
    for (;;) {
        if (!stream.avail_in) {
            const auto size = input.read(compressed.data(), compressed.size());
            if (size <= 0) throw std::runtime_error("Truncated gzip archive");
            stream.next_in = reinterpret_cast<Bytef*>(compressed.data());
            stream.avail_in = static_cast<uInt>(size);
        }
        stream.next_out = reinterpret_cast<Bytef*>(expanded.data());
        stream.avail_out = static_cast<uInt>(expanded.size());
        const auto result = inflate(&stream, Z_NO_FLUSH);
        const auto available = expanded.size() - stream.avail_out;
        if (available > maximum - total || output.write(expanded.constData(), available) != available)
            throw std::runtime_error("Expanded archive exceeds its limit or cannot be written");
        total += available;
        if (result == Z_STREAM_END && !stream.avail_in && input.atEnd()) break;
        if (result != Z_OK) throw std::runtime_error("Invalid gzip archive");
    }
    if (!output.flush()) throw std::runtime_error("Cannot flush expanded archive");
}

inline void extractUpdateArchive(const UpdatePackage& package, const QString& source,
                                 const QString& destination,
                                 qint64 maximum = desktopArchiveLimit) {
    const bool engine = package.component == "engine";
    if (engine) maximum = qMin(maximum, engineArchiveLimit);
    if (package.format != "tar.gz" || QFileInfo(source).isSymLink() ||
        !package.verify(source) || QFileInfo(destination).canonicalFilePath() != destination ||
        !QDir(destination).entryList(QDir::AllEntries | QDir::Hidden | QDir::System |
                                    QDir::NoDotAndDotDot).isEmpty())
        throw std::runtime_error("Invalid archive or extraction directory");
    QFile input(source);
    QTemporaryFile tar(QDir(destination).filePath(".expanded-XXXXXX"));
    if (!input.open(QIODevice::ReadOnly) || !tar.open())
        throw std::runtime_error("Cannot open archive staging files");
    inflateArchive(input, tar, maximum);
    tar.close();

    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    if (!reader || archive_read_support_format_tar(reader.get()) != ARCHIVE_OK ||
        archive_read_open_filename(reader.get(), QFile::encodeName(tar.fileName()).constData(),
                                   65536) != ARCHIVE_OK)
        throw std::runtime_error("Cannot open expanded tar archive");

    QSet<QString> seen, verified;
    QHash<QString, QString> pathCase;
    std::map<QString, QString> links;
    archive_entry* entry = nullptr;
    int status;
    int count = 0;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        const auto type = archive_entry_filetype(entry);
        const char* name = archive_entry_pathname(entry);
        auto path = name ? QString::fromUtf8(name) : QString{};
        if (type == AE_IFDIR && path.endsWith('/')) path.chop(1);
        if (++count > 4096 || !safeArchivePath(path) || seen.contains(path) ||
            archive_entry_hardlink(entry) || archive_entry_sparse_count(entry) > 0)
            throw std::runtime_error("Unsafe or duplicate archive entry");
        seen.insert(path);
        for (auto part = path; part != "."; part = QFileInfo(part).path()) {
            const auto folded = part.toCaseFolded();
            if (pathCase.contains(folded) && pathCase.value(folded) != part)
                throw std::runtime_error("Conflicting archive paths");
            pathCase.insert(folded, part);
        }
        const auto size = archive_entry_size(entry);
        if (size < 0 || size > maximum)
            throw std::runtime_error("Invalid expanded entry size");
        const auto output = QDir(destination).filePath(path);
        const auto identity = package.files.value(path).toObject();
        if (type == AE_IFDIR) {
            const auto prefix = path + '/';
            bool allowed = engine && path == "licenses";
            for (auto it = package.files.begin(); !allowed && it != package.files.end(); ++it)
                allowed = it.key().startsWith(prefix);
            if (!allowed || size != 0 || !QDir().mkpath(output))
                throw std::runtime_error("Unexpected archive directory");
            continue;
        }
        if (engine) {
            const bool notice = path.startsWith("licenses/") && path.count('/') == 1 &&
                (path.endsWith(".txt", Qt::CaseInsensitive) ||
                 path.endsWith(".md", Qt::CaseInsensitive) ||
                 QFileInfo(path).fileName().startsWith("LICENSE") ||
                 QFileInfo(path).fileName().startsWith("COPYING") ||
                 QFileInfo(path).fileName().startsWith("NOTICE"));
            if (type != AE_IFREG || (identity.isEmpty() &&
                ((!notice && path != "engine.json") || size > (path == "engine.json" ? 4096 : 1048576))))
                throw std::runtime_error("Unexpected engine archive entry");
        } else if (!desktopArchivePath(path) || identity.isEmpty()) {
            throw std::runtime_error("Unexpected desktop archive entry");
        }
        if (type == AE_IFLNK) {
#ifdef Q_OS_MACOS
            const auto target = QString::fromUtf8(archive_entry_symlink(entry));
            const auto resolved = QDir::cleanPath(QFileInfo(path).path() + "/" + target);
            if (engine || size != 0 || !path.startsWith("RomM-On-Demand Desktop.app/Contents/Frameworks/") ||
                target.isEmpty() || QDir::isAbsolutePath(target) ||
                !resolved.startsWith("RomM-On-Demand Desktop.app/Contents/Frameworks/") ||
                !safeArchivePath(resolved) || identity.value("link").toString() != target)
                throw std::runtime_error("Unsafe framework link");
            links.emplace(path, target);
            verified.insert(path);
            continue;
#else
            throw std::runtime_error("Unexpected archive link");
#endif
        }
        if (type != AE_IFREG || identity.contains("link"))
            throw std::runtime_error("Unexpected archive file type");
        if (!identity.isEmpty() && UpdatePackage::fileIdentity(identity).size != size)
            throw std::runtime_error("Archive entry size differs from signed inventory");
        if (!QDir().mkpath(QFileInfo(output).absolutePath()))
            throw std::runtime_error("Conflicting archive entry");
        QFile file(output);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            throw std::runtime_error("Cannot stage archive entry");
        QByteArray buffer(65536, '\0');
        qint64 total = 0;
        for (;;) {
            const auto received = archive_read_data(reader.get(), buffer.data(), buffer.size());
            if (!received) break;
            if (received < 0 || received > size - total || file.write(buffer.constData(), received) != received)
                throw std::runtime_error("Cannot read complete archive entry");
            total += received;
        }
        if (!file.flush() || total != size)
            throw std::runtime_error("Truncated archive entry");
        auto permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                           QFileDevice::ReadGroup | QFileDevice::ReadOther;
        if (identity.value("executable").toBool())
            permissions |= QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther;
        if (!file.setPermissions(permissions))
            throw std::runtime_error("Cannot set staged file permissions");
        file.close();
        if (!identity.isEmpty()) {
            if (!UpdatePackage::fileIdentity(identity).verify(output))
                throw std::runtime_error("Extracted component differs from signed inventory");
            verified.insert(path);
        }
    }
    if (status != ARCHIVE_EOF || verified.size() != package.files.size())
        throw std::runtime_error("Malformed archive or incomplete signed inventory");
#ifdef Q_OS_MACOS
    for (const auto& [path, target] : links) {
        const auto output = QDir(destination).filePath(path);
        const auto parent = QFileInfo(output).absolutePath();
        if (!QDir().mkpath(parent) || QFileInfo(parent).canonicalFilePath() != parent ||
            QFileInfo::exists(output) || ::symlink(QFile::encodeName(target).constData(), QFile::encodeName(output).constData()) != 0)
            throw std::runtime_error("Conflicting framework link");
    }
    for (const auto& [path, target] : links) {
        if (!QFileInfo(QDir(destination).filePath(path)).canonicalFilePath().startsWith(
                destination + "/RomM-On-Demand Desktop.app/Contents/Frameworks/"))
            throw std::runtime_error("Unresolved or escaping framework link");
    }
#endif
    if (engine) {
        QFile metadata(QDir(destination).filePath("engine.json"));
        if (!metadata.open(QIODevice::ReadOnly) || !seen.contains("licenses/RomM-Engine.txt"))
            throw std::runtime_error("Engine metadata or license is missing");
        const auto object = QJsonDocument::fromJson(metadata.readAll()).object();
        if (object.value("version").toString() != package.version ||
            object.value("abi").toDouble() != 1 ||
            object.value("source_commit").toString() != package.sourceCommit ||
            object.value("platform").toString() != UpdatePackage::platform())
            throw std::runtime_error("Engine metadata differs from authenticated manifest");
    }
}
}
