#pragma once

#include "common/game/simulation.hpp"

#include <SDL.h>

namespace eos::host {

inline constexpr int canvasWidth = 960;
inline constexpr int canvasHeight = 560;
inline constexpr int arenaX = 48;
inline constexpr int arenaY = 76;

enum class Opponent { simulated, remoteWaiting, remoteStale, remoteActive };

bool drawArena(SDL_Renderer* renderer, const game::GameState& state,
               Opponent opponent = Opponent::simulated, bool present = true, bool quizPaused = false);
const char* roundLabel(game::RoundStatus status);

}  // namespace eos::host
