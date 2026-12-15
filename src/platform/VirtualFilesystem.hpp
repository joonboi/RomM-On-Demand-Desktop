#pragma once

#include <romm/romm.h>
#include <string>

namespace desktop {

class VirtualFilesystem {
public:
    virtual ~VirtualFilesystem() = default;

    virtual void mount(
        romm_engine_t* engine,
        const std::string& location) = 0;

    virtual void unmount() = 0;

    virtual bool isMounted() const noexcept = 0;

    virtual bool hasOpenFiles() const noexcept = 0;

    virtual bool refreshCatalog(bool reuseStaged) = 0;
};

}
