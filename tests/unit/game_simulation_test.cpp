#include "common/game/simulation.hpp"
#include "host/app/fixed_step.hpp"

#include <cmath>
#include <iostream>

namespace {

using eos::InputState;
using namespace eos::game;

const auto aimRight = inputAt({rightSpawnX, spawnY});
const auto aimLeft = inputAt({leftSpawnX, spawnY});

bool check(bool passed, const char* message)
{
    if (!passed) {
        std::cerr << message << '\n';
    }
    return passed;
}

bool movement()
{
    Simulation straight;
    Simulation diagonal;
    straight.startRound();
    diagonal.startRound();
    straight.step({inputAt({rightSpawnX, spawnY}, InputState::right), aimLeft});
    diagonal.step({inputAt({rightSpawnX, spawnY}, InputState::right | InputState::up), aimLeft});
    const auto a = straight.state().players[0].position;
    const auto b = diagonal.state().players[0].position;
    if (!check(a.x > leftSpawnX && a.y == spawnY && b.x > leftSpawnX && b.y < spawnY,
               "movement follows the input axes") ||
        !check(std::abs((a.x - leftSpawnX) - std::hypot(b.x - leftSpawnX, b.y - spawnY)) < 1e-9,
               "diagonal movement travels the same distance")) {
        return false;
    }
    const auto towardWall = inputAt({0, 0}, InputState::up | InputState::left);
    for (int tick = 0; tick < 180; ++tick) {
        diagonal.step({towardWall, aimLeft});
    }
    const auto corner = diagonal.state().players[0].position;
    return check(corner.x == playerRadius && corner.y == playerRadius,
                 "player position is clamped inside the arena");
}

bool obstacleMovement()
{
    Simulation simulation;
    simulation.startRound();
    const auto move = [&](std::uint8_t p1, std::uint8_t p2, int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            simulation.step({inputAt({rightSpawnX, spawnY}, p1), inputAt({leftSpawnX, spawnY}, p2)});
        }
    };
    const auto& players = simulation.state().players;

    move(InputState::down, InputState::down, 20);
    move(InputState::right, InputState::left, 70);
    const auto& left = obstacles[1];
    const auto& right = obstacles[2];
    const double leftContact = left.x - playerRadius;
    const double rightContact = right.x + right.width + playerRadius;
    if (!check(players[0].position.x == leftContact && players[1].position.x == rightContact,
               "obstacles stop both players at their outer edges")) {
        return false;
    }

    const double beforeSlide = players[0].position.y;
    move(InputState::right | InputState::down, InputState::left | InputState::down, 4);
    if (!check(players[0].position.x == leftContact && players[1].position.x == rightContact &&
               players[0].position.y > beforeSlide && players[1].position.y > beforeSlide,
               "players can slide along an obstacle with diagonal input")) {
        return false;
    }
    move(InputState::down, InputState::down, 20);
    move(InputState::right, InputState::left, 40);
    if (!check(players[0].position.x > left.x + left.width && players[1].position.x < right.x,
               "players can move around obstacles after clearing their edges")) {
        return false;
    }

    simulation.startRound();
    move(InputState::right, 0, 76);
    move(InputState::up, 0, 60);
    const auto& upper = obstacles[0];
    return check(players[0].position.y == upper.y + upper.height + playerRadius,
                 "the upper obstacle blocks vertical movement");
}

bool obstacleProjectiles()
{
    Simulation simulation;
    const auto& state = simulation.state();
    const auto shootAcross = [&](int downTicks) {
        simulation.startRound();
        for (int tick = 0; tick < downTicks; ++tick) {
            simulation.step({inputAt({rightSpawnX, spawnY}, InputState::down),
                             inputAt({leftSpawnX, spawnY}, InputState::down)});
        }
        const auto y = state.players[0].position.y;
        simulation.step({inputAt({rightSpawnX, y}, InputState::fire), inputAt({leftSpawnX, y}, InputState::fire)});
        return std::array{inputAt({rightSpawnX, y}), inputAt({leftSpawnX, y})};
    };

    // Both center lines graze the outside of the side obstacles, within the projectile radius.
    const auto grazing = shootAcross(15);
    for (int tick = 1; tick < 7; ++tick) {
        simulation.step(grazing);
    }
    if (!check(state.projectiles.size() == 2, "shots remain active until they reach the obstacle")) {
        return false;
    }
    simulation.step(grazing);
    if (!check(state.projectiles.empty() && state.players[0].hp == maxHp && state.players[1].hp == maxHp,
               "both shots stop on their leading edge before reaching a player behind cover")) {
        return false;
    }

    const auto clear = shootAcross(14);
    for (int tick = 0; tick < 45; ++tick) {
        simulation.step(clear);
    }
    if (!check(state.players[0].hp == maxHp - projectileDamage && state.players[1].hp == maxHp - projectileDamage,
               "a shot outside the obstacle by more than its radius still hits the target")) {
        return false;
    }

    simulation.startRound();
    for (int tick = 0; tick < 78; ++tick) {
        simulation.step({inputAt({rightSpawnX, spawnY}, InputState::right), aimLeft});
    }
    const auto x = state.players[0].position.x;
    simulation.step({inputAt({x, 0}, InputState::fire), aimLeft});
    for (int tick = 1; tick < 4; ++tick) {
        simulation.step({inputAt({x, 0}), aimLeft});
    }
    if (!check(state.projectiles.size() == 1, "the vertical shot remains active before touching the obstacle")) {
        return false;
    }
    simulation.step({inputAt({x, 0}), aimLeft});
    return check(state.projectiles.empty(), "the upper obstacle blocks vertical shots");
}

bool combat()
{
    Simulation simulation;
    const auto fireRight = inputAt({rightSpawnX, spawnY}, InputState::fire);
    const auto fireLeft = inputAt({leftSpawnX, spawnY}, InputState::fire);
    simulation.step({fireRight, aimLeft});
    if (!check(simulation.state().projectiles.empty(), "the lobby ignores fire input")) {
        return false;
    }
    simulation.startRound();
    simulation.step({fireRight, aimLeft});
    if (!check(simulation.state().projectiles.size() == 1, "the first shot spawns immediately")) {
        return false;
    }
    for (int tick = 1; tick < 38; ++tick) {
        simulation.step({aimRight, aimLeft});
    }
    const auto& state = simulation.state();
    if (!check(state.players[1].hp == maxHp && state.projectiles.size() == 1,
               "a shot should stay active until its leading edge reaches the opponent")) {
        return false;
    }
    simulation.step({aimRight, aimLeft});
    if (!check(state.players[0].hp == 9 && state.players[1].hp == 8 &&
               state.projectiles.empty(), "the leading edge deals 1 HP to the opponent")) {
        return false;
    }

    simulation.startRound();
    constexpr int shotTicks = 3 * ticksPerSecond / 2;
    for (int tick = 0; tick < shotTicks; ++tick) {
        simulation.step({fireRight, fireLeft});
    }
    if (!check(state.projectiles.empty() && state.players[0].hp == 8 && state.players[1].hp == 8,
               "held fire cannot shoot again before 1.5 seconds")) {
        return false;
    }
    simulation.step({fireRight, fireLeft});
    if (!check(state.projectiles.size() == 2, "both players fire again exactly 1.5 seconds later")) {
        return false;
    }
    for (int tick = 0; tick < 8 * shotTicks; ++tick) {
        simulation.step({fireRight, fireLeft});
    }
    if (!check(state.players[0].hp == 0 && state.players[1].hp == 0 &&
               state.status == RoundStatus::draw, "same-tick knockouts produce a draw")) {
        return false;
    }
    const auto finishedTick = state.roundTick;
    simulation.step({fireRight, fireLeft});
    if (!check(state.roundTick == finishedTick, "the finished round stays frozen")) {
        return false;
    }
    simulation.startRound();
    return check(state.status == RoundStatus::playing && state.roundTick == 0 &&
                 state.players[0].hp == maxHp && state.players[1].hp == maxHp &&
                 state.players[0].cooldown == 0 && state.players[1].cooldown == 0 &&
                 state.projectiles.empty(), "restart restores players, cooldown and projectiles");
}

bool timing()
{
    eos::host::FixedStep clock;
    const auto overloaded = clock.advance(std::chrono::milliseconds(175));
    const auto recovered = clock.advance(clock.untilNextTick());
    return check(overloaded.steps == 4 && overloaded.dropped == 6,
                 "overrun is limited to four steps and counts the dropped slots") &&
           check(recovered.steps == 1 && recovered.dropped == 0,
                 "the fractional tick survives a dropped backlog");
}

}  // namespace

int main()
{
    return movement() && obstacleMovement() && obstacleProjectiles() && combat() && timing() ? 0 : 1;
}
