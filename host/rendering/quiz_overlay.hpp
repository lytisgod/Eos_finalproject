#pragma once

#include "common/game/simulation.hpp"

#include <SDL.h>
#include <memory>
#include <string_view>

namespace eos::host {

class QuizOverlay {
public:
    explicit QuizOverlay(SDL_Renderer* renderer);
    bool valid() const { return static_cast<bool>(font_); }
    bool draw(const game::QuizMatch& quiz, const game::GameState& state, InputState p1, InputState p2,
              game::QuizMatch::Clock::time_point now);

private:
    void text(std::u32string_view label, int x, int y, int width, SDL_Color color, int scale = 1);
    void fill(SDL_Rect rect, SDL_Color color);
    void outline(SDL_Rect rect, SDL_Color color);
    void cursor(InputState input, SDL_Color color, int radius);

    SDL_Renderer* renderer_;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> font_;
    bool ok_ = true;
};

}  // namespace eos::host
