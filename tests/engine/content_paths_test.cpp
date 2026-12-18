#include "../../src/platform/ContentPaths.hpp"

#include <iostream>

int main() {
    using Json = nlohmann::json;
    using desktop::mountedContentPath;

    const auto check = [](const Json& file, const std::string& expected) {
        const auto actual = mountedContentPath(file);

        if (actual != expected) {
            std::cerr << "Expected " << expected
                      << ", got " << actual << '\n';
            return false;
        }

        return true;
    };

    if (!check({
        {"virtual_path", "/saturn/game.chd"},
        {"category", "game"}
    }, "/ROMs/saturn/game.chd"))
        return 1;

    if (!check({
        {"virtual_path", "/segacd/game.chd"},
        {"category", nullptr}
    }, "/ROMs/segacd/game.chd"))
        return 2;

    if (!check({
        {"virtual_path", "/switch/update.nsp"},
        {"category", "update"}
    }, "/ROMs/switch/update.nsp"))
        return 3;

    if (!check({
        {"virtual_path", "/switch/dlc.nsp"},
        {"category", "dlc"}
    }, "/ROMs/switch/dlc.nsp"))
        return 4;

    if (!check({
        {"virtual_path", "/.firmware/saturn/mpr-17933.bin"},
        {"category", "firmware"}
    }, "/Firmware/saturn/mpr-17933.bin"))
        return 5;

    if (!check({
        {"virtual_path", "/.firmware/segacd/bios_CD_E.bin"},
        {"category", "firmware"}
    }, "/Firmware/segacd/bios_CD_E.bin"))
        return 6;

    if (!check({
        {"virtual_path", "/nes/old-game.nes"}
    }, "/ROMs/nes/old-game.nes"))
        return 7;

    std::cout << "PASS: Unified Desktop mount layout\n";
    return 0;
}
