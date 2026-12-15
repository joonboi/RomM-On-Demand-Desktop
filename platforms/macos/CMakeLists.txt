find_package(Threads REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_path(MACFUSE_INCLUDE_DIR NAMES fuse3/fuse.h PATHS /usr/local/include REQUIRED)
find_library(MACFUSE_LIBRARY NAMES fuse3 PATHS /usr/local/lib REQUIRED)
add_library(romm-desktop-platform STATIC
    ../fuse/FuseFilesystem.cpp
    ../fuse/FuseFilesystem.hpp
    MacOSStartupIntegration.cpp
    MacOSStartupIntegration.hpp
    PlatformFactory.cpp
)
target_include_directories(romm-desktop-platform PRIVATE "${MACFUSE_INCLUDE_DIR}" "${MACFUSE_INCLUDE_DIR}/fuse3")
target_link_libraries(romm-desktop-platform PUBLIC romm-api-headers PRIVATE Qt6::Core Threads::Threads nlohmann_json::nlohmann_json "${MACFUSE_LIBRARY}")
target_compile_definitions(romm-desktop-platform PRIVATE ROMM_DESKTOP_PRODUCTION=$<BOOL:${ROMM_DESKTOP_PRODUCTION}>)
target_link_libraries(romm-on-demand-desktop PRIVATE romm-desktop-platform)

target_sources(romm-on-demand-desktop PRIVATE DockVisibility.mm DockVisibility.hpp)
find_library(APPKIT_FRAMEWORK AppKit REQUIRED)
target_link_libraries(romm-on-demand-desktop PRIVATE "${APPKIT_FRAMEWORK}")
