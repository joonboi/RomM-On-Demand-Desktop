#include "LinuxStartupIntegration.hpp"

#include <QCoreApplication>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <stdexcept>

namespace desktop {

namespace {

QString autostartPath()
{
    return QDir(
        QStandardPaths::writableLocation(
            QStandardPaths::ConfigLocation))
        .filePath(
#if ROMM_DESKTOP_PRODUCTION
            "autostart/romm-on-demand-desktop.desktop"
#else
            "autostart/romm-on-demand-desktop-development.desktop"
#endif
        );
}

QString escapeExecutable(QString path)
{
    path.replace("\\", "\\\\");
    path.replace("\"", "\\\"");
    path.replace("`", "\\`");
    path.replace("$", "\\$");
    path.replace("%", "%%");

    path = "\"" + path + "\"";

    // Desktop Entry string escaping.
    path.replace("\\", "\\\\");

    return path;
}

}

bool LinuxStartupIntegration::isEnabled() const
{
    return QFileInfo::exists(autostartPath());
}

void LinuxStartupIntegration::setEnabled(bool enabled)
{
    const auto path = autostartPath();

    if (!enabled) {
        if (QFileInfo::exists(path) && !QFile::remove(path))
            throw std::runtime_error(
                "Unable to remove desktop autostart entry");

        return;
    }

    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        throw std::runtime_error(
            "Unable to create autostart directory");

    const auto executable =
        QCoreApplication::applicationFilePath();

    const QString contents =
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=RomM-On-Demand Desktop\n"
        "Comment=Connect to your RomM library\n"
        "Exec=" + escapeExecutable(executable) + "\n"
        "Terminal=false\n"
        "X-GNOME-Autostart-enabled=true\n";

    QSaveFile file(path);

    if (!file.open(QIODevice::WriteOnly))
        throw std::runtime_error(
            "Unable to open desktop autostart entry");

    const auto data = contents.toUtf8();

    if (file.write(data) != data.size() || !file.commit())
        throw std::runtime_error(
            "Unable to save desktop autostart entry");
}

}
