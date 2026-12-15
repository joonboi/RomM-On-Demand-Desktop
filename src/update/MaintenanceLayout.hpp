#pragma once
#include "EngineReplacement.hpp"
#include <QProcess>
#include <QTemporaryFile>
#include <QThread>

// Development-only single-file backends. Production macOS releases require a
// signed bundle transaction, not modification of a sealed application.
namespace desktop {
struct MaintenanceLayout {
    QString bin;
    QString root;
    QString executable;
    QString engine;

    static MaintenanceLayout installed(const QString& directory) {
        MaintenanceLayout layout;
        layout.bin = QFileInfo(directory).canonicalFilePath();
        if (layout.bin.isEmpty())
            throw std::runtime_error("Invalid maintenance directory");
#if defined(Q_OS_WIN)
        layout.root = layout.bin;
        layout.executable = QDir(layout.bin).filePath("romm-on-demand-desktop.exe");
        layout.engine = QDir(layout.bin).filePath("romm.dll");
#elif defined(Q_OS_MACOS)
        const auto contents = QFileInfo(QDir(layout.bin).filePath("..")).canonicalFilePath();
        layout.root = QFileInfo(QDir(contents).filePath("..")).canonicalFilePath();
        if (QFileInfo(layout.bin).fileName() != "MacOS" ||
            QFileInfo(contents).fileName() != "Contents" ||
            !layout.root.endsWith(".app"))
            throw std::runtime_error("Invalid macOS application layout");
#if !ROMM_DESKTOP_PRODUCTION
        if (QFileInfo::exists(QDir(contents).filePath("_CodeSignature")) ||
            QFileInfo(QDir(contents).filePath("_CodeSignature")).isSymLink() ||
            qEnvironmentVariable("ROMM_TEST_UNSEALED_BUNDLE") != "1")
            throw std::runtime_error("macOS file updates require an explicitly opted-in unsealed development bundle");
#endif
        layout.executable = QDir(layout.bin).filePath("romm-on-demand-desktop");
        layout.engine = QDir(contents).filePath("Frameworks/libromm.1.dylib");
#else
        layout.root = QFileInfo(QDir(layout.bin).filePath("..")).canonicalFilePath();
        if (QFileInfo(layout.bin).fileName() != "bin")
            throw std::runtime_error("Maintenance must run from an installed bin directory");
        layout.executable = QDir(layout.bin).filePath("romm-on-demand-desktop");
        layout.engine = QDir(layout.root).filePath("lib/libromm.so.1");
#endif
        if (layout.root.isEmpty() || !QFileInfo(layout.executable).isFile() ||
            !QFileInfo(layout.executable).isExecutable() ||
            QFileInfo(layout.executable).isSymLink())
            throw std::runtime_error("Invalid installed desktop executable");
        return layout;
    }

    void validateTarget(bool desktopUpdate) const {
        const auto target = desktopUpdate ? executable : engine;
        const auto parent = QFileInfo(target).absolutePath();
        if (QFileInfo(parent).canonicalFilePath() != parent ||
            QFileInfo(target).isSymLink() ||
            QFileInfo(target + ".previous").isSymLink() ||
            QFileInfo::exists(target + ".previous") ||
            (QFileInfo::exists(target) && !QFileInfo(target).isFile()))
            throw std::runtime_error("Unsafe component path or unresolved backup");
    }

    // Check installation permissions while the desktop is still available.
    // Do not elevate the application or discover a read-only installation
    // only after it has already disconnected and exited.
    void checkWritable(bool desktopUpdate) const {
        validateTarget(desktopUpdate);
        const auto target = desktopUpdate ? executable : engine;
        QTemporaryFile trial(QDir(QFileInfo(target).absolutePath())
                                 .filePath(".romm-update-check-XXXXXX"));
        if (!trial.open() || trial.write("x", 1) != 1 || !trial.flush())
            throw std::runtime_error("Installation is not writable by the current user; use the installer or a writable private installation");
        trial.close();
#ifdef Q_OS_WIN
        if (QFileInfo::exists(target) && !QFileInfo(target).isWritable())
            throw std::runtime_error("Installed component is read-only");
#endif
    }

    // The development macOS bundle is deliberately unsealed, but each Mach-O
    // must retain its own valid signature (including ad-hoc development
    // signatures). Never re-sign a downloaded component to make it pass.
    static void validateNativeSignature(const QString& path) {
#ifdef Q_OS_MACOS
        QProcess check;
        check.start("/usr/bin/codesign", {"--verify", "--strict", path});
        if (!check.waitForStarted(5000) || !check.waitForFinished(15000) ||
            check.exitStatus() != QProcess::NormalExit || check.exitCode() != 0) {
            if (check.state() != QProcess::NotRunning) {
                check.kill();
                check.waitForFinished(3000);
            }
            throw std::runtime_error("macOS component code signature is invalid or missing");
        }
#else
        Q_UNUSED(path);
#endif
    }

    static bool copyAfterExit(const QString& source, const QString& target,
                              QFileDevice::Permissions mode) {
#ifdef Q_OS_WIN
        // Antivirus/indexing can briefly retain handles after the desktop
        // exits. Retry only the atomic copy; never delete the live target.
        for (int attempt = 0; attempt < 10; ++attempt) {
            if (copyAtomically(source, target, mode)) return true;
            QThread::msleep(250);
        }
        return false;
#else
        return copyAtomically(source, target, mode);
#endif
    }

    void replace(const UpdatePackage& package, const QString& staged, bool desktopUpdate) const {
#if defined(Q_OS_LINUX)
        if (desktopUpdate) replaceLinuxDesktop(package, staged, bin);
        else replaceLinuxEngine(package, staged, root);
#else
        validateTarget(desktopUpdate);
        const auto target = desktopUpdate ? executable : engine;
        const auto backup = target + ".previous";
        QLockFile lock(target + ".update.lock");
        if (!lock.tryLock(0))
            throw std::runtime_error("Component replacement already running");
        validateTarget(desktopUpdate);
        if (QFileInfo(staged).isSymLink() || !package.verify(staged))
            throw std::runtime_error("Invalid staged component");
        validateNativeSignature(staged);
        QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner |
            QFileDevice::ReadGroup | QFileDevice::ReadOther;
        if (desktopUpdate)
            mode |= QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther;
        if (QFileInfo::exists(target) &&
            !copyAfterExit(target, backup, QFileInfo(target).permissions()))
            throw std::runtime_error("Cannot preserve previous component");
        if (!copyAfterExit(staged, target, mode) || !package.verify(target))
            throw std::runtime_error("Component replacement failed; maintenance must recover");
        validateNativeSignature(target);
#endif
    }

    void rollback(bool desktopUpdate) const {
#if defined(Q_OS_LINUX)
        if (desktopUpdate) rollbackLinuxDesktop(bin);
        else rollbackLinuxEngine(root);
#else
        const auto target = desktopUpdate ? executable : engine;
        const auto backup = target + ".previous";
        const auto parent = QFileInfo(target).absolutePath();
        QLockFile lock(target + ".update.lock");
        if (!lock.tryLock(0) || QFileInfo(parent).canonicalFilePath() != parent ||
            QFileInfo(target).isSymLink() || QFileInfo(backup).isSymLink() ||
            !QFileInfo(backup).isFile())
            throw std::runtime_error("Cannot safely recover previous component");
        if (!copyAfterExit(backup, target, QFileInfo(backup).permissions()))
            throw std::runtime_error("Recovery failed; backup retained");
        if (!QFile::remove(backup))
            throw std::runtime_error("Recovered component but backup cleanup failed");
#endif
    }
};
}
