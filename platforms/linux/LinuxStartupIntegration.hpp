#pragma once

#include "../../src/platform/StartupIntegration.hpp"

namespace desktop {

class LinuxStartupIntegration final : public StartupIntegration {
public:
    bool isEnabled() const override;
    void setEnabled(bool enabled) override;
};

}
