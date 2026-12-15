find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

pkg_check_modules(FUSE3 REQUIRED IMPORTED_TARGET fuse3)
pkg_get_variable(FUSE3_INCLUDE_ROOT fuse3 includedir)

add_library(romm-desktop-platform STATIC
    ../fuse/FuseFilesystem.hpp
    ../fuse/FuseFilesystem.cpp
    LinuxStartupIntegration.hpp
    LinuxStartupIntegration.cpp
    PlatformFactory.cpp
)

target_include_directories(romm-desktop-platform PRIVATE "${FUSE3_INCLUDE_ROOT}")

target_link_libraries(romm-desktop-platform
    PUBLIC
        romm-api-headers
    PRIVATE
        Qt6::Core
        PkgConfig::FUSE3
        Threads::Threads
        nlohmann_json::nlohmann_json
)

target_compile_definitions(romm-desktop-platform PRIVATE
    _FILE_OFFSET_BITS=64
    ROMM_DESKTOP_PRODUCTION=$<BOOL:${ROMM_DESKTOP_PRODUCTION}>
)

target_link_libraries(romm-on-demand-desktop PRIVATE
    romm-desktop-platform
)
