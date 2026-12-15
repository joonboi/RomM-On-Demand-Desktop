#pragma once

#include "../../src/platform/StartupIntegration.hpp"

namespace desktop {

class MacOSStartupIntegration final : public StartupIntegration {
public:
    bool isEnabled() const override;
    void setEnabled(bool enabled) override;
};

}
