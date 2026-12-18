#pragma once

#include <QObject>
#include <QFutureWatcher>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QProcess>
#include <memory>
#include <QLockFile>
#include <QTimer>

#include "../engine/EngineClient.hpp"
#include "../update/UpdateChecker.hpp"
#include "../platform/VirtualFilesystem.hpp"

#include "../gui/LoginDialog.hpp"
#include "../tray/TrayController.hpp"

namespace desktop {

struct OperationResult {
    bool success = false;
    bool needsHttpApproval = false;
    QString message;
    bool credentialsSaved = false;
    bool catalogPublished = false;
};

class ApplicationController final : public QObject {
    Q_OBJECT

public:
    explicit ApplicationController(QObject* parent = nullptr);
    ~ApplicationController() override;

    void start();

private:
    void authenticate(bool save, bool allowHttp = false);
    void operationFinished();
    void requestQuit();
    void requestUpdateCheck();
    void stageRemoteUpdate(const QString& component, const QString& version, bool manual, const QString& installed);
    void offerStagedUpdate(
        bool desktopUpdate,
        const QStringList& metadata,
        bool reportErrors = true,
        const QString& releaseNotes = {},
        const QString& notesVersion = {});
    void showLogin();
    void showSettings();
    void showAbout();
    void disconnectLibrary();
    void openLibrary();

    void refreshLibrary(bool reuseStaged = false);
    void finishRefresh(const OperationResult& result);
    void startRefreshTimers();
    void stopRefreshTimers();
    void checkFilesystemHealth();

    void connectSaved();
    void connectFromTray();
    void connectFromLogin();
    void loadPreferences();
    bool savePreferences(const LoginDetails& details);
    void mountConnectedEngine(
        std::unique_ptr<EngineClient> engine,
        const QString& location);

    LoginDetails preferences_;
    LoginDetails pendingPreferences_;

    bool savedConnectionAvailable_ = false;
    bool preferencesPending_ = false;

    std::unique_ptr<QLockFile> instanceLock_;

    std::unique_ptr<EngineClient> engine_;
    std::unique_ptr<VirtualFilesystem> filesystem_;
    QString libraryLocation_;
    bool disconnectRequested_ = false;
    bool filesystemRecovery_ = false;

    QTimer filesystemHealthTimer_;
    QTimer refreshTimer_;
    QTimer deferredRefreshTimer_;

    bool refreshRequested_ = false;
    bool refreshDeferred_ = false;

    static constexpr int DefaultRefreshIntervalMs = 900000;
    bool settingsOpen_ = false;
    static constexpr int DeferredRetryIntervalMs = 5000;

    LoginDialog login_;
    TrayController tray_;
    UpdateChecker updates_;
    QFutureWatcher<OperationResult> watcher_;

    QString stateDirectory_;

    bool busy_ = false;
    bool saveRequested_ = false;
    bool quitRequested_ = false;
    QStringList pendingMaintenance_;
    std::unique_ptr<QTemporaryDir> remoteStageDirectory_;
    QProcess* remoteStageProcess_ = nullptr;
    bool updatePromptOpen_ = false;
};

}
