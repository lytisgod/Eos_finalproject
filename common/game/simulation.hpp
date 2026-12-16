#pragma once

#include "common/input/input_state.hpp"
#include "common/game/quiz.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace eos::game {

inline constexpr int arenaWidth = aimWidth;
inline constexpr int arenaHeight = aimHeight;
inline constexpr int maxHp = 9;
inline constexpr int ticksPerSecond = 60;
inline constexpr double playerRadius = 17;
inline constexpr double projectileRadius = 4;
inline constexpr double projectileHalfLength = 10;
inline constexpr int projectileDamage = 1;
inline constexpr int wrongAnswerDamage = 1;
inline constexpr double spawnY = arenaHeight / 2.0;
inline constexpr double leftSpawnX = 144;
inline constexpr double rightSpawnX = arenaWidth - leftSpawnX;

struct Vec2 {
    double x = 0;
    double y = 0;
};

struct Obstacle {
    int x;
    int y;
    int width;
    int height;
};

inline constexpr std::array<Obstacle, 6> obstacles{{
    {(arenaWidth - 54) / 2, 98, 54, 30},
    {266, 265, 44, 32},
    {arenaWidth - 266 - 44, 265, 44, 32},
    {216, 123, 36, 28},
    {arenaWidth - 216 - 36, 123, 36, 28},
    {(arenaWidth - 40) / 2, 329, 40, 28},
}};

struct Player {
    Vec2 position;
    Vec2 aim;
    Vec2 direction;
    int hp = maxHp;
    int cooldown = 0;
    bool attackBoost = false;
    bool shield = false;
};

struct Projectile {
    Vec2 position;
    Vec2 velocity;
    std::size_t owner;
    int ticksLeft;
    int damage = projectileDamage;

    Vec2 longitudinalOffset() const;
};

enum class RoundStatus { ready, playing, playerOneWon, playerTwoWon, draw };

struct GameState {
    std::array<Player, 2> players{};
    std::vector<Projectile> projectiles;
    RoundStatus status = RoundStatus::ready;
    std::uint64_t roundTick = 0;
};

InputState inputAt(Vec2 target, std::uint8_t buttons = 0);

class Simulation {
public:
    Simulation();
    void startRound();
    void step(const std::array<InputState, 2>& input);
    void finishByHp();
    void applyQuizAnswer(std::size_t player, QuizReward reward);
    const GameState& state() const { return state_; }

private:
    GameState state_;
};

}  // namespace eos::game
