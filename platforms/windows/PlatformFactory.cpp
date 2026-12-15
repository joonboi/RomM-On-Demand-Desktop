#include "../../src/platform/PlatformFactory.hpp"
#include "WindowsFilesystem.hpp"
#include "WindowsStartupIntegration.hpp"

namespace desktop {
std::unique_ptr<VirtualFilesystem> createVirtualFilesystem() {
    return std::make_unique<WindowsFilesystem>();
}
std::unique_ptr<StartupIntegration> createStartupIntegration() {
    return std::make_unique<WindowsStartupIntegration>();
}
}
