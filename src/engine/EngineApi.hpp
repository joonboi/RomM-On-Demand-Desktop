#pragma once
#include "RuntimeEngine.hpp"
#include "../update/MacEngineStore.hpp"
#include <QCoreApplication>
#include <QDir>
namespace desktop {
inline QString enginePath() {
    const auto dir = QCoreApplication::applicationDirPath();
#if !ROMM_DESKTOP_PRODUCTION
    const auto overridePath = qEnvironmentVariable("ROMM_TEST_ENGINE");
    if (!overridePath.isEmpty() && QDir::isAbsolutePath(overridePath))
        return overridePath;
#endif
#ifdef Q_OS_WIN
    return QDir(dir).filePath("romm.dll");
#elif defined(Q_OS_MACOS)
    const auto baseline = QDir(dir).filePath("../Frameworks/libromm.1.dylib");
#if ROMM_DESKTOP_PRODUCTION
    return externalMacEngine(baseline);
#else
    return baseline;
#endif
#else
    return QDir(dir).filePath("../lib/libromm.so.1");
#endif
}
struct EngineApi {
    explicit EngineApi(const QString& path = enginePath()) : library(path) {}
    RuntimeEngine library;
    decltype(&::romm_engine_create) romm_engine_create = library.resolve<decltype(&::romm_engine_create)>("romm_engine_create");
    decltype(&::romm_engine_destroy) romm_engine_destroy = library.resolve<decltype(&::romm_engine_destroy)>("romm_engine_destroy");
    decltype(&::romm_engine_configure) romm_engine_configure = library.resolve<decltype(&::romm_engine_configure)>("romm_engine_configure");
    decltype(&::romm_engine_configure_session) romm_engine_configure_session = library.resolve<decltype(&::romm_engine_configure_session)>("romm_engine_configure_session");
    decltype(&::romm_engine_has_connection) romm_engine_has_connection = library.resolve<decltype(&::romm_engine_has_connection)>("romm_engine_has_connection");
    decltype(&::romm_engine_forget_connection) romm_engine_forget_connection = library.resolve<decltype(&::romm_engine_forget_connection)>("romm_engine_forget_connection");
    decltype(&::romm_engine_connect) romm_engine_connect = library.resolve<decltype(&::romm_engine_connect)>("romm_engine_connect");
    decltype(&::romm_engine_disconnect) romm_engine_disconnect = library.resolve<decltype(&::romm_engine_disconnect)>("romm_engine_disconnect");
    decltype(&::romm_engine_refresh_catalog) romm_engine_refresh_catalog = library.resolve<decltype(&::romm_engine_refresh_catalog)>("romm_engine_refresh_catalog");
    decltype(&::romm_engine_stats) romm_engine_stats = library.resolve<decltype(&::romm_engine_stats)>("romm_engine_stats");
    decltype(&::romm_engine_test_connection) romm_engine_test_connection = library.resolve<decltype(&::romm_engine_test_connection)>("romm_engine_test_connection");
    decltype(&::romm_engine_list_files) romm_engine_list_files = library.resolve<decltype(&::romm_engine_list_files)>("romm_engine_list_files");
    decltype(&::romm_engine_list_files) romm_engine_list_content =
        library.resolveOptional<decltype(&::romm_engine_list_files)>(
            "romm_engine_list_content");

    bool hasUnifiedContent() const noexcept {
        return romm_engine_list_content != nullptr;
    }

    romm_result_t listContent(romm_engine_t* engine, char* buffer,
                              size_t capacity, size_t* required) {
        const auto enumerate = hasUnifiedContent()
            ? romm_engine_list_content
            : romm_engine_list_files;

        return enumerate(engine, buffer, capacity, required);
    }

    decltype(&::romm_engine_open_file) romm_engine_open_file = library.resolve<decltype(&::romm_engine_open_file)>("romm_engine_open_file");
    decltype(&::romm_engine_read_at) romm_engine_read_at = library.resolve<decltype(&::romm_engine_read_at)>("romm_engine_read_at");
    decltype(&::romm_engine_close_file) romm_engine_close_file = library.resolve<decltype(&::romm_engine_close_file)>("romm_engine_close_file");
    decltype(&::romm_engine_probe_protocol) romm_engine_probe_protocol = library.resolve<decltype(&::romm_engine_probe_protocol)>("romm_engine_probe_protocol");
    decltype(&::romm_engine_get_settings) romm_engine_get_settings = library.resolve<decltype(&::romm_engine_get_settings)>("romm_engine_get_settings");
    decltype(&::romm_engine_set_settings) romm_engine_set_settings = library.resolve<decltype(&::romm_engine_set_settings)>("romm_engine_set_settings");
    decltype(&::romm_engine_reset_settings) romm_engine_reset_settings = library.resolve<decltype(&::romm_engine_reset_settings)>("romm_engine_reset_settings");
    decltype(&::romm_abi_version) romm_abi_version = library.resolve<decltype(&::romm_abi_version)>("romm_abi_version");
    decltype(&::romm_version_string) romm_version_string = library.resolve<decltype(&::romm_version_string)>("romm_version_string");
    decltype(&::romm_result_string) romm_result_string = library.resolve<decltype(&::romm_result_string)>("romm_result_string");
};
inline EngineApi& engineApi() {
    static EngineApi api;
    return api;
}
}
