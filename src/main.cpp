#include <QApplication>
#include <QIcon>
#include <QTimer>
#include <QTextStream>
#include <QSaveFile>
#include <QFileInfo>
#include <cstring>
#include "engine/EngineApi.hpp"

#include "application/ApplicationController.hpp"
#ifdef Q_OS_MACOS
#include "../platforms/macos/DockVisibility.hpp"
#endif

int main(int argc, char* argv[])
{
    // Headless identity and complete engine API probe for the maintenance helper.
    // No settings, network connection or mounted filesystem is touched.
    const bool fileProbe = argc == 3 && std::strcmp(argv[1], "--update-probe-file") == 0;
    if (fileProbe || (argc == 2 && std::strcmp(argv[1], "--update-probe") == 0)) {
        QCoreApplication probe(argc, argv);
        try {
            const auto engineVersion = desktop::engineApi().library.version();
            const auto identity = QStringLiteral(ROMM_DESKTOP_VERSION) + ' ' + engineVersion + '\n';
            if (fileProbe) {
                const auto path = probe.arguments().at(2);
                if (!QDir::isAbsolutePath(path) || QFileInfo::exists(path) ||
                    QFileInfo(path).isSymLink()) return 1;
                QSaveFile output(path);
                output.setDirectWriteFallback(false);
                const auto bytes = identity.toUtf8();
                if (!output.open(QIODevice::WriteOnly) ||
                    output.write(bytes) != bytes.size() || !output.commit()) return 1;
            } else {
                QTextStream(stdout) << identity << Qt::flush;
            }
            return 0;
        } catch (const std::exception& error) {
            qCritical() << error.what();
            return 1;
        }
    }

    QApplication app(argc, argv);

    app.setApplicationName("RomM On-Demand");
    app.setApplicationDisplayName("RomM-On-Demand Desktop");
    app.setOrganizationName("RomM-On-Demand");
    app.setApplicationVersion(ROMM_DESKTOP_VERSION);
    app.setWindowIcon(QIcon(":/icons/connected.svg"));
    app.setQuitOnLastWindowClosed(false);

#ifdef Q_OS_MACOS
    desktop::DockVisibility dockVisibility(app);
#endif
    desktop::ApplicationController controller;

    QTimer::singleShot(
        0, &controller,
        &desktop::ApplicationController::start);

    return app.exec();
}
