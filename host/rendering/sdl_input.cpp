#include "host/rendering/sdl_input.hpp"
#include "host/rendering/arena_renderer.hpp"
#include "common/input/quiz_layout.hpp"

#include <algorithm>
#include <utility>

namespace eos::host {
namespace {

std::uint8_t movementButton(SDL_Scancode key)
{
    switch (key) {
    case SDL_SCANCODE_W: return InputState::up;
    case SDL_SCANCODE_A: return InputState::left;
    case SDL_SCANCODE_S: return InputState::down;
    case SDL_SCANCODE_D: return InputState::right;
    default: return 0;
    }
}

unsigned numberChoice(SDL_Scancode key)
{
    switch (key) {
    case SDL_SCANCODE_1:
    case SDL_SCANCODE_KP_1: return 1;
    case SDL_SCANCODE_2:
    case SDL_SCANCODE_KP_2: return 2;
    case SDL_SCANCODE_3:
    case SDL_SCANCODE_KP_3: return 3;
    default: return 0;
    }
}

}  // namespace

void SdlInput::handle(const SDL_Event& event)
{
    switch (event.type) {
    case SDL_QUIT:
        quit_ = true;
        break;
    case SDL_WINDOWEVENT:
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            held_ = 0;
            firePressed_ = false;
            start_ = false;
            quizChoice_ = 0;
        }
        break;
    case SDL_KEYDOWN:
        held_ |= movementButton(event.key.keysym.scancode);
        if (event.key.repeat == 0 && event.key.keysym.scancode == SDL_SCANCODE_RETURN) {
            start_ = true;
        }
        if (event.key.repeat == 0 && quizChoice_ == 0) {
            quizChoice_ = numberChoice(event.key.keysym.scancode);
        }
        if (event.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
            quit_ = true;
        }
        break;
    case SDL_KEYUP:
        held_ &= ~movementButton(event.key.keysym.scancode);
        break;
    case SDL_MOUSEMOTION:
        if (relativeMouse_) {
            aim_.x += event.motion.xrel;
            aim_.y += event.motion.yrel;
        } else {
            aim_ = {static_cast<double>(event.motion.x - arenaX),
                    static_cast<double>(event.motion.y - arenaY)};
        }
        aim_.x = std::clamp(aim_.x, 0.0, static_cast<double>(game::arenaWidth - 1));
        aim_.y = std::clamp(aim_.y, 0.0, static_cast<double>(game::arenaHeight - 1));
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (event.button.button == SDL_BUTTON_LEFT) {
            held_ |= InputState::fire;
            firePressed_ = true;
            if (!relativeMouse_) {
                aim_ = {static_cast<double>(event.button.x - arenaX),
                        static_cast<double>(event.button.y - arenaY)};
            }
            if (quizChoice_ == 0) {
                quizChoice_ = quizOptionAt(game::inputAt(aim_));
            }
        }
        break;
    case SDL_MOUSEBUTTONUP:
        if (event.button.button == SDL_BUTTON_LEFT) {
            held_ &= ~InputState::fire;
        }
        break;
    }
}

unsigned SdlInput::takeQuizChoice()
{
    const auto choice = quizChoice_;
    quizChoice_ = 0;
    return choice;
}

InputState SdlInput::snapshot() const
{
    return game::inputAt(aim_, held_);
}

InputState SdlInput::takeSnapshot()
{
    auto buttons = held_;
    if (takeFirePress()) {
        // Preserve a click whose press and release arrived between simulation ticks.
        buttons |= InputState::fire;
    }
    return game::inputAt(aim_, buttons);
}

bool SdlInput::takeFirePress()
{
    return std::exchange(firePressed_, false);
}

bool SdlInput::takeStartRequest()
{
    const bool requested = start_;
    start_ = false;
    return requested;
}

}  // namespace eos::host
