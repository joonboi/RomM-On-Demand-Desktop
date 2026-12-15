#include "../../src/platform/PlatformFactory.hpp"
#include "../fuse/FuseFilesystem.hpp"
#include "LinuxStartupIntegration.hpp"

namespace desktop {

std::unique_ptr<VirtualFilesystem> createVirtualFilesystem()
{
    return std::make_unique<FuseFilesystem>();
}

std::unique_ptr<StartupIntegration> createStartupIntegration()
{
    return std::make_unique<LinuxStartupIntegration>();
}

}
