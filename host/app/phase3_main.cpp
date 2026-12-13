#include "host/app/fixed_step.hpp"
#include "host/app/phase3_trace.hpp"
#include "host/rendering/arena_renderer.hpp"
#include "host/rendering/sdl_input.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>

namespace {

using namespace eos::host;
namespace game = eos::game;
using Clock = std::chrono::steady_clock;
constexpr std::int64_t nanosecondsPerSecond = 1'000'000'000;

struct Options {
    int fps = 60;
    bool demo = false;
    bool verify = false;
};

struct SdlLifetime {
    ~SdlLifetime() { SDL_Quit(); }
};

void usage(std::ostream& output)
{
    output << "Usage: phase3_game [--fps 30|60] [--demo | --verify]\n"
              "WASD moves P1. Mouse aims. Left click fires. Enter starts or restarts. Esc exits.\n"
              "Use --demo to watch the scripted match or --verify to check its replay at both frame rates.\n";
}

bool parse(int argc, char* argv[], Options& options)
{
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--demo") {
            options.demo = true;
        } else if (option == "--verify") {
            options.verify = true;
        } else if (option == "--fps" && i + 1 < argc) {
            const std::string_view value = argv[++i];
            if (value != "30" && value != "60") {
                return false;
            }
            options.fps = value == "30" ? 30 : 60;
        } else {
            return false;
        }
    }
    return !(options.demo && options.verify);
}

bool samePoint(game::Vec2 a, game::Vec2 b)
{
    return a.x == b.x && a.y == b.y;
}

bool sameState(const game::GameState& a, const game::GameState& b)
{
    if (a.status != b.status || a.roundTick != b.roundTick || a.projectiles.size() != b.projectiles.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.players.size(); ++i) {
        const auto& left = a.players[i];
        const auto& right = b.players[i];
        if (left.hp != right.hp || left.cooldown != right.cooldown ||
            !samePoint(left.position, right.position) || !samePoint(left.aim, right.aim) ||
            !samePoint(left.direction, right.direction)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.projectiles.size(); ++i) {
        const auto& left = a.projectiles[i];
        const auto& right = b.projectiles[i];
        if (left.owner != right.owner || left.ticksLeft != right.ticksLeft ||
            !samePoint(left.position, right.position) || !samePoint(left.velocity, right.velocity)) {
            return false;
        }
    }
    return true;
}

std::optional<game::GameState> replay(SDL_Renderer* renderer, int fps)
{
    constexpr int seconds = 4;
    game::Simulation simulation;
    simulation.startRound();
    FixedStep scheduler;
    std::chrono::nanoseconds previous{};
    unsigned steps = 0;
    for (int frame = 1; frame <= seconds * fps; ++frame) {
        const auto now = std::chrono::nanoseconds((frame * nanosecondsPerSecond + fps - 1) / fps);
        const auto batch = scheduler.advance(now - previous);
        previous = now;
        if (batch.dropped != 0) {
            return std::nullopt;
        }
        for (unsigned i = 0; i < batch.steps; ++i) {
            simulation.step({scriptedPlayerOne(steps), scriptedOpponent(steps)});
            ++steps;
        }
        if (!drawArena(renderer, simulation.state())) {
            std::cerr << "Replay rendering failed: " << SDL_GetError() << '\n';
            return std::nullopt;
        }
    }
    if (steps != seconds * game::ticksPerSecond) {
        return std::nullopt;
    }
    const auto& state = simulation.state();
    std::cout << "replay fps=" << fps << " frames=" << seconds * fps << " fixed_steps=" << steps
              << " round_end_tick=" << state.roundTick << " p1_hp=" << state.players[0].hp
              << " p2_hp=" << state.players[1].hp << " result=" << roundLabel(state.status) << '\n';
    return state;
}

int verifyReplay(SDL_Renderer* renderer)
{
    const auto slow = replay(renderer, 30);
    const auto fast = replay(renderer, 60);
    if (!slow || !fast || slow->status != game::RoundStatus::playerOneWon || !sameState(*slow, *fast)) {
        std::cerr << "replay_status=FAIL\n";
        return 1;
    }
    std::cout << "replay_status=PASS\n";
    return 0;
}

int play(SDL_Renderer* renderer, const Options& options)
{
    const bool relative = !options.demo && SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
    std::cout << "p1_input=" << (options.demo ? "scripted" : relative ? "relative_mouse" : "absolute_mouse")
              << " p2_input=scripted\n" << std::flush;
    SdlInput input(relative);
    game::Simulation simulation;
    if (options.demo) {
        simulation.startRound();
    }
    // Initialize the display resources before measuring elapsed gameplay time.
    if (!drawArena(renderer, simulation.state())) {
        std::cerr << "Arena rendering failed: " << SDL_GetError() << '\n';
        return 1;
    }
    FixedStep scheduler;
    const auto period = std::chrono::nanoseconds(nanosecondsPerSecond / options.fps);
    auto previous = Clock::now();
    auto nextFrame = previous + period;
    std::uint64_t dropped = 0;

    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            input.handle(event);
        }
        if (input.quitRequested()) {
            break;
        }
        const auto now = Clock::now();
        if (input.takeStartRequest() && simulation.state().status != game::RoundStatus::playing) {
            // Discard clicks queued before this round while preserving the current held keys and aim.
            input.takeSnapshot();
            simulation.startRound();
            scheduler = FixedStep{};
            previous = now;
        }
        const auto batch = scheduler.advance(std::chrono::duration_cast<std::chrono::nanoseconds>(now - previous));
        previous = now;
        if (simulation.state().status == game::RoundStatus::playing) {
            dropped += batch.dropped;
        }
        for (unsigned i = 0; i < batch.steps; ++i) {
            if (simulation.state().status != game::RoundStatus::playing) {
                break;
            }
            const auto tick = simulation.state().roundTick;
            const auto playerOne = options.demo ? scriptedPlayerOne(tick) : input.takeSnapshot();
            simulation.step({playerOne, scriptedOpponent(tick)});
            if (simulation.state().status != game::RoundStatus::playing) {
                const auto& state = simulation.state();
                std::cout << "round_result=" << roundLabel(state.status) << " ticks=" << state.roundTick
                          << " p1_hp=" << state.players[0].hp << " p2_hp=" << state.players[1].hp << '\n'
                          << std::flush;
            }
        }
        if (now >= nextFrame) {
            if (!drawArena(renderer, simulation.state())) {
                std::cerr << "Arena rendering failed: " << SDL_GetError() << '\n';
                return 1;
            }
            nextFrame += period * ((now - nextFrame) / period + 1);
        }
        std::this_thread::sleep_until(std::min(nextFrame, now + scheduler.untilNextTick()));
    }
    std::cout << "dropped_tick_slots=" << dropped << '\n';
    return 0;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        usage(std::cout);
        return 0;
    }
    Options options;
    if (!parse(argc, argv, options)) {
        usage(std::cerr);
        return 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << "SDL initialization failed: " << SDL_GetError() << '\n';
        return 1;
    }
    const SdlLifetime sdl;
    const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Phase 3 | Signal Arena", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         canvasWidth, canvasHeight, options.verify ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE),
        SDL_DestroyWindow);
    if (!window) {
        std::cerr << "SDL window creation failed: " << SDL_GetError() << '\n';
        return 1;
    }
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_ACCELERATED), SDL_DestroyRenderer);
    if (!renderer) {
        renderer.reset(SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_SOFTWARE));
    }
    if (!renderer || SDL_RenderSetLogicalSize(renderer.get(), canvasWidth, canvasHeight) != 0) {
        std::cerr << "SDL renderer setup failed: " << SDL_GetError() << '\n';
        return 1;
    }
    SDL_RendererInfo info{};
    if (SDL_GetRendererInfo(renderer.get(), &info) == 0 && info.name) {
        std::cout << "renderer=" << info.name << " video_driver=" << SDL_GetCurrentVideoDriver() << '\n';
    }
    return options.verify ? verifyReplay(renderer.get()) : play(renderer.get(), options);
}
