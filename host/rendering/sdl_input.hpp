#pragma once

#include "common/game/simulation.hpp"

#include <SDL.h>

namespace eos::host {

class SdlInput {
public:
    explicit SdlInput(bool relativeMouse) : relativeMouse_(relativeMouse) {}

    void handle(const SDL_Event& event);
    InputState snapshot() const;
    InputState takeSnapshot();
    bool takeFirePress();
    unsigned takeQuizChoice();
    bool takeStartRequest();
    bool quitRequested() const { return quit_; }

private:
    bool relativeMouse_;
    game::Vec2 aim_{game::rightSpawnX, game::spawnY};
    std::uint8_t held_ = 0;
    bool firePressed_ = false;
    bool start_ = false;
    bool quit_ = false;
    unsigned quizChoice_ = 0;
};

}  // namespace eos::host
