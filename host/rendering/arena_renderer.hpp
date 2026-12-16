#pragma once

#include "common/game/simulation.hpp"
#include "host/rendering/gif_animation.hpp"

#include <SDL.h>

#include <array>
#include <chrono>
#include <memory>
#include <string>

namespace eos::host {

inline constexpr int canvasWidth = 960;
inline constexpr int canvasHeight = 560;
inline constexpr int arenaX = 48;
inline constexpr int arenaY = 76;

enum class Opponent { simulated, remoteWaiting, remoteStale, remoteActive };

class ArenaRenderer {
public:
    ArenaRenderer(SDL_Renderer* renderer, const std::string& assetDirectory);

    bool draw(const game::GameState& state, std::chrono::milliseconds time,
              Opponent opponent = Opponent::simulated, bool present = true, bool quizPaused = false);

private:
    SDL_Renderer* renderer_;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> background_;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> gun_;
    std::array<GifAnimation, 2> players_;
    GifAnimation winner_;
    GifAnimation loser_;
    game::RoundStatus shownStatus_ = game::RoundStatus::ready;
    std::chrono::milliseconds animationStart_{};
};

const char* roundLabel(game::RoundStatus status);

}  // namespace eos::host
