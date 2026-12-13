#pragma once

#include <cstdint>

namespace eos {

inline constexpr int aimWidth = 864;
inline constexpr int aimHeight = 416;

struct InputState {
    static constexpr std::uint8_t up = 1u << 0;
    static constexpr std::uint8_t left = 1u << 1;
    static constexpr std::uint8_t down = 1u << 2;
    static constexpr std::uint8_t right = 1u << 3;
    static constexpr std::uint8_t fire = 1u << 4;
    static constexpr std::uint8_t allowedButtons = up | left | down | right | fire;

    std::uint8_t buttons = 0;
    std::uint16_t aimX = 0;
    std::uint16_t aimY = 0;
};

}  // namespace eos
