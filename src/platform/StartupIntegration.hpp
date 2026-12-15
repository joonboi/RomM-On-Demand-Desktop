#pragma once

namespace desktop {

class StartupIntegration {
public:
    virtual ~StartupIntegration() = default;

    virtual bool isEnabled() const = 0;

    virtual void setEnabled(bool enabled) = 0;
};

}
