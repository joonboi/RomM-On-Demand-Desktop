#pragma once
#include "../../src/platform/VirtualFilesystem.hpp"
#include <memory>

namespace desktop {
class WindowsFilesystem final : public VirtualFilesystem {
public:
    WindowsFilesystem();
    ~WindowsFilesystem() override;
    WindowsFilesystem(const WindowsFilesystem&) = delete;
    WindowsFilesystem& operator=(const WindowsFilesystem&) = delete;
    void mount(romm_engine_t* engine, const std::string& location) override;
    void unmount() override;
    bool isMounted() const noexcept override;
    bool hasOpenFiles() const noexcept override;
    bool refreshCatalog(bool reuseStaged) override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
