#pragma once

#include "../../src/platform/VirtualFilesystem.hpp"

#include <memory>

namespace desktop {

class FuseFilesystem final : public VirtualFilesystem {
public:
    FuseFilesystem();
    ~FuseFilesystem() override;

    FuseFilesystem(const FuseFilesystem&) = delete;
    FuseFilesystem& operator=(const FuseFilesystem&) = delete;

    void mount(
        romm_engine_t* engine,
        const std::string& location) override;

    void unmount() override;

    bool isMounted() const noexcept override;
    bool hasOpenFiles() const noexcept override;

    bool refreshCatalog(bool reuseStaged) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
