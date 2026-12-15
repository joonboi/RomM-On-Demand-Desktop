find_package(Threads REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

set(WINFSP_ROOT "C:/Program Files (x86)/WinFsp" CACHE PATH "WinFsp SDK directory")

# Determine the target architecture independently of the CMake generator.
set(ROMM_WINDOWS_ARCH "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")

if(ROMM_WINDOWS_ARCH STREQUAL "")
    set(ROMM_WINDOWS_ARCH "${CMAKE_GENERATOR_PLATFORM}")
endif()

string(TOLOWER "${ROMM_WINDOWS_ARCH}" ROMM_WINDOWS_ARCH)

if(ROMM_WINDOWS_ARCH STREQUAL "arm64")
    set(WINFSP_ARCH a64)
elseif(ROMM_WINDOWS_ARCH MATCHES "^(x64|amd64|x86_64)$")
    set(WINFSP_ARCH x64)
else()
    message(FATAL_ERROR "Unsupported Windows architecture: ${ROMM_WINDOWS_ARCH}")
endif()

message(STATUS "Windows target architecture: ${ROMM_WINDOWS_ARCH}")
message(STATUS "WinFsp library architecture: ${WINFSP_ARCH}")

find_path(WINFSP_INCLUDE_DIR NAMES winfsp/winfsp.h HINTS "${WINFSP_ROOT}/inc" REQUIRED)
find_library(WINFSP_LIBRARY NAMES "winfsp-${WINFSP_ARCH}" HINTS "${WINFSP_ROOT}/lib" REQUIRED)

add_library(romm-desktop-platform STATIC WindowsFilesystem.hpp WindowsFilesystem.cpp WindowsStartupIntegration.hpp WindowsStartupIntegration.cpp PlatformFactory.cpp)

target_include_directories(romm-desktop-platform PRIVATE "${WINFSP_INCLUDE_DIR}")
target_link_libraries(romm-desktop-platform PUBLIC romm-api-headers PRIVATE Qt6::Core Threads::Threads nlohmann_json::nlohmann_json "${WINFSP_LIBRARY}" advapi32 delayimp)
target_compile_definitions(romm-desktop-platform PRIVATE NOMINMAX UNICODE _UNICODE ROMM_DESKTOP_PRODUCTION=$<BOOL:${ROMM_DESKTOP_PRODUCTION}>)
target_link_libraries(romm-on-demand-desktop PRIVATE romm-desktop-platform)
target_link_options(romm-on-demand-desktop PRIVATE "/DELAYLOAD:winfsp-${WINFSP_ARCH}.dll")
