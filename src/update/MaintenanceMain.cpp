#include "MaintenanceLayout.hpp"
#include "MacBundleTransaction.hpp"
#include "ManifestAuthentication.hpp"
#include "RemoteStaging.hpp"
#include "UpdateTransaction.hpp"
#include "../engine/EngineApi.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>
#include <QTemporaryDir>
#include <QThread>
#include <limits>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

namespace {
using namespace desktop;

#if ROMM_DESKTOP_PRODUCTION
QByteArray releaseTrustAnchor(const QString& component)
{
    return QByteArray::fromHex(component == "desktop" ?
        QByteArray(ROMM_DESKTOP_UPDATE_PUBLIC_KEY_HEX) : QByteArray(ROMM_UPDATE_PUBLIC_KEY_HEX));
}
#endif

QByteArray readBounded(const QString& path, qint64 limit)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit)
        throw std::runtime_error("Cannot read update metadata");
    const auto bytes = file.read(limit + 1);
    if (bytes.size() > limit || file.error() != QFileDevice::NoError)
        throw std::runtime_error("Invalid update metadata size");
    return bytes;
}

UpdatePackage authenticatedPackage(const QStringList& args, bool desktopUpdate, QString& minimumEngine)
{
    const auto manifest = readBounded(args.at(2), 1048576);
    const auto signature = readBounded(args.at(3), 64);
#if ROMM_DESKTOP_PRODUCTION
    const auto key = releaseTrustAnchor(desktopUpdate ? "desktop" : "engine");
#else
    const auto key = QByteArray::fromHex(args.at(4).toLatin1());
#endif
    if (!authenticateManifest(manifest, signature, key))
        throw std::runtime_error("Manifest authentication failed");
    const auto object = QJsonDocument::fromJson(manifest).object();
    const auto package = UpdatePackage::parse(object, desktopUpdate ? "desktop" : "engine");
    minimumEngine = package.minimumEngine;
    if (!QDir::isAbsolutePath(args.at(5)) ||
        QFileInfo(args.at(5)).isSymLink() || !package.verify(args.at(5)))
        throw std::runtime_error("Staged engine failed verification");
    return package;
}

// Loading candidate code in a child means a loader crash cannot kill maintenance.
QString runProbe(const QString& program, const QStringList& arguments)
{
    QProcess child;
    child.start(program, arguments);
    if (!child.waitForStarted(5000) || !child.waitForFinished(15000)) {
        child.kill();
        child.waitForFinished(5000);
        return {};
    }
    if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0)
        return {};
    return QString::fromUtf8(child.readAllStandardOutput()).trimmed();
}

QString probe()
{
    return runProbe(QCoreApplication::applicationFilePath(), {"--probe"});
}

QString desktopProbe(const QString& executable, const QString& minimumEngine)
{
#ifdef Q_OS_WIN
    // A Windows GUI-subsystem executable is not guaranteed to have a usable
    // C stdout stream. Use a private probe result file instead.
    QTemporaryDir output;
    if (!output.isValid()) return {};
    const auto resultPath = output.filePath("identity.txt");
    QProcess child;
    child.start(executable, {"--update-probe-file", resultPath});
    if (!child.waitForStarted(5000) || !child.waitForFinished(15000)) {
        child.kill();
        child.waitForFinished(5000);
        return {};
    }
    if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0)
        return {};
    QString identity;
    try { identity = QString::fromUtf8(readBounded(resultPath, 256)).trimmed(); }
    catch (...) { return {}; }
    const auto fields = identity.split(' ');
#else
    const auto fields = runProbe(executable, {"--update-probe"}).split(' ');
#endif
    if (fields.size() != 2) return {};
    static const QRegularExpression pattern("^[0-9]+\\.[0-9]+\\.[0-9]+$");
    if (!pattern.match(fields.at(0)).hasMatch() || !pattern.match(fields.at(1)).hasMatch() ||
        QVersionNumber::fromString(fields.at(1)) < QVersionNumber::fromString(minimumEngine))
        return {};
    return fields.at(0);
}

QString probeEngineFile(const QString& engine)
{
    return runProbe(QCoreApplication::applicationFilePath(), {"--probe-engine-file", QDir::cleanPath(engine)});
}

QString appState()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath(ROMM_DESKTOP_PRODUCTION ? "production/engine" : "development/engine");
}

#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
void publishMacEngine(const SignedUpdate& selected, const QString& candidate)
{
    const auto& package = selected.package;
    const auto store = macEngineStore();
    if (!QFileInfo::exists(store)) {
        if (!QDir().mkpath(QFileInfo(store).absolutePath()) ||
            ::mkdir(QFile::encodeName(store).constData(), S_IRWXU) != 0)
            throw std::runtime_error("Cannot create private external engine store");
    }
    if (!privateMacEngineStore(store) || !verifyMacReleaseCode(candidate) ||
        probeEngineFile(candidate) != package.version)
        throw std::runtime_error("Engine must satisfy the configured macOS signing policy and ABI");
    const auto name = package.version + "-" + package.sourceCommit;
    if (QFileInfo::exists(QDir(store).filePath(name)))
        throw std::runtime_error("External engine version already exists");
    QTemporaryDir incoming(QDir(store).filePath(".incoming-XXXXXX"));
    if (!incoming.isValid()) throw std::runtime_error("Cannot stage external engine");
    const auto file = incoming.filePath(UpdatePackage::engineLibrary());
    const auto expected = UpdatePackage::fileIdentity(package.files.value(UpdatePackage::engineLibrary()).toObject());
    if (!copyAtomically(candidate, file) || !expected.verify(file))
        throw std::runtime_error("External engine differs from signed package");
    writeUpdateMetadata(incoming.filePath("manifest.json"), selected.manifest);
    writeUpdateMetadata(incoming.filePath("manifest.sig"), selected.signature);
    if (!QDir(store).rename(QFileInfo(incoming.path()).fileName(), name))
        throw std::runtime_error("Cannot activate external engine version");
}
#endif

QString engineOwnership(const MaintenanceLayout& layout)
{
    return QDir(layout.root).filePath(".romm-installed-engine.json");
}

bool installerOwnsEngine(const MaintenanceLayout& layout)
{
    try {
        const auto marker = engineOwnership(layout);
        return !QFileInfo(marker).isSymLink() &&
            UpdatePackage::fileIdentity(QJsonDocument::fromJson(readBounded(marker, 1024)).object())
                .verify(layout.engine);
    } catch (const std::exception&) {
        return false;
    }
}

void markInstallerEngine(const MaintenanceLayout& layout)
{
    writeUpdateMetadata(engineOwnership(layout),
        QJsonDocument(identifyFile(layout.engine)).toJson(QJsonDocument::Compact));
}

void removeInstallerEngine(const MaintenanceLayout& layout)
{
    QLockFile lock(QDir(appState()).filePath("desktop.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        throw std::runtime_error("Close the desktop before uninstalling the engine");
    UpdateTransaction(layout.root).recover();
    if (!installerOwnsEngine(layout)) return;
    if (QFileInfo(layout.engine).isSymLink() || !QFile::remove(layout.engine) ||
        !QFile::remove(engineOwnership(layout)))
        throw std::runtime_error("Cannot remove installer-owned engine");
}

void applyInstallerEngine(const MaintenanceLayout& layout, const QString& baseline)
{
    const auto state = appState();
    if (!QDir().mkpath(state))
        throw std::runtime_error("Cannot create maintenance state directory");
    QLockFile lock(QDir(state).filePath("desktop.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        throw std::runtime_error("Close the desktop before running installer maintenance");
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
    Q_UNUSED(baseline);
    const auto current = probe();
    if (current.isEmpty()) throw std::runtime_error("Bundled macOS engine failed runtime validation");
#else
    UpdateTransaction transaction(layout.root);
    transaction.recover();
    const auto current = probeEngineFile(layout.engine);
    if (current.isEmpty()) {
        layout.checkWritable(false);
        if (QFileInfo(baseline).isSymLink() || probeEngineFile(baseline) != "1.0.0")
            throw std::runtime_error("Bundled baseline engine failed runtime validation");
        const bool fresh = !QFileInfo::exists(layout.engine);
        transaction.install("engine", {{engineRelativePath(), baseline}}, [&] {
            if (probeEngineFile(layout.engine) != "1.0.0")
                throw std::runtime_error("Installed baseline engine failed runtime verification");
        });
        if (fresh) markInstallerEngine(layout);
    }
#endif
#if ROMM_DESKTOP_PRODUCTION
    try {
        const auto key = QByteArray::fromHex(QByteArray(ROMM_UPDATE_PUBLIC_KEY_HEX));
        const auto selected = discoverUpdate("engine", key, probe(), {});
        if (!selected.package.size) return;
        QTemporaryDir download, extracted;
        if (!download.isValid() || !extracted.isValid())
            throw std::runtime_error("Cannot create private installer staging");
        stageSelectedUpdate(selected, download.path());
        extractUpdateArchive(selected.package, download.filePath("component.bin"), extracted.path());
        const auto candidate = extracted.filePath(UpdatePackage::engineLibrary());
        if (probeEngineFile(candidate) != selected.package.version)
            throw std::runtime_error("Online engine failed runtime validation");
#ifdef Q_OS_MACOS
        publishMacEngine(selected, candidate);
#else
        const bool owned = installerOwnsEngine(layout);
        transaction.install("engine", {{engineRelativePath(), candidate}}, [&] {
            if (probeEngineFile(layout.engine) != selected.package.version)
                throw std::runtime_error("Installed online engine failed runtime validation");
        });
        if (owned) markInstallerEngine(layout);
#endif
    } catch (const std::exception& error) {
        if (probe().isEmpty()) throw;
        qWarning() << "Using installed compatible engine:" << error.what();
    }
#endif
}

void waitForExit(qint64 pid)
{
#ifdef Q_OS_WIN
    if (pid <= 1 || pid > std::numeric_limits<DWORD>::max() ||
        pid == QCoreApplication::applicationPid())
        throw std::runtime_error("Invalid desktop process ID");
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!process) {
        if (GetLastError() == ERROR_INVALID_PARAMETER) return; // already exited
        throw std::runtime_error("Cannot acquire desktop process handle");
    }
    const auto status = WaitForSingleObject(process, 60000);
    CloseHandle(process);
    if (status != WAIT_OBJECT_0)
        throw std::runtime_error("Desktop did not exit; update cancelled");
#else
    if (pid <= 1 || pid > std::numeric_limits<pid_t>::max() || pid == getpid())
        throw std::runtime_error("Invalid desktop process ID");
    QElapsedTimer timer;
    timer.start();
    while (true) {
        if (::kill(static_cast<pid_t>(pid), 0) == -1) {
            if (errno == ESRCH) return;
            if (errno != EPERM) throw std::runtime_error("Cannot check desktop process");
        }
        if (timer.elapsed() >= 60000)
            throw std::runtime_error("Desktop did not exit; update cancelled");
        QThread::msleep(100);
    }
#endif
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName("RomM On-Demand");
    app.setOrganizationName("RomM-On-Demand");
    using namespace desktop;
    auto args = app.arguments();
    auto installedBin = app.applicationDirPath();
#if defined(Q_OS_WIN) || (defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION)
    if (args.size() == 9 && args.at(1) == "--installation-bin" && args.at(3) == "--apply-desktop") {
        installedBin = args.at(2);
        args.removeAt(1);
        args.removeAt(1);
    }
#endif
    // Never update a development fixture selected by an environment override.
    qunsetenv("ROMM_TEST_ENGINE");
    try {
        if (args.size() == 2 && args.at(1) == "--probe") {
            QTextStream(stdout) << engineApi().library.version() << Qt::endl;
            return 0;
        }
        if (args.size() == 3 && args.at(1) == "--probe-engine-file") {
            if (!QDir::isAbsolutePath(args.at(2)) || QFileInfo(args.at(2)).isSymLink() ||
                !QFileInfo(args.at(2)).isFile()) return 1;
            EngineApi candidate(args.at(2));
            QTextStream(stdout) << candidate.library.version() << Qt::endl;
            return 0;
        }
#if ROMM_DESKTOP_PRODUCTION
            if (args.size() == 4 && args.at(1) == "--discover") {
            QJsonObject result;
            QString errors;
            for (const QString& component : {QString("engine"), QString("desktop")}) {
                try {
                    const auto installed = args.at(component == "engine" ? 2 : 3);
                    result.insert(component, discoverUpdate(component, releaseTrustAnchor(component), installed, args.at(2)).package.version);
                } catch (const std::exception& error) {
                    errors += component + ": " + QString::fromUtf8(error.what()) + '\n';
                }
            }
            result.insert("errors", errors);
            QTextStream(stdout) << QJsonDocument(result).toJson(QJsonDocument::Compact) << Qt::endl;
            return 0;
        }
        if (args.size() == 6 && args.at(1) == "--stage-release") {
            const auto component = args.at(2);
            if (component != "engine" && component != "desktop")
                throw std::runtime_error("Unknown update component");
            const auto selected = discoverUpdate(
                component, releaseTrustAnchor(component),
                {}, args.at(4), args.at(3));
            stageSelectedUpdate(selected, args.at(5));
            const QJsonObject details{
                {"version", selected.package.version},
                {"notes", selected.releaseNotes}
            };
            QTextStream(stdout)
                << QJsonDocument(details).toJson(QJsonDocument::Compact)
                << Qt::endl;
            return 0;
        }
#else
        if (args.size() == 7 && args.at(1) == "--stage-remote") {
            stageDevelopmentUpdate(args.at(2), args.at(3), QUrl(args.at(4), QUrl::StrictMode),
                                   QByteArray::fromHex(args.at(5).toLatin1()), args.at(6));
            return 0;
        }
#endif
        if (args.size() == 2 && args.at(1) == "--recover") {
            const auto layout = MaintenanceLayout::installed(installedBin);
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
            MacBundleTransaction(layout.root).recover();
#else
            UpdateTransaction(layout.root).recover();
#endif
            return 0;
        }
        if (args.size() == 2 && args.at(1) == "--remove-installer-engine") {
            removeInstallerEngine(MaintenanceLayout::installed(installedBin));
            return 0;
        }
        if (args.size() == 3 && args.at(1) == "--installer-engine") {
            applyInstallerEngine(MaintenanceLayout::installed(installedBin), args.at(2));
            return 0;
        }
        const bool desktopUpdate = args.size() > 1 &&
            (args.at(1) == "--check-desktop" || args.at(1) == "--apply-desktop");
        const bool checking = args.size() == 6 &&
            (args.at(1) == "--check" || args.at(1) == "--check-desktop");
        if (!checking && (args.size() != 7 ||
            (args.at(1) != "--apply" && args.at(1) != "--apply-desktop")))
            throw std::runtime_error("Expected --check/--apply or --check-desktop/--apply-desktop MANIFEST SIGNATURE KEY_HEX STAGED [DESKTOP_PID]");
        QString minimumEngine;
        const auto package = authenticatedPackage(args, desktopUpdate, minimumEngine);
        const auto layout = MaintenanceLayout::installed(installedBin);
        const auto desktop = layout.executable;
        const auto target = desktopUpdate ? desktop : layout.engine;
        const auto component = desktopUpdate ? QString("desktop") : QString("engine");
        const auto installedVersion = [&] {
            if (!desktopUpdate) return probe();
            // The currently running desktop need not meet the new minimum;
            // the installed engine must meet it before any self-update.
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
            const auto engineVersion = probe();
#else
            const auto engineVersion = probeEngineFile(layout.engine);
#endif
            if (engineVersion.isEmpty() ||
                QVersionNumber::fromString(engineVersion) < QVersionNumber::fromString(minimumEngine))
                throw std::runtime_error("Install the required engine before updating the desktop");
            const auto version = desktopProbe(desktop, "1.0.0");
            if (version.isEmpty()) throw std::runtime_error("Cannot validate current desktop");
            return version;
        };
        // Authentication and complete extraction are repeated after handoff.
        const bool archive = package.format == "tar.gz";
        std::unique_ptr<QTemporaryDir> extracted;
        QJsonObject sources;
        QString staged = args.at(5);
        if (archive) {
            extracted = std::make_unique<QTemporaryDir>();
            if (!extracted->isValid()) throw std::runtime_error("Cannot create private extraction directory");
            extractUpdateArchive(package, staged, extracted->path());
            if (!desktopUpdate) staged = extracted->filePath(UpdatePackage::engineLibrary());
        }
        if (archive && desktopUpdate) {
#ifdef Q_OS_MACOS
#if ROMM_DESKTOP_PRODUCTION
            staged = extracted->filePath("RomM-On-Demand Desktop.app");
            if (!checking && installedBin == app.applicationDirPath())
                throw std::runtime_error("macOS desktop maintenance must run outside the application being replaced");
#else
            throw std::runtime_error("Signed bundle maintenance requires a production build");
#endif
#else
            for (auto it = package.files.begin(); it != package.files.end(); ++it)
                sources.insert(it.key(), extracted->filePath(it.key()));
#ifdef Q_OS_WIN
            const QStringList required{"romm-on-demand-desktop.exe", "romm-engine-maintenance.exe",
                                       "Qt6Core.dll", "platforms/qwindows.dll"};
            if (!checking && installedBin == app.applicationDirPath())
                throw std::runtime_error("Windows desktop maintenance must run from a private copy");
#else
            const QStringList required{"bin/romm-on-demand-desktop", "bin/romm-engine-maintenance", "bin/qt.conf"};
#endif
            for (const auto& path : required)
                if (!sources.contains(path))
                    throw std::runtime_error("Required desktop runtime component missing");
#endif
        } else {
            const auto path = QDir(layout.root).relativeFilePath(target);
            sources.insert(path, staged);
        }
        const auto preflight = [&] {
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
            if (desktopUpdate) {
                QTemporaryFile marker(QDir(QFileInfo(layout.root).absolutePath()).filePath(".romm-application-check-XXXXXX"));
                if (!marker.open())
                    throw std::runtime_error("The application directory is protected; use the macOS installer");
                if (!assessMacBundle(staged) ||
                    probeEngineFile(QDir(staged).filePath("Contents/Frameworks/libromm.1.dylib")) != "1.0.0")
                    throw std::runtime_error("Expected a verified complete macOS application with a compatible baseline");
            } else if (!archive || !verifyMacReleaseCode(staged)) {
                throw std::runtime_error("Expected a signed external macOS engine release");
            }
#else
            layout.checkWritable(desktopUpdate);
            QTemporaryFile marker(QDir(layout.root).filePath(".romm-update-check-XXXXXX"));
            if (!marker.open())
                throw std::runtime_error("Installation root does not permit maintenance");
            if (!archive || !desktopUpdate) layout.validateNativeSignature(staged);
#endif
            if (!desktopUpdate && probeEngineFile(staged) != package.version)
                throw std::runtime_error("Staged engine architecture, ABI or runtime identity validation failed");
            const auto installed = installedVersion();
            if (!installed.isEmpty() && stableVersion(package.version) <= stableVersion(installed))
                throw std::runtime_error("Refusing equal version or downgrade");
        };
        if (checking) {
            preflight();
            QTextStream(stdout) << package.version << Qt::endl;
            return 0;
        }
        bool validPid = false;
        const auto pid = args.at(6).toLongLong(&validPid);
        if (!validPid) throw std::runtime_error("Invalid desktop process ID");
        waitForExit(pid);

        const auto state = appState();
        if (!QDir().mkpath(state))
            throw std::runtime_error("Cannot create maintenance state directory");
        QLockFile lock(QDir(state).filePath("desktop.lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(5000))
            throw std::runtime_error("Another desktop instance is running");

        // Only remove the three known files in a private remote staging
        // directory created by this desktop. Never clean manual fixture paths.
        const auto cleanStaging = [&] {
            const QFileInfo staged(args.at(5));
            const auto directory = staged.absolutePath();
            const auto name = QFileInfo(directory).fileName();
            if (staged.fileName() != "component.bin" ||
                QFileInfo(directory).canonicalFilePath() != directory ||
                QFileInfo(directory).isSymLink() ||
                QFileInfo(directory).absolutePath() != QFileInfo(state).canonicalFilePath() ||
                !QRegularExpression("^update-stage-[A-Za-z0-9]{6}$").match(name).hasMatch() ||
                args.at(2) != QDir(directory).filePath("manifest.json") ||
                args.at(3) != QDir(directory).filePath("manifest.sig"))
                return;
            const QDir stage(directory);
            for (const auto& file : {QString("manifest.json"), QString("manifest.sig"), QString("component.bin")}) {
                const auto path = stage.filePath(file);
                if (QFileInfo(path).isFile() && !QFileInfo(path).isSymLink())
                    QFile::remove(path);
            }
            QDir().rmdir(directory); // never recursively remove unexpected files
        };
        const auto finish = [&](int result, const QString& message) {
            QSaveFile report(QDir(state).filePath("last-" + component + "-update.txt"));
            if (report.open(QIODevice::WriteOnly)) {
                report.write(message.toUtf8() + '\n');
                report.commit();
            }
            qInfo().noquote() << message;
            cleanStaging();
            lock.unlock();
            QStringList restart;
#if defined(Q_OS_WIN) || (defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION)
            if (installedBin != app.applicationDirPath()) {
#ifdef Q_OS_WIN
                const auto worker = app.applicationDirPath();
#else
                const auto worker = QDir::cleanPath(QDir(app.applicationDirPath()).filePath("../../.."));
#endif
                restart = {"--cleanup-maintenance", worker, QString::number(QCoreApplication::applicationPid())};
            }
#endif
            if (!QProcess::startDetached(desktop, restart))
                throw std::runtime_error("Cannot restart desktop application");
            return result;
        };

#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
        MacBundleTransaction bundleTransaction(layout.root);
        bundleTransaction.recover();
#else
        UpdateTransaction transaction(layout.root);
        transaction.recover();
#endif
        try {
            preflight();
        } catch (const std::exception& error) {
            return finish(1, QString("Update cancelled before replacement: ") + error.what());
        }
        try {
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
            if (desktopUpdate) {
                bundleTransaction.install(staged, [&] {
                    if (desktopProbe(desktop, minimumEngine) != package.version)
                        throw std::runtime_error("Installed macOS runtime identity failed validation");
                });
            } else {
                publishMacEngine({readBounded(args.at(2), 1048576), readBounded(args.at(3), 64), package}, staged);
            }
#else
            const bool owned = !desktopUpdate && installerOwnsEngine(layout);
            transaction.install(component, sources, [&] {
                const auto candidate = desktopUpdate ? desktopProbe(desktop, minimumEngine) : probe();
                if (candidate != package.version)
                    throw std::runtime_error("Installed runtime identity or API validation failed");
            });
            if (owned) {
                try { markInstallerEngine(layout); }
                catch (const std::exception& error) { qWarning() << error.what(); }
            }
#endif
        } catch (const std::exception& error) {
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
            bundleTransaction.recover();
#else
            transaction.recover();
#endif
            return finish(3, QString("Update failed; previous installation restored: ") + error.what());
        }
        return finish(0, "Installed and validated " + component + " " + package.version);
    } catch (const std::exception& error) {
        qCritical() << error.what();
        return 1;
    }
}
