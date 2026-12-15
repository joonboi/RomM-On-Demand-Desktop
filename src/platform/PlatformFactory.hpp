#pragma once

#include "VirtualFilesystem.hpp"
#include "StartupIntegration.hpp"

#include <memory>

namespace desktop {

std::unique_ptr<VirtualFilesystem> createVirtualFilesystem();
std::unique_ptr<StartupIntegration> createStartupIntegration();

}
