#pragma once

#include "common/game/simulation.hpp"

namespace eos::host {

inline InputState scriptedOpponent(std::uint64_t tick)
{
    const auto step = tick % 240;
    std::uint8_t buttons = InputState::fire;
    if (step < 30) {
        buttons |= InputState::up;
    } else if (step < 60) {
        buttons |= InputState::down;
    }
    return game::inputAt({game::leftSpawnX, game::spawnY}, buttons);
}

inline InputState scriptedPlayerOne(std::uint64_t tick)
{
    std::uint8_t buttons = 0;
    if (tick < 30) {
        buttons = InputState::up;
    } else if (tick >= 60) {
        buttons = InputState::fire;
    }
    return game::inputAt({game::rightSpawnX, game::spawnY}, buttons);
}

}  // namespace eos::host
