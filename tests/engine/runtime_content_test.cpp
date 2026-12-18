
#if ROMM_DESKTOP_PRODUCTION
#include "../../src/engine/RuntimeEngine.hpp"
#else
#include "../../src/engine/EngineApi.hpp"
#endif

#include <QCoreApplication>
#include <iostream>

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);

    if (argc != 3)
        return 2;

    const QString expected = QString::fromLocal8Bit(argv[2]);

    try {
#if ROMM_DESKTOP_PRODUCTION
        desktop::RuntimeEngine runtime(QString::fromLocal8Bit(argv[1]));

        const bool unified =
            runtime.resolveOptional<decltype(&::romm_engine_list_files)>(
                "romm_engine_list_content") != nullptr;

        const auto version = runtime.version();
#else
        desktop::EngineApi api(QString::fromLocal8Bit(argv[1]));
        const bool unified = api.hasUnifiedContent();
        const auto version = api.library.version();
#endif

        std::cout << "Engine version: "
                  << version.toStdString() << '\n';

        std::cout << "Unified content: "
                  << (unified ? "yes" : "no") << '\n';

        if (expected == "reject" ||
            unified != (expected == "yes"))
            return 1;

        std::cout << "PASS: Engine capability detection\n";
        return 0;

    } catch (const std::exception& e) {
        if (expected == "reject" &&
            QString::fromUtf8(e.what()) ==
                "The RomM engine needs updating.") {

            std::cout << "PASS: Production rejected prerelease engine\n";
            return 0;
        }

        std::cerr << e.what() << '\n';
        return 1;
    }
}
