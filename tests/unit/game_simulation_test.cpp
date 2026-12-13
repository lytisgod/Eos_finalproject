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
    for (int tick = 0; tick < 60; ++tick) {
        simulation.step({aimRight, aimLeft});
    }
    const auto& state = simulation.state();
    if (!check(state.players[0].hp == maxHp && state.players[1].hp == 75 &&
               state.projectiles.empty(), "the bullet damages only its opponent and is consumed")) {
        return false;
    }

    simulation.startRound();
    for (int tick = 0; tick < 12; ++tick) {
        simulation.step({fireRight, fireLeft});
    }
    if (!check(state.projectiles.size() == 2, "held fire respects the cooldown")) {
        return false;
    }
    simulation.step({fireRight, fireLeft});
    if (!check(state.projectiles.size() == 4, "held fire resumes after the cooldown")) {
        return false;
    }
    for (int tick = 0; tick < 120; ++tick) {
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
    return movement() && combat() && timing() ? 0 : 1;
}
