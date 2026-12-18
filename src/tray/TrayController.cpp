#include "TrayController.hpp"

#include <QAction>
#include <QIcon>
#include <QStringList>

namespace desktop {

TrayController::TrayController(QObject* parent)
    : QObject(parent)
{
    status_ = menu_.addAction("Disconnected");
    status_->setEnabled(false);

    menu_.addSeparator();

    openLibrary_ = menu_.addAction("Open Library");
    refresh_ = menu_.addAction("Refresh Library");
    connection_ = menu_.addAction("Connect");

    menu_.addSeparator();

    settings_ = menu_.addAction("Settings");
    updates_ = menu_.addAction("Check for Updates");
    connect(updates_, &QAction::triggered, this, &TrayController::updateRequested);
    auto* about = menu_.addAction("About");

    menu_.addSeparator();

    auto* quit = menu_.addAction("Quit");

    connect(connection_, &QAction::triggered,
            this, [this] {
        if (libraryAvailable_)
            emit disconnectRequested();
        else
            emit connectRequested();
    });

    connect(openLibrary_, &QAction::triggered,
            this, &TrayController::openLibraryRequested);

    connect(refresh_, &QAction::triggered,
            this, &TrayController::refreshRequested);

    connect(settings_, &QAction::triggered,
            this, &TrayController::settingsRequested);

    connect(about, &QAction::triggered,
            this, &TrayController::aboutRequested);

    connect(quit, &QAction::triggered,
            this, &TrayController::quitRequested);

    tray_.setContextMenu(&menu_);

    refreshAnimation_.setInterval(500);

    connect(
        &refreshAnimation_, &QTimer::timeout,
        this, [this] {
            refreshGreen_ = !refreshGreen_;

            tray_.setIcon(QIcon(
                refreshGreen_
                    ? ":/icons/connected.svg"
                    : ":/icons/connecting.svg"));
        });

    setState(ConnectionState::Disconnected);
}

void TrayController::setState(
    ConnectionState state,
    const QString& description,
    bool libraryAvailable)
{
    refreshAnimation_.stop();
    refreshGreen_ = true;

    state_ = state;

    libraryAvailable_ =
        state == ConnectionState::Connected ||
        libraryAvailable;

    QString label;
    QString icon;

    switch (state) {
    case ConnectionState::Disconnected:
        label = "Disconnected";
        icon = "disconnected";
        break;

    case ConnectionState::Connecting:
        label = "Connecting";
        icon = "connecting";
        break;

    case ConnectionState::Connected:
        label = "Connected";
        icon = "connected";
        break;

    case ConnectionState::Error:
        label = "Error";
        icon = "error";
        break;
    }

    if (!description.isEmpty())
        label = description;

    const bool refreshing =
        state == ConnectionState::Connecting &&
        libraryAvailable_;

    if (refreshing) {
        tray_.setIcon(
            QIcon(":/icons/connected.svg"));

        refreshAnimation_.start();

    } else {
        tray_.setIcon(
            QIcon(":/icons/" + icon + ".svg"));
    }

    tray_.setToolTip("RomM-On-Demand Desktop - " + label);

    status_->setText(label);

    const bool connected = libraryAvailable_;

    const bool busy =
        state == ConnectionState::Connecting;

    connection_->setText(
        connected ? "Disconnect" : "Connect");

    connection_->setEnabled(!busy);
    openLibrary_->setEnabled(connected);
    refresh_->setEnabled(connected && !busy);
    settings_->setEnabled(!busy);
}

void TrayController::show()
{
    tray_.show();
}

bool TrayController::isAvailable() const
{
    return QSystemTrayIcon::isSystemTrayAvailable();
}

void TrayController::setAvailableUpdates(
    const QString& engine,
    const QString& desktop,
    bool notify)
{
    const bool changed =
        availableEngine_ != engine ||
        availableDesktop_ != desktop;

    availableEngine_ = engine;
    availableDesktop_ = desktop;

    QStringList available;

    if (!engine.isEmpty())
        available.append("Engine " + engine);

    if (!desktop.isEmpty())
        available.append("Desktop " + desktop);

    updates_->setText(available.isEmpty()
        ? "Check for Updates"
        : "Check for Updates (available)");

    if (notify && changed && !available.isEmpty() &&
        QSystemTrayIcon::supportsMessages()) {
        tray_.showMessage(
            "RomM-On-Demand — Updates available",
            available.join("\n") +
                "\nUse Check for Updates when ready.",
            QSystemTrayIcon::Information,
            10000);
    }
}

}
