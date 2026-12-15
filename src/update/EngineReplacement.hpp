#pragma once
#include "UpdatePackage.hpp"
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QLockFile>

namespace desktop {
// Run only in a separate maintenance process after the desktop has exited.
// The destination is derived from the installation layout, not remote metadata.
inline bool copyAtomically(const QString& source, const QString& destination,
                           QFileDevice::Permissions permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                               QFileDevice::ReadGroup | QFileDevice::ReadOther) {
    QFile input(source);
    QSaveFile output(destination);
    output.setDirectWriteFallback(false);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
        return false;
    while (!input.atEnd()) {
        const auto bytes = input.read(65536);
        if (bytes.isEmpty() || output.write(bytes) != bytes.size()) return false;
    }
    if (input.error() != QFileDevice::NoError) return false;
    if (!output.setPermissions(permissions))
        return false;
    return output.commit();
}

inline void replaceLinuxEngine(const UpdatePackage& package,
                               const QString& staged,
                               const QString& installationRoot) {
#if defined(Q_OS_LINUX)
    if (!QDir::isAbsolutePath(installationRoot))
        throw std::runtime_error("Installation root must be absolute");
    const auto root = QFileInfo(installationRoot).canonicalFilePath();
    if (root.isEmpty()) throw std::runtime_error("Installation root does not exist");
    const auto lib = QDir(root).filePath("lib");
    if (!QDir().mkpath(lib) || QFileInfo(lib).canonicalFilePath() != lib)
        throw std::runtime_error("Unsafe engine installation directory");
    const auto target = QDir(lib).filePath("libromm.so.1");
    const auto backup = target + ".previous";
    QLockFile lock(target + ".update.lock");
    if (!lock.tryLock(0)) throw std::runtime_error("Engine replacement already running");
    if (QFileInfo(target).isSymLink() || QFileInfo(backup).isSymLink() ||
        QFileInfo(staged).isSymLink() || !package.verify(staged))
        throw std::runtime_error("Unsafe path or invalid staged engine");
    if (QFileInfo::exists(backup))
        throw std::runtime_error("Previous update requires confirmation or recovery");
    if (QFileInfo::exists(target) && !copyAtomically(target, backup))
        throw std::runtime_error("Cannot preserve previous engine");
    if (!copyAtomically(staged, target))
        throw std::runtime_error("Cannot install staged engine; previous engine retained");
    if (!package.verify(target)) {
        if (QFileInfo::exists(backup)) {
            if (!copyAtomically(backup, target))
                throw std::runtime_error("Replacement failed; manual backup recovery required");
        } else {
            QFile::remove(target);
        }
        throw std::runtime_error("Installed engine failed integrity verification");
    }
#else
    Q_UNUSED(package); Q_UNUSED(staged); Q_UNUSED(installationRoot);
    throw std::runtime_error("Engine replacement backend not implemented on this platform");
#endif
}

 // Called by maintenance only after the candidate library has been unloaded.
inline void rollbackLinuxEngine(const QString& installationRoot) {
    const auto root = QFileInfo(installationRoot).canonicalFilePath();
    if (!QDir::isAbsolutePath(installationRoot) || root.isEmpty())
        throw std::runtime_error("Invalid recovery root");
    const auto lib = QDir(root).filePath("lib");
    if (QFileInfo(lib).canonicalFilePath() != lib)
        throw std::runtime_error("Unsafe recovery directory");
    const auto target = QDir(lib).filePath("libromm.so.1");
    const auto backup = target + ".previous";
    QLockFile lock(target + ".update.lock");
    if (!lock.tryLock(0) || QFileInfo(target).isSymLink() ||
        QFileInfo(backup).isSymLink() || !QFileInfo(backup).isFile())
        throw std::runtime_error("Cannot safely recover previous engine");
    if (!copyAtomically(backup, target))
        throw std::runtime_error("Recovery failed; backup retained");
    if (!QFile::remove(backup))
        throw std::runtime_error("Recovered engine but backup cleanup failed");
}
// The executable is a separate component: preserve executable permissions and
// never touch the shared engine when applying a desktop-only update.
inline void replaceLinuxDesktop(const UpdatePackage& package,
                                const QString& staged, const QString& bin) {
    if (!QDir::isAbsolutePath(bin) || QFileInfo(bin).canonicalFilePath() != bin ||
        QFileInfo(bin).fileName() != "bin")
        throw std::runtime_error("Unsafe desktop installation directory");
    const auto target = QDir(bin).filePath("romm-on-demand-desktop");
    const auto backup = target + ".previous";
    QLockFile lock(target + ".update.lock");
    if (!lock.tryLock(0) || QFileInfo(target).isSymLink() ||
        !QFileInfo(target).isFile() || !QFileInfo(target).isExecutable() ||
        QFileInfo(backup).isSymLink() || QFileInfo::exists(backup) ||
        QFileInfo(staged).isSymLink() || !package.verify(staged))
        throw std::runtime_error("Unsafe desktop update or unresolved backup");
    constexpr auto mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner |
        QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup |
        QFileDevice::ReadOther | QFileDevice::ExeOther;
    if (!copyAtomically(target, backup, mode))
        throw std::runtime_error("Cannot preserve previous desktop");
    if (!copyAtomically(staged, target, mode) || !package.verify(target))
        throw std::runtime_error("Desktop replacement failed integrity verification");
}

inline void rollbackLinuxDesktop(const QString& bin) {
    if (!QDir::isAbsolutePath(bin) || QFileInfo(bin).canonicalFilePath() != bin ||
        QFileInfo(bin).fileName() != "bin")
        throw std::runtime_error("Unsafe desktop recovery directory");
    const auto target = QDir(bin).filePath("romm-on-demand-desktop");
    const auto backup = target + ".previous";
    QLockFile lock(target + ".update.lock");
    if (!lock.tryLock(0) || QFileInfo(target).isSymLink() ||
        QFileInfo(backup).isSymLink() || !QFileInfo(backup).isFile())
        throw std::runtime_error("Cannot safely recover previous desktop");
    if (!copyAtomically(backup, target, QFileInfo(backup).permissions()))
        throw std::runtime_error("Desktop recovery failed; backup retained");
    if (!QFile::remove(backup))
        throw std::runtime_error("Recovered desktop but backup cleanup failed");
}

}
