#include "WindowsStartupIntegration.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <stdexcept>

namespace desktop {
namespace {
QString startupEntry() {
#if ROMM_DESKTOP_PRODUCTION
    return "RomM-On-Demand-Desktop";
#else
    return "RomM-On-Demand-Desktop-Development";
#endif
}
QString registryPath() {
    return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
}
QString startupCommand() {
    return QStringLiteral("\"") + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QStringLiteral("\"");
}
}
bool WindowsStartupIntegration::isEnabled() const {
    QSettings registry(registryPath(), QSettings::NativeFormat);
    return registry.value(startupEntry()).toString() == startupCommand();
}
void WindowsStartupIntegration::setEnabled(bool enabled) {
    QSettings registry(registryPath(), QSettings::NativeFormat);
    if (enabled)
        registry.setValue(startupEntry(), startupCommand());
    else
        registry.remove(startupEntry());
    registry.sync();
    if (registry.status() != QSettings::NoError)
        throw std::runtime_error("Unable to update Windows startup registration");
}
}
