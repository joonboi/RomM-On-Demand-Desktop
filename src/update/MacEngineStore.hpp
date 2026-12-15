#pragma once
#include <QtGlobal>
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
#include "ManifestAuthentication.hpp"
#include "UpdatePackage.hpp"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

namespace desktop {
inline QString macEngineStore() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath("RomM-On-Demand/production-engines");
}

inline bool verifyMacReleaseCode(const QString& path) {
    QProcess check;
    QStringList options{"--verify", "--strict", "--all-architectures"};
#if !ROMM_MACOS_ADHOC
    const auto requirement = QStringLiteral("=anchor apple generic and certificate leaf[subject.OU] = \""
                                           ROMM_MACOS_TEAM_ID "\"");
    options.append("-R" + requirement);
#endif
    // In ad-hoc mode this verifies integrity, not publisher identity.
    // Publisher authentication must come from the signed release manifest.
    options.append(path);
    if (QFileInfo(path).isDir()) options.prepend("--deep");
    check.start("/usr/bin/codesign", options);
    if (!check.waitForStarted(5000) || !check.waitForFinished(15000)) {
        check.kill();
        check.waitForFinished(3000);
        return false;
    }
    return check.exitStatus() == QProcess::NormalExit && check.exitCode() == 0;
}

inline bool privateMacEngineStore(const QString& path) {
    struct stat info{};
    return QFileInfo(path).canonicalFilePath() == path &&
           ::lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISDIR(info.st_mode) &&
           info.st_uid == ::geteuid() && !(info.st_mode & (S_IRWXG | S_IRWXO));
}

inline QByteArray macEngineMetadata(const QString& path, qint64 limit) {
    QFile file(path);
    if (QFileInfo(path).isSymLink() || !QFileInfo(path).isFile() ||
        !file.open(QIODevice::ReadOnly) || file.size() > limit) return {};
    return file.read(limit + 1);
}

inline QString externalMacEngine(const QString& baseline) {
    const auto store = macEngineStore();
    if (!privateMacEngineStore(store)) return baseline;
    const auto key = QByteArray::fromHex(QByteArray(ROMM_UPDATE_PUBLIC_KEY_HEX));
    QVersionNumber best;
    QString path = baseline;
    const auto directories = QDir(store).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const auto& directory : directories.mid(0, 32)) {
        if (directory.isSymLink() || !privateMacEngineStore(directory.absoluteFilePath())) continue;
        const QDir release(directory.absoluteFilePath());
        const auto manifest = macEngineMetadata(release.filePath("manifest.json"), 1048576);
        const auto signature = macEngineMetadata(release.filePath("manifest.sig"), 64);
        if (!authenticateManifest(manifest, signature, key)) continue;
        try {
            const auto package = UpdatePackage::parse(QJsonDocument::fromJson(manifest).object(), "engine");
            const auto version = stableVersion(package.version);
            if (directory.fileName() != package.version + "-" + package.sourceCommit || version <= best) continue;
            const auto candidate = release.filePath(UpdatePackage::engineLibrary());
            if (!QFileInfo(candidate).isSymLink() &&
                UpdatePackage::fileIdentity(package.files.value(UpdatePackage::engineLibrary()).toObject()).verify(candidate) &&
                verifyMacReleaseCode(candidate)) {
                best = version;
                path = candidate;
            }
        } catch (const std::exception&) {}
    }
    return path;
}
}
#endif
