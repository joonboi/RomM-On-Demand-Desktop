#pragma once

#include <QObject>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QString>
#include <QTimer>

class QAction;

namespace desktop {

enum class ConnectionState {
    Disconnected,
    Connecting,
    Connected,
    Error
};

class TrayController final : public QObject {
    Q_OBJECT

public:
    explicit TrayController(QObject* parent = nullptr);

    void setState(
        ConnectionState state,
        const QString& description = {},
        bool libraryAvailable = false);
    void show();
    bool isAvailable() const;
    void setAvailableUpdates(
        const QString& engine,
        const QString& desktop,
        bool notify);

signals:
    void connectRequested();
    void disconnectRequested();
    void openLibraryRequested();
    void refreshRequested();
    void settingsRequested();
    void aboutRequested();
    void updateRequested();
    void quitRequested();

private:
    QMenu menu_;
    QSystemTrayIcon tray_;

    QTimer refreshAnimation_;
    bool refreshGreen_ = true;

    QAction* status_;
    QAction* connection_;
    QAction* openLibrary_;
    QAction* refresh_;
    QAction* settings_;
    QAction* updates_;

    QString availableEngine_;
    QString availableDesktop_;

    ConnectionState state_ = ConnectionState::Disconnected;
    bool libraryAvailable_ = false;
};

}
