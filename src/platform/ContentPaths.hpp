#pragma once

#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

namespace desktop {

inline std::string mountedContentPath(const nlohmann::json& entry) {
    const auto path = entry.at("virtual_path").get<std::string>();

    if (path.empty() || path.front() != '/' || path == "/")
        throw std::runtime_error("Invalid engine content path");

    const auto category = entry.find("category");
    const bool firmware = category != entry.end() &&
                          *category == "firmware";

    if (firmware) {
        const std::string prefix = "/.firmware/";

        if (path.rfind(prefix, 0) != 0 ||
            path.size() <= prefix.size())
            throw std::runtime_error("Invalid firmware content path");

        return "/Firmware/" + path.substr(prefix.size());
    }

    return "/ROMs" + path;
}

} // namespace desktop
