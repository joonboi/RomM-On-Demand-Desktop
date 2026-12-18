#include "../engine/EngineApi.hpp"
#include "../update/MacBundleTransaction.hpp"
#include "ApplicationController.hpp"
#include "../gui/SettingsDialog.hpp"
#include "CachePolicy.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <limits>
#include <algorithm>

#include "../engine/EngineClient.hpp"
#include "../platform/PlatformFactory.hpp"

#include <QDesktopServices>
#include <QUrl>
#include <QFileInfo>
#include <QSettings>
#include <QDebug>

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <QKeyEvent>
#include <QEvent>
#include <QFile>
#include <QByteArray>
#include <QCryptographicHash>
#include <QStandardPaths>
#include <QProcess>
#include <QScopedValueRollback>
namespace {
QString maintenanceExecutable()
{
#ifdef Q_OS_WIN
    return QDir(QApplication::applicationDirPath()).filePath("romm-engine-maintenance.exe");
#else
    return QDir(QApplication::applicationDirPath()).filePath("romm-engine-maintenance");
#endif
}
}
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>

#include <exception>
#include <stdexcept>

namespace desktop {

namespace {

#if ROMM_DESKTOP_PRODUCTION
constexpr auto EnvironmentName = "production";
#else
constexpr auto EnvironmentName = "development";
#endif

QString versionDetail()
{
    QFile executable(desktop::enginePath());

    if (!executable.open(QIODevice::ReadOnly))
        return {};

    const auto binary = executable.readAll();

    const auto marker = QByteArray::fromHex(
        "e3d7cac885f6d5d7cccb");

    const auto expected = QByteArray::fromHex(
        "27fdaee0196321e249dfd24d6741b10516604e0788815f520d885799cdb301ad");

    constexpr qsizetype length = 87;

    qsizetype offset = 0;

    while ((offset = binary.indexOf(marker, offset)) >= 0) {
        if (binary.size() - offset < length)
            break;

        auto data = binary.mid(offset, length);

        if (QCryptographicHash::hash(
                data, QCryptographicHash::Sha256) == expected) {

            for (auto& byte : data)
                byte = static_cast<char>(
                    static_cast<unsigned char>(byte) ^ 0xA5);

            return QString::fromUtf8(data);
        }

        ++offset;
    }

    return {};
}

class AboutKeyListener final : public QObject {
public:
    explicit AboutKeyListener(QMessageBox& dialog)
        : dialog_(dialog)
    {
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() != QEvent::KeyPress ||
            QApplication::activeModalWidget() != &dialog_)
            return false;

        auto* widget = qobject_cast<QWidget*>(watched);

        if (!widget ||
            (widget != &dialog_ && !dialog_.isAncestorOf(widget)))
            return false;

        auto* key = static_cast<QKeyEvent*>(event);

        if (key->isAutoRepeat())
            return false;

        if (key->modifiers() &
            (Qt::ControlModifier |
             Qt::AltModifier |
             Qt::MetaModifier)) {
            sequence_.clear();
            return false;
        }

        if (key->text().isEmpty())
            return false;

        sequence_ += key->text().toLower();
        sequence_ = sequence_.right(4);

        if (sequence_ != QStringLiteral("1984"))
            return true;

        sequence_.clear();

        const auto detail = versionDetail();

        if (detail.isEmpty())
            return true;

        QMessageBox message(&dialog_);
        message.setWindowTitle("RomM On-Demand");
        message.setTextFormat(Qt::PlainText);
        message.setText(detail);
        message.setStandardButtons(QMessageBox::Ok);
        message.exec();

        return true;
    }

private:
    QMessageBox& dialog_;
    QString sequence_;
};

}

ApplicationController::ApplicationController(QObject* parent)
    : QObject(parent)
{
    stateDirectory_ = QDir(
        QStandardPaths::writableLocation(
            QStandardPaths::AppLocalDataLocation))
        .filePath(QString(EnvironmentName) + "/engine");

    connect(&login_, &LoginDialog::testRequested,
            this, [this] { authenticate(false); });

    connect(&login_, &LoginDialog::connectRequested,
            this, &ApplicationController::connectFromLogin);

    connect(&watcher_,
            &QFutureWatcher<OperationResult>::finished,
            this, &ApplicationController::operationFinished);

    connect(&tray_, &TrayController::connectRequested,
            this, &ApplicationController::connectFromTray);

    connect(&tray_, &TrayController::settingsRequested,
            this, &ApplicationController::showSettings);

    connect(&tray_, &TrayController::disconnectRequested,
            this, &ApplicationController::disconnectLibrary);

    connect(&tray_, &TrayController::openLibraryRequested,
            this, &ApplicationController::openLibrary);

    connect(&tray_, &TrayController::refreshRequested,
            this, [this] {
        refreshLibrary(refreshDeferred_);
    });

    filesystemHealthTimer_.setInterval(1000);

    connect(
        &filesystemHealthTimer_, &QTimer::timeout,
        this, &ApplicationController::checkFilesystemHealth);

    filesystemHealthTimer_.start();

    refreshTimer_.setInterval(DefaultRefreshIntervalMs);

    deferredRefreshTimer_.setInterval(
        DeferredRetryIntervalMs);

    connect(&refreshTimer_, &QTimer::timeout,
            this, [this] {
        if (!refreshDeferred_)
            refreshLibrary();
    });

    connect(&deferredRefreshTimer_, &QTimer::timeout,
            this, [this] {
        if (busy_ || !refreshDeferred_ || !filesystem_)
            return;

        if (!filesystem_->hasOpenFiles())
            refreshLibrary(true);
    });

    connect(&tray_, &TrayController::aboutRequested,
            this, &ApplicationController::showAbout);

    connect(&tray_, &TrayController::quitRequested,
            this, &ApplicationController::requestQuit);

    connect(&login_, &QDialog::finished,
            this, [this] {
        if (!tray_.isAvailable())
            requestQuit();
    });
}

ApplicationController::~ApplicationController()
{
    if (remoteStageProcess_) {
        remoteStageProcess_->disconnect(this);
        remoteStageProcess_->kill();
        remoteStageProcess_->waitForFinished(5000);
    }
    watcher_.waitForFinished();

    filesystem_.reset();
    engine_.reset();
}

void ApplicationController::start()
{
    if (!QDir().mkpath(stateDirectory_)) {
        QMessageBox::critical(
            nullptr, "RomM-On-Demand Desktop",
            "Unable to create application state directory.");
        QApplication::exit(1);
        return;
    }

    instanceLock_ = std::make_unique<QLockFile>(
        QDir(stateDirectory_).filePath("desktop.lock"));

    instanceLock_->setStaleLockTime(0);

    if (!instanceLock_->tryLock(0)) {
        const auto message =
            instanceLock_->error() == QLockFile::LockFailedError
                ? "Another desktop application instance is running."
                : "Unable to acquire the application instance lock.";

        QMessageBox::warning(
            nullptr, "RomM-On-Demand Desktop", message);
        QApplication::exit(1);
        return;
    }

#ifdef Q_OS_WIN
    const auto installationRoot = QApplication::applicationDirPath();
#elif defined(Q_OS_MACOS)
    const auto installationRoot = QDir(QApplication::applicationDirPath()).absoluteFilePath("../..");
#else
    const auto installationRoot = QDir(QApplication::applicationDirPath()).absoluteFilePath("..");
#endif
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
    const QFileInfo journal(macBundleTransactionPath(QDir::cleanPath(installationRoot)));
#else
    const QFileInfo journal(QDir(installationRoot).filePath(".romm-update-transaction.json"));
#endif
    if (journal.exists() || journal.isSymLink()) {
        QProcess recovery;
        recovery.start(maintenanceExecutable(), {"--recover"});
        if (!recovery.waitForStarted(5000) || !recovery.waitForFinished(120000) ||
            recovery.exitStatus() != QProcess::NormalExit || recovery.exitCode() != 0) {
            QMessageBox::critical(nullptr, "Update Recovery",
                "An interrupted update could not be recovered. " +
                QString::fromUtf8(recovery.readAllStandardError()));
            QApplication::exit(1);
            return;
        }
    }

#if defined(Q_OS_WIN) || (defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION)
    const auto launch = QApplication::arguments();
    if (launch.size() == 4 && launch.at(1) == "--cleanup-maintenance") {
        const QFileInfo worker(launch.at(2));
        static const QRegularExpression workerName("^maintenance-worker-[A-Za-z0-9]{6}$");
        if (worker.isDir() && !worker.isSymLink() &&
            worker.absolutePath() == QFileInfo(stateDirectory_).canonicalFilePath() &&
            workerName.match(worker.fileName()).hasMatch()) {
            const auto path = worker.absoluteFilePath();
            QTimer::singleShot(3000, this, [path] {
#ifdef Q_OS_WIN
                const QDir directory(path);
                for (const auto& file : directory.entryInfoList(
                         {"*.dll", "romm-engine-maintenance.exe"}, QDir::Files | QDir::NoSymLinks))
                    QFile::remove(file.absoluteFilePath());
#else
                const auto bundle = QDir(path).filePath("Maintenance.app");
                if (QFileInfo(bundle).canonicalFilePath() == bundle)
                    QDir(bundle).removeRecursively();
#endif
                QDir().rmdir(path);
            });
        }
    }
#endif

    loadPreferences();

    tray_.setState(ConnectionState::Disconnected);
    tray_.show();

    connect(&tray_, &TrayController::updateRequested, this, &ApplicationController::requestUpdateCheck);
    QString installed;
    try { installed = desktop::engineApi().library.version(); } catch (...) {}
    updates_.setInstalled(maintenanceExecutable(), installed, ROMM_DESKTOP_VERSION);
    connect(&updates_, &UpdateChecker::completed, this,
        [this, installed](const QString& engine, const QString& desktopVersion,
                          const QString& errors, bool manual) {
            if (remoteStageProcess_ || updatePromptOpen_ || !pendingMaintenance_.isEmpty()) return;
#if !ROMM_DESKTOP_PRODUCTION
            if (QApplication::arguments().contains("--staged-engine-update") ||
                QApplication::arguments().contains("--staged-desktop-update") ||
                qEnvironmentVariableIsEmpty("ROMM_TEST_MANIFEST_URL")) return;
#endif
            const bool engineAvailable =
                (!engine.isEmpty() && installed.isEmpty()) ||
                UpdateChecker::newer(engine, installed);

            const bool desktopAvailable =
                !installed.isEmpty() &&
                UpdateChecker::newer(desktopVersion, ROMM_DESKTOP_VERSION);

            if (engineAvailable || desktopAvailable || errors.isEmpty()) {
                tray_.setAvailableUpdates(
                    engineAvailable ? engine : QString{},
                    desktopAvailable ? desktopVersion : QString{},
                    !manual);
            }

            if (engineAvailable) {
                stageRemoteUpdate("engine", engine, manual, installed);
                return;
            }

            if (desktopAvailable) {
                stageRemoteUpdate("desktop", desktopVersion, manual, installed);
                return;
            }
            if (manual) {
                const auto fallback = installed.isEmpty() ? "No compatible engine package is available." :
                    "No newer compatible stable releases found.";
                QMessageBox::information(nullptr, "Check for Updates", errors.isEmpty() ? fallback : errors);
            }
        });
    updates_.start();

    try {
        EngineClient engine(stateDirectory_.toStdString());
        savedConnectionAvailable_ = engine.hasConnection();
    } catch (const std::exception& error) {
        tray_.setState(ConnectionState::Error);
        login_.setStatus(QString::fromUtf8(error.what()));
        showLogin();
        updates_.check(false);
        return;
    }

    login_.setSavedConnectionAvailable(
        savedConnectionAvailable_);

    if (!savedConnectionAvailable_) {
        showLogin();
        return;
    }

    if (preferences_.autoConnect) {
        connectSaved();
    } else if (!tray_.isAvailable()) {
        showLogin();
    }
}

void ApplicationController::loadPreferences()
{
    QSettings settings;

    settings.beginGroup(EnvironmentName);

    preferences_.server =
        settings.value("server").toString();

    preferences_.username =
        settings.value("username").toString();

    preferences_.libraryLocation =
        settings.value(
            "libraryLocation",
            QDir::home().filePath(
#if ROMM_DESKTOP_PRODUCTION
            "RomM_Library"
#else
            "RomM_Library_Native"
#endif
        ))
        .toString();

    preferences_.startAtLogin =
        createStartupIntegration()->isEnabled();

    preferences_.autoConnect =
        settings.value("autoConnect", true).toBool();

    preferences_.automaticCache = settings.value(
        "automaticCache", !QFileInfo::exists(QDir(stateDirectory_).filePath("config.json"))).toBool();

    settings.endGroup();

    login_.setDetails(preferences_);
}

bool ApplicationController::savePreferences(
    const LoginDetails& details)
{
    auto candidate = details;
    candidate.password.clear();

    auto startup = createStartupIntegration();
    bool previousStartup = false;
    bool startupChanged = false;

    try {
        previousStartup = startup->isEnabled();

        if (previousStartup != candidate.startAtLogin) {
            startup->setEnabled(candidate.startAtLogin);
            startupChanged = true;
        }

    } catch (const std::exception& error) {
        qWarning() << "Unable to configure startup:"
                   << error.what();
        return false;
    }

    QSettings settings;

    settings.setAtomicSyncRequired(true);
    settings.beginGroup(EnvironmentName);

    settings.setValue("server", candidate.server);
    settings.setValue("username", candidate.username);

    settings.setValue(
        "libraryLocation", candidate.libraryLocation);

    settings.setValue(
        "startAtLogin", candidate.startAtLogin);

    settings.setValue(
        "autoConnect", candidate.autoConnect);

    settings.setValue("automaticCache", candidate.automaticCache);
    settings.endGroup();
    settings.sync();

    if (settings.status() != QSettings::NoError) {
        qWarning() << "Unable to persist desktop preferences:"
                   << settings.status();

        if (startupChanged) {
            try {
                startup->setEnabled(previousStartup);
            } catch (const std::exception& error) {
                qWarning() << "Unable to restore startup:"
                           << error.what();
            }
        }

        return false;
    }

    preferences_ = candidate;

    return true;
}

void ApplicationController::connectFromTray()
{
    if (busy_ || settingsOpen_)
        return;

    if (savedConnectionAvailable_)
        connectSaved();
    else
        showLogin();
}

void ApplicationController::connectFromLogin()
{
    if (busy_ || settingsOpen_)
        return;

    const auto details = login_.details();

    if (savedConnectionAvailable_ &&
        details.password.isEmpty()) {

        if (details.server != preferences_.server ||
            details.username != preferences_.username) {

            login_.setStatus(
                "Enter your password when changing "
                "the server or username.");

            return;
        }

        if (details.libraryLocation.isEmpty() ||
            !QDir::isAbsolutePath(details.libraryLocation)) {

            login_.setStatus(
                "Select an absolute library location.");

            return;
        }

        pendingPreferences_ = details;
        preferencesPending_ = true;

        if (filesystem_ && filesystem_->isMounted()) {
            if (QDir::cleanPath(details.libraryLocation) !=
                libraryLocation_) {

                preferencesPending_ = false;

                login_.setStatus(
                    "Disconnect before changing "
                    "the library location.");

                return;
            }

            const bool saved = savePreferences(details);
            preferencesPending_ = false;

            if (!saved) {
                login_.setStatus(
                    "Unable to persist desktop preferences.");
                return;
            }

            login_.setStatus("Preferences saved.");

            if (tray_.isAvailable())
                login_.hide();

            return;
        }

        connectSaved();
        return;
    }

    authenticate(true);
}

void ApplicationController::mountConnectedEngine(
    std::unique_ptr<EngineClient> engine,
    const QString& location)
{
    auto filesystem = createVirtualFilesystem();

    const auto& preferences = preferencesPending_ ? pendingPreferences_ : preferences_;
    if (preferences.automaticCache) {
        const auto recommended = recommendedCacheMiB(physicalRamBytes());
        if (recommended) {
            const auto current = QJsonDocument::fromJson(
                QByteArray::fromStdString(engine->getSettings())).object();
            const auto cache = current.value("cache").toObject();
            const auto budget = std::max<double>(recommended,
                cache.value("block_size_mib").toDouble(1));
            if (cache.value("max_size_mib").toDouble() != budget) {
                const QJsonObject update{{"cache", QJsonObject{{"max_size_mib", budget}}}};
                engine->setSettings(QJsonDocument(update).toJson(QJsonDocument::Compact).toStdString());
            }
        } else {
            qWarning() << "Unable to detect physical RAM; retaining cache budget";
        }
    }

    engine->connect(false);

    filesystem->mount(
        engine->nativeHandle(),
        location.toStdString());

    if (!filesystem->isMounted())
        throw std::runtime_error(
            "Virtual filesystem failed to start");

    // Confirm that the mounted root responds to filesystem requests.
    if (!QDir(location).exists())
        throw std::runtime_error(
            "Mounted library is not accessible");

    libraryLocation_ = location;
    engine_ = std::move(engine);
    filesystem_ = std::move(filesystem);
}

void ApplicationController::connectSaved()
{
    if (busy_ || filesystem_)
        return;

    const auto location = QDir::cleanPath(
        preferencesPending_
            ? pendingPreferences_.libraryLocation
            : preferences_.libraryLocation);

    if (!QDir::isAbsolutePath(location)) {
        preferencesPending_ = false;
        login_.setStatus("Invalid library location.");
        tray_.setState(ConnectionState::Error);
        showLogin();
        return;
    }

    busy_ = true;
    saveRequested_ = true;
    disconnectRequested_ = false;

    login_.setBusy(true);
    login_.setStatus("Connecting using saved credentials...");

    tray_.setState(ConnectionState::Connecting);

    watcher_.setFuture(QtConcurrent::run(
        [this, location]() -> OperationResult {
        try {
            auto engine = std::make_unique<EngineClient>(
                stateDirectory_.toStdString());

            if (!engine->hasConnection())
                throw std::runtime_error(
                    "No saved connection is available");

            mountConnectedEngine(
                std::move(engine), location);

            return {
                true, false,
                "Connected. Virtual library is available."
            };

        } catch (const std::exception& error) {
            return {
                false, false,
                QString::fromUtf8(error.what())
            };
        }
    }));
}

void ApplicationController::showSettings()
{
    if (busy_ || settingsOpen_)
        return;

    settingsOpen_ = true;

    stopRefreshTimers();

    bool configureConnection = false;

    try {
        std::unique_ptr<EngineClient> temporary;

        EngineClient* client = engine_.get();

        if (!client) {
            temporary = std::make_unique<EngineClient>(
                stateDirectory_.toStdString());

            client = temporary.get();
        }

        SettingsDialog dialog(
            *client,
            preferences_,
            engine_ != nullptr,
            savedConnectionAvailable_,
            &login_);

        if (dialog.exec() == QDialog::Accepted) {
            if (!savePreferences(dialog.preferences())) {
                QMessageBox::warning(
                    &login_,
                    "Preferences not saved",
                    "Unable to persist desktop preferences.");
            }

            login_.setDetails(preferences_);
        }

        configureConnection =
            dialog.changeCredentialsRequested();

    } catch (const std::exception& error) {
        QMessageBox::warning(
            &login_,
            "Settings unavailable",
            QString::fromUtf8(error.what()));
    }

    settingsOpen_ = false;

    if (filesystem_ && filesystem_->isMounted())
        startRefreshTimers();

    if (configureConnection)
        showLogin();

    if (quitRequested_) {
        quitRequested_ = false;
        requestQuit();
    }
}

void ApplicationController::showLogin()
{
    login_.show();
    login_.raise();
    login_.activateWindow();
}

void ApplicationController::authenticate(
    bool save, bool allowHttp)
{
    if (busy_ || settingsOpen_)
        return;

    if (filesystem_ && filesystem_->isMounted()) {
        login_.setStatus(
            "Disconnect the library before changing credentials.");
        return;
    }

    const auto details = login_.details();

    if (details.server.isEmpty() ||
        details.username.isEmpty() ||
        details.password.isEmpty()) {
        login_.setStatus(
            "Enter your server, username and password.");
        return;
    }

    if (save &&
        (details.libraryLocation.isEmpty() ||
         !QDir::isAbsolutePath(details.libraryLocation))) {

        login_.setStatus("Select an absolute library location.");
        return;
    }

    if (save) {
        pendingPreferences_ = details;
        pendingPreferences_.password.clear();
        preferencesPending_ = true;
    }

    busy_ = true;
    saveRequested_ = save;
    disconnectRequested_ = false;

    login_.setBusy(true);
    login_.setStatus("Contacting RomM server...");

    tray_.setState(ConnectionState::Connecting);

    const auto stateDirectory = stateDirectory_;

    watcher_.setFuture(QtConcurrent::run(
        [this, details, stateDirectory, save, allowHttp]() mutable
            -> OperationResult {
        bool credentialsSaved = false;

        try {
            const auto server = details.server.toStdString();
            const auto username = details.username.toStdString();
            const auto password = details.password.toStdString();

            const auto protocol = EngineClient::probe(server);

            switch (protocol) {
            case ROMM_PROTOCOL_HTTPS_AVAILABLE:
                allowHttp = false;
                break;

            case ROMM_PROTOCOL_HTTP_APPROVAL_REQUIRED:
                if (!allowHttp) {
                    return {
                        false, true,
                        "This server requires an HTTP connection."
                    };
                }
                break;

            case ROMM_PROTOCOL_CERTIFICATE_FAILURE:
                return {
                    false, false,
                    "HTTPS certificate validation failed."
                };

            default:
                return {
                    false, false,
                    "Unable to reach the RomM server."
                };
            }

            if (!save) {
                QTemporaryDir temporary;

                if (!temporary.isValid())
                    throw std::runtime_error(
                        "Unable to create temporary state directory");

                EngineClient engine(
                    temporary.path().toStdString());

                engine.testCredentials(
                    server, username, password, allowHttp);

                return {
                    true, false,
                    "Connection test successful."
                };
            }

            if (!QDir().mkpath(stateDirectory))
                throw std::runtime_error(
                    "Unable to create application state directory");

            auto engine = std::make_unique<EngineClient>(
                stateDirectory.toStdString());

            engine->saveCredentials(
                server, username, password, allowHttp);

            credentialsSaved = true;

            const auto location =
                QDir::cleanPath(details.libraryLocation);

            mountConnectedEngine(
                std::move(engine), location);

            return {
                true, false,
                "Connected. Virtual library is available.",
                credentialsSaved
            };

        } catch (const std::exception& error) {
            return {
                false, false,
                QString::fromUtf8(error.what()),
                credentialsSaved
            };
        }
    }));
}

void ApplicationController::operationFinished()
{
    const auto result = watcher_.result();

    busy_ = false;
    login_.setBusy(false);

    if (refreshRequested_) {
        finishRefresh(result);
        return;
    }

    const bool shouldQuit = quitRequested_;
    quitRequested_ = false;

    if (result.needsHttpApproval) {
        if (shouldQuit) {
            preferencesPending_ = false;
            requestQuit();
            return;
        }

        const auto answer = QMessageBox::warning(
            &login_,
            "Unencrypted connection",
            "This server requires HTTP. Your credentials "
            "and game data will not be protected by TLS.\n\n"
            "Do you want to continue?",
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);

        if (answer == QMessageBox::Yes) {
            authenticate(saveRequested_, true);
        } else {
            preferencesPending_ = false;
            tray_.setState(ConnectionState::Disconnected);
            login_.setStatus("HTTP connection declined.");
        }

        return;
    }

    const bool mounted =
        filesystem_ && filesystem_->isMounted();

    login_.setStatus(result.message);

    if (disconnectRequested_) {
        disconnectRequested_ = false;
        if (!result.success) {
            pendingMaintenance_.clear();
            remoteStageDirectory_.reset();
        }

        const bool recovering = filesystemRecovery_;
        filesystemRecovery_ = false;

        if (recovering) {
            refreshDeferred_ = false;

            tray_.setState(
                ConnectionState::Error,
                "Library filesystem disconnected unexpectedly",
                mounted);

            login_.setStatus(
                "Library filesystem disconnected unexpectedly.");

            if (!result.success)
                qWarning() << "Filesystem cleanup:"
                           << result.message;

            if (shouldQuit && result.success)
                requestQuit();

            return;
        }

        if (!mounted)
            refreshDeferred_ = false;

        if (mounted)
            startRefreshTimers();

        tray_.setState(
            result.success
                ? ConnectionState::Disconnected
                : ConnectionState::Error,
            result.success
                ? QString()
                : QString("Disconnect failed"),
            mounted);

        if (!result.success) {
            QMessageBox::warning(
                &login_, "Disconnect failed", result.message);
        }

        if (shouldQuit && result.success)
            requestQuit();

        return;
    }

    bool preferencesSaved = true;

    if (result.credentialsSaved ||
        (result.success && saveRequested_ && mounted)) {

        savedConnectionAvailable_ = true;

        if (preferencesPending_)
            preferencesSaved =
                savePreferences(pendingPreferences_);

        login_.setSavedConnectionAvailable(true);
        login_.clearPassword();
    }

    preferencesPending_ = false;

    tray_.setState(
        result.success && preferencesSaved
            ? mounted
                ? ConnectionState::Connected
                : ConnectionState::Disconnected
            : ConnectionState::Error,
        {},
        mounted);

    if (!preferencesSaved) {
        login_.setStatus(
            result.message +
            "\nUnable to persist desktop preferences.");

        QMessageBox::warning(
            &login_,
            "Preferences not saved",
            "Desktop preferences could not be written to disk.");

        showLogin();

    } else if (!result.success) {
        showLogin();

    } else if (saveRequested_ && mounted &&
               tray_.isAvailable()) {
        login_.hide();
    }

    if (mounted)
        startRefreshTimers();

    if (shouldQuit) {
        requestQuit();
        return;
    }

    // The engine connection and filesystem mount are complete.
    // Refresh the catalog separately, without delaying access
    // to the existing virtual library.
    if (result.success && saveRequested_ && mounted) {
        qInfo() << "ROD-Desktop: connected; library available";

        QTimer::singleShot(0, this, [this] {
            refreshLibrary();
        });
    }
}

void ApplicationController::checkFilesystemHealth()
{
    if (busy_ || settingsOpen_ || !filesystem_)
        return;

    if (filesystem_->isMounted())
        return;

    stopRefreshTimers();

    refreshDeferred_ = false;
    filesystemRecovery_ = true;

    qWarning() << "ROD-Desktop: unexpected filesystem loss";

    disconnectLibrary();
}

void ApplicationController::requestUpdateCheck()
{
#if !ROMM_DESKTOP_PRODUCTION
    const auto args = QApplication::arguments();
    if (args.size() == 6 && (args.at(1) == "--staged-engine-update" ||
                             args.at(1) == "--staged-desktop-update")) {
        offerStagedUpdate(args.at(1) == "--staged-desktop-update", args.mid(2));
        return;
    }
#endif
    if (remoteStageProcess_ || updatePromptOpen_ || !pendingMaintenance_.isEmpty()) return;
    updates_.check(true);
}

void ApplicationController::stageRemoteUpdate(const QString& component, const QString& version,
                                              bool manual, const QString& installed)
{
    const bool reportErrors = manual || installed.isEmpty();
    if (remoteStageProcess_ || updatePromptOpen_ || !pendingMaintenance_.isEmpty()) return;
    const auto helper = maintenanceExecutable();
#if ROMM_DESKTOP_PRODUCTION
    const QString key;
    const QStringList arguments{"--stage-release", component, version, installed};
    if (!QFileInfo(helper).isExecutable()) return;
#else
    const auto key = qEnvironmentVariable("ROMM_TEST_UPDATE_PUBLIC_KEY_HEX");
    const QStringList arguments{"--stage-remote", component, version,
                                qEnvironmentVariable("ROMM_TEST_MANIFEST_URL"), key};
    if (key.size() != 64 || !QFileInfo(helper).isExecutable() ||
        !qEnvironmentVariableIsEmpty("ROMM_TEST_ENGINE")) {
        if (reportErrors) QMessageBox::warning(nullptr, "Check for Updates",
            "Remote staging requires an installed development helper, a trusted test key "
            "and no engine fixture override.");
        return;
    }
#endif
    remoteStageDirectory_ = std::make_unique<QTemporaryDir>(
        QDir(stateDirectory_).filePath("update-stage-XXXXXX"));
    if (!remoteStageDirectory_->isValid()) {
        remoteStageDirectory_.reset();
        if (reportErrors) QMessageBox::warning(nullptr, "Check for Updates", "Cannot create private update staging directory.");
        return;
    }
    const auto staging = remoteStageDirectory_->path();
    auto* process = new QProcess(this);
    remoteStageProcess_ = process;
    connect(process, &QProcess::errorOccurred, this, [this, process, reportErrors](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        remoteStageProcess_ = nullptr;
        remoteStageDirectory_.reset();
        process->deleteLater();
        if (reportErrors) QMessageBox::warning(nullptr, "Check for Updates", "Cannot launch update downloader.");
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this, process, component, key, staging, reportErrors, version](int code, QProcess::ExitStatus status) {
            const auto errors = QString::fromUtf8(process->readAllStandardError());
            remoteStageProcess_ = nullptr;
            process->deleteLater();
            if (status != QProcess::NormalExit || code != 0) {
                remoteStageDirectory_.reset();
                if (reportErrors) QMessageBox::warning(nullptr, "Check for Updates", "Update staging failed.\n" + errors);
                return;
            }
            const auto details = QJsonDocument::fromJson(
                process->readAllStandardOutput()).object();

            const auto notesVersion = details.value("version").toString();
            const auto releaseNotes = notesVersion == version
                ? details.value("notes").toString().left(32768)
                : QString{};

            const QDir directory(staging);
            offerStagedUpdate(component == "desktop", {
                directory.filePath("manifest.json"), directory.filePath("manifest.sig"),
                key, directory.filePath("component.bin")},
                reportErrors, releaseNotes, notesVersion);
            if (pendingMaintenance_.isEmpty()) remoteStageDirectory_.reset();
        });
    auto command = arguments;
    command.append(staging);
    process->start(helper, command);
}

void ApplicationController::offerStagedUpdate(
    bool desktopUpdate, const QStringList& metadata,
    bool reportErrors, const QString& releaseNotes,
    const QString& notesVersion)
{
    if (updatePromptOpen_ || remoteStageProcess_ || !pendingMaintenance_.isEmpty()) return;
    QScopedValueRollback<bool> promptGuard(updatePromptOpen_, true);
    const auto component = desktopUpdate ? QString("desktop") : QString("engine");
    if (metadata.size() != 4 || settingsOpen_ || busy_ || quitRequested_ ||
        (filesystem_ && filesystem_->hasOpenFiles())) {
        if (reportErrors) QMessageBox::information(nullptr, "Update deferred",
            "Close running games and finish current operations before updating. "
            "Use Check for Updates again when ready.");
        return;
    }
#if !ROMM_DESKTOP_PRODUCTION
    if (!qEnvironmentVariableIsEmpty("ROMM_TEST_ENGINE")) {
        if (reportErrors) QMessageBox::warning(nullptr, "Update", "Use an isolated installed layout, not an engine fixture override.");
        return;
    }
#endif
    const auto helper = maintenanceExecutable();
    if (!QFileInfo(helper).isFile() || !QFileInfo(helper).isExecutable()) {
        if (reportErrors) QMessageBox::warning(nullptr, "Update", "Maintenance executable is missing.");
        return;
    }
    QProcess check;
    QStringList checkArgs{desktopUpdate ? "--check-desktop" : "--check"};
    checkArgs.append(metadata);
    check.start(helper, checkArgs);
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
    constexpr int preflightTimeout = 120000;
#else
    constexpr int preflightTimeout = 45000;
#endif
    if (!check.waitForStarted(5000) || !check.waitForFinished(preflightTimeout) ||
        check.exitStatus() != QProcess::NormalExit || check.exitCode() != 0) {
        check.kill();
        check.waitForFinished(3000);
        if (reportErrors) QMessageBox::warning(nullptr, "Update",
            "Staged update failed authentication, compatibility or integrity verification.\n" +
            QString::fromUtf8(check.readAllStandardError()));
        return;
    }
    const auto targetVersion =
        QString::fromUtf8(check.readAllStandardOutput()).trimmed();

    if (stableVersion(targetVersion).isNull()) {
        if (reportErrors)
            QMessageBox::warning(nullptr, "Update",
                "Cannot determine the verified update version.");
        return;
    }

    QString installedVersion;
    if (desktopUpdate) {
        installedVersion = ROMM_DESKTOP_VERSION;
    } else {
        try {
            installedVersion = engineApi().library.version();
        } catch (...) {
            installedVersion = "Not installed";
        }
    }

    const QString product = desktopUpdate ? "Desktop" : "Engine";

    QDialog dialog;
    dialog.setWindowTitle("RomM-On-Demand " + product + " Update");
    dialog.resize(580, 440);

    QVBoxLayout layout(&dialog);

    QLabel versions(
        "Installed version: " + installedVersion +
        "\nAvailable version: " + targetVersion);

    versions.setTextFormat(Qt::PlainText);
    layout.addWidget(&versions);

    QLabel heading("What's new");
    layout.addWidget(&heading);

    QPlainTextEdit notes;
    notes.setReadOnly(true);
    notes.setPlainText(
        notesVersion == targetVersion && !releaseNotes.trimmed().isEmpty()
            ? releaseNotes
            : QString("Release notes are not available."));

    layout.addWidget(&notes, 1);

    QLabel restart(
        "The library will disconnect and the application will restart "
        "to complete the update.");

    restart.setWordWrap(true);
    layout.addWidget(&restart);

    QDialogButtonBox buttons(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    buttons.button(QDialogButtonBox::Ok)->setText("Install Update");
    buttons.button(QDialogButtonBox::Cancel)->setText("Later");
    buttons.button(QDialogButtonBox::Cancel)->setDefault(true);

    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    layout.addWidget(&buttons);

    if (dialog.exec() != QDialog::Accepted)
        return;
    pendingMaintenance_ = QStringList{desktopUpdate ? "--apply-desktop" : "--apply"};
    pendingMaintenance_.append(metadata);
    pendingMaintenance_.append(QString::number(QApplication::applicationPid()));
    requestQuit();
}

void ApplicationController::requestQuit()
{
    if (settingsOpen_) {
        quitRequested_ = true;
        return;
    }

    if (busy_) {
        quitRequested_ = true;
        login_.setStatus(
            "Waiting for the current operation to finish...");
        return;
    }

    if (filesystem_ && filesystem_->hasOpenFiles()) {
        pendingMaintenance_.clear();
        remoteStageDirectory_.reset();
        QMessageBox::warning(
            &login_, "Games are running",
            "Close all running games before quitting.");
        return;
    }

    if (filesystem_) {
        quitRequested_ = true;
        disconnectLibrary();
        return;
    }

    if (!pendingMaintenance_.isEmpty()) {
        auto helper = maintenanceExecutable();
        auto args = pendingMaintenance_;
        pendingMaintenance_.clear();
#ifdef Q_OS_WIN
        std::unique_ptr<QTemporaryDir> worker;
        if (args.first() == "--apply-desktop") {
            worker = std::make_unique<QTemporaryDir>(
                QDir(stateDirectory_).filePath("maintenance-worker-XXXXXX"));
            bool copied = worker->isValid();
            const QDir installed(QApplication::applicationDirPath());
            const auto workerName = QFileInfo(helper).fileName();
            if (copied) copied = QFile::copy(helper, worker->filePath(workerName));
            for (const auto& file : installed.entryInfoList({"*.dll"}, QDir::Files | QDir::NoSymLinks)) {
                if (copied && file.fileName().compare("romm.dll", Qt::CaseInsensitive) != 0)
                    copied = QFile::copy(file.absoluteFilePath(), worker->filePath(file.fileName()));
            }
            if (!copied) {
                QMessageBox::warning(nullptr, "Update", "Unable to prepare a private maintenance worker.");
                remoteStageDirectory_.reset();
                return;
            }
            helper = worker->filePath(workerName);
            args.prepend(installed.absolutePath());
            args.prepend("--installation-bin");
        }
#elif defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
        std::unique_ptr<QTemporaryDir> worker;
        if (args.first() == "--apply-desktop") {
            worker = std::make_unique<QTemporaryDir>(
                QDir(stateDirectory_).filePath("maintenance-worker-XXXXXX"));
            try {
                if (!worker->isValid()) throw std::runtime_error("Cannot create private maintenance worker");
                const auto bin = QApplication::applicationDirPath();
                const auto appBundle = QDir::cleanPath(QDir(bin).filePath("../.."));
                const auto copy = worker->filePath("Maintenance.app");
                copyMacBundle(appBundle, copy);
                if (!verifyMacReleaseCode(copy))
                    throw std::runtime_error("Copied maintenance bundle failed code-signature verification");
                helper = QDir(copy).filePath("Contents/MacOS/romm-engine-maintenance");
                args.prepend(bin);
                args.prepend("--installation-bin");
            } catch (const std::exception& error) {
                QMessageBox::warning(nullptr, "Update", QString::fromUtf8(error.what()));
                remoteStageDirectory_.reset();
                return;
            }
        }
#endif
        if (!QProcess::startDetached(helper, args)) {
            QMessageBox::warning(nullptr, "Update",
                "Unable to start maintenance; desktop has not exited.");
            remoteStageDirectory_.reset();
            return;
        }
#if defined(Q_OS_WIN) || (defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION)
        if (worker) worker->setAutoRemove(false);
#endif
        // Detached maintenance still needs these files after the desktop exits.
        if (remoteStageDirectory_) remoteStageDirectory_->setAutoRemove(false);
        remoteStageDirectory_.reset();
    }
    QApplication::quit();
}

void ApplicationController::disconnectLibrary()
{
    if (busy_ || settingsOpen_ || !filesystem_)
        return;

    if (filesystem_->hasOpenFiles()) {
        quitRequested_ = false;
        pendingMaintenance_.clear();
        remoteStageDirectory_.reset();

        QMessageBox::warning(
            &login_, "Games are running",
            "Close all running games before disconnecting.");

        return;
    }

    stopRefreshTimers();

    busy_ = true;
    saveRequested_ = false;
    disconnectRequested_ = true;

    login_.setBusy(true);
    tray_.setState(ConnectionState::Connecting);

    watcher_.setFuture(QtConcurrent::run(
        [this]() -> OperationResult {
        try {
            filesystem_->unmount();
            filesystem_.reset();

            auto engine = std::move(engine_);
            libraryLocation_.clear();

            if (engine)
                engine->disconnect();

            return {
                true, false,
                "Library disconnected."
            };
        } catch (const std::exception& error) {
            return {
                false, false,
                QString::fromUtf8(error.what())
            };
        }
    }));
}

void ApplicationController::startRefreshTimers()
{
    int interval = DefaultRefreshIntervalMs;

    if (engine_) {
        try {
            const auto document = QJsonDocument::fromJson(
                QByteArray::fromStdString(
                    engine_->getSettings()));

            const auto seconds = document.object()
                .value("catalog").toObject()
                .value("refresh_interval_seconds")
                .toDouble(900);

            if (seconds > 0) {
                interval = static_cast<int>(
                    std::min(
                        seconds * 1000.0,
                        static_cast<double>(
                            std::numeric_limits<int>::max())));
            }

        } catch (const std::exception& error) {
            qWarning() << "Unable to read refresh interval:"
                       << error.what();
        }
    }

    refreshTimer_.setInterval(interval);
    refreshTimer_.start();

    if (refreshDeferred_)
        deferredRefreshTimer_.start();
}

void ApplicationController::stopRefreshTimers()
{
    refreshTimer_.stop();
    deferredRefreshTimer_.stop();
}

void ApplicationController::refreshLibrary(bool reuseStaged)
{
    if (busy_ || settingsOpen_ || !filesystem_ ||
        !filesystem_->isMounted())
        return;

    busy_ = true;
    refreshRequested_ = true;
    saveRequested_ = false;
    disconnectRequested_ = false;

    stopRefreshTimers();

    login_.setBusy(true);
    login_.setStatus("Refreshing library in the background...");

    tray_.setState(
        ConnectionState::Connecting,
        "Refreshing library",
        true);

    watcher_.setFuture(QtConcurrent::run(
        [this, reuseStaged]() -> OperationResult {
        try {
            const bool published =
                filesystem_->refreshCatalog(reuseStaged);

            return {
                true,
                false,
                published
                    ? QString("Library refresh complete.")
                    : QString("Library update deferred."),
                false,
                published
            };

        } catch (const std::exception& error) {
            return {
                false,
                false,
                QString::fromUtf8(error.what())
            };
        }
    }));
}

void ApplicationController::finishRefresh(
    const OperationResult& result)
{
    refreshRequested_ = false;

    const bool shouldQuit = quitRequested_;
    quitRequested_ = false;

    const bool mounted =
        filesystem_ && filesystem_->isMounted();

    login_.setStatus(result.message);

    if (!mounted) {
        refreshDeferred_ = false;

        tray_.setState(
            ConnectionState::Error,
            "Library filesystem unavailable");

        if (shouldQuit)
            requestQuit();
        else
            checkFilesystemHealth();

        return;
    }

    if (!result.success) {
        refreshDeferred_ = false;

        tray_.setState(
            ConnectionState::Error,
            "Library refresh failed",
            mounted);

        qWarning() << "ROD-Desktop refresh:"
                   << result.message;

    } else if (!result.catalogPublished) {
        refreshDeferred_ = true;

        tray_.setState(
            ConnectionState::Connected,
            "Connected - library update pending");

        qInfo() << "ROD-Desktop: catalog publication deferred";

    } else {
        refreshDeferred_ = false;

        tray_.setState(ConnectionState::Connected);

        qInfo() << "ROD-Desktop: library refresh complete";
    }

    if (mounted)
        startRefreshTimers();

    if (shouldQuit)
        requestQuit();
}

void ApplicationController::openLibrary()
{
    if ((busy_ && !refreshRequested_) || !filesystem_ ||
        !filesystem_->isMounted())
        return;

    if (!QDesktopServices::openUrl(
            QUrl::fromLocalFile(libraryLocation_))) {
        QMessageBox::warning(
            &login_, "Open Library",
            "Unable to open the library in your file manager.");
    }
}

void ApplicationController::showAbout()
{
    QMessageBox about(&login_);
    about.setWindowTitle("About RomM On-Demand");
    about.setIconPixmap(
        QApplication::windowIcon().pixmap(64, 64));
    about.setTextFormat(Qt::RichText);
    about.setStandardButtons(QMessageBox::Ok);
    about.setText(
        QString(
            "<h2>RomM-On-Demand</h2>"
            "<p>&copy; 2026 Joonboi</p>"
            "<p>Desktop version: %1<br>"
            "Engine version: %2</p>"
            "<p>Licensed under the MIT License.</p>"
            "<p>Independent, unofficial RomM integration.</p>"
            "<p>Original RomM logo incorporated with permission. "
            "Rights to the original artwork remain with "
            "their respective owners.</p>"
            "<p><a href=\"https://github.com/joonboi/RomM-On-Demand\">"
            "RomM-On-Demand project</a><br>"
            "<a href=\"https://romm.app/\">RomM project</a></p>")
            .arg(ROMM_DESKTOP_VERSION)
            .arg([] { try { return desktop::engineApi().library.version(); } catch (...) { return QString("Unavailable"); } }()));

    AboutKeyListener listener(about);

    qApp->installEventFilter(&listener);
    about.exec();
    qApp->removeEventFilter(&listener);
}

}
