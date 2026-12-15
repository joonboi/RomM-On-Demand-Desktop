#pragma once
#include "ArchiveStaging.hpp"
#include "EngineReplacement.hpp"
#include "RemoteStaging.hpp"
#include <QJsonArray>

namespace desktop {
inline QString engineRelativePath() {
#ifdef Q_OS_WIN
    return "romm.dll";
#elif defined(Q_OS_MACOS)
    return "Contents/Frameworks/libromm.1.dylib";
#else
    return "lib/libromm.so.1";
#endif
}

inline QJsonObject identifyFile(const QString& path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (QFileInfo(path).isSymLink() || !QFileInfo(path).isFile() ||
        !file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        throw std::runtime_error("Cannot identify installed component file");
    return {{"size", QJsonValue(file.size())}, {"sha256", QString::fromLatin1(hash.result().toHex())},
            {"permissions", static_cast<int>(file.permissions())}};
}

class UpdateTransaction {
    QString root_;
    QString journal_;

    QString target(const QString& relative, bool engine) const {
        if (!safeArchivePath(relative) ||
            (engine ? relative != engineRelativePath() : !desktopArchivePath(relative)))
            throw std::runtime_error("Unexpected transaction path");
        const auto file = QDir(root_).filePath(relative);
        for (auto directory = QFileInfo(file).absolutePath(); directory != root_;
             directory = QFileInfo(directory).absolutePath()) {
            const QFileInfo parent(directory);
            if (parent.isSymLink() || (parent.exists() && parent.canonicalFilePath() != directory))
                throw std::runtime_error("Unsafe transaction directory");
        }
        if (QFileInfo(file).isSymLink() || QFileInfo(file + ".previous").isSymLink())
            throw std::runtime_error("Unsafe transaction file");
        return file;
    }

    static bool matches(const QString& file, const QJsonObject& identity) {
        return !identity.isEmpty() && !QFileInfo(file).isSymLink() && QFileInfo(file).isFile() &&
               UpdatePackage::fileIdentity(identity).verify(file);
    }

    void write(const QJsonObject& state) const {
        writeUpdateMetadata(journal_, QJsonDocument(state).toJson(QJsonDocument::Compact));
    }

public:
    explicit UpdateTransaction(const QString& root)
        : root_(root), journal_(QDir(root).filePath(".romm-update-transaction.json")) {
        if (QFileInfo(root_).canonicalFilePath() != root_)
            throw std::runtime_error("Unsafe transaction root");
    }

    void recover() const {
        if (QFileInfo(journal_).isSymLink())
            throw std::runtime_error("Unsafe update journal");
        QFile journal(journal_);
        if (!journal.exists()) return;
        if (!journal.open(QIODevice::ReadOnly) || journal.size() > 4 * 1024 * 1024)
            throw std::runtime_error("Cannot read the update journal");
        const auto state = QJsonDocument::fromJson(journal.readAll()).object();
        journal.close();
        const bool engine = state.value("component") == QJsonValue("engine");
        const auto records = state.value("files").toArray();
        const auto phase = state.value("phase").toString();
        if ((!engine && state.value("component") != QJsonValue("desktop")) ||
            (phase != "replacing" && phase != "verified") ||
            records.isEmpty() || records.size() > 4096 || (engine && records.size() != 1))
            throw std::runtime_error("Invalid update journal");
        QSet<QString> paths;
        for (const auto& value : records) {
            const auto record = value.toObject();
            const auto relative = record.value("path").toString();
            if (paths.contains(relative.toCaseFolded()))
                throw std::runtime_error("Duplicate transaction file");
            paths.insert(relative.toCaseFolded());
            const auto file = target(relative, engine);
            const auto backup = file + ".previous";
            const auto previous = record.value("previous").toObject();
            const auto next = record.value("next").toObject();
            if (QFileInfo::exists(backup) && !matches(backup, previous))
                throw std::runtime_error("Unverified previous-version backup retained");
            if (phase == "verified") {
                if (!matches(file, next))
                    throw std::runtime_error("Verified update changed before cleanup");
            } else if (!previous.isEmpty()) {
                if (!matches(file, previous) &&
                    (!matches(backup, previous) ||
                     !copyAtomically(backup, file, QFileDevice::Permissions(
                          previous.value("permissions").toInt() & 0x7fff)) ||
                     !matches(file, previous)))
                    throw std::runtime_error("Cannot restore verified previous component");
            } else if (QFileInfo::exists(file) && (!matches(file, next) || !QFile::remove(file))) {
                throw std::runtime_error("Cannot safely remove interrupted candidate");
            }
            if (QFileInfo::exists(backup) && !QFile::remove(backup))
                throw std::runtime_error("Cannot clean resolved backup");
        }
        if (!QFile::remove(journal_))
            throw std::runtime_error("Cannot clean resolved update journal");
    }

    template<typename Probe>
    void install(const QString& component, const QJsonObject& sources, Probe validate) const {
        if (QFileInfo::exists(journal_) || QFileInfo(journal_).isSymLink() || sources.isEmpty())
            throw std::runtime_error("An unresolved update must be recovered first");
        const bool engine = component == "engine";
        QJsonArray records;
        for (auto it = sources.begin(); it != sources.end(); ++it) {
            const auto file = target(it.key(), engine);
            const auto backup = file + ".previous";
            if (QFileInfo::exists(backup))
                throw std::runtime_error("Unresolved previous-version backup");
            const auto existing = QFileInfo::exists(file) ? identifyFile(file) : QJsonObject{};
            records.append(QJsonObject{{"path", it.key()}, {"previous", existing},
                                       {"next", identifyFile(it.value().toString())}});
        }
        QJsonObject state{{"component", component}, {"phase", "replacing"}, {"files", records}};
        write(state);
        try {
            for (const auto& value : records) {
                const auto record = value.toObject();
                const auto key = record.value("path").toString();
                const auto file = target(key, engine);
                const auto source = sources.value(key).toString();
                const auto previous = record.value("previous").toObject();
                const auto next = record.value("next").toObject();
                const auto backup = file + ".previous";
                if (!QDir().mkpath(QFileInfo(file).absolutePath()) || !matches(source, next) ||
                    (!previous.isEmpty() &&
                     (!matches(file, previous) || !copyAtomically(file, backup, QFileInfo(file).permissions()) ||
                      !matches(backup, previous))) ||
                    !copyAtomically(source, file, QFileInfo(source).permissions()) || !matches(file, next))
                    throw std::runtime_error("Cannot atomically install verified component file");
            }
            validate();
            state.insert("phase", "verified");
            write(state);
        } catch (...) {
            recover();
            throw;
        }
        recover();
    }
};
}
