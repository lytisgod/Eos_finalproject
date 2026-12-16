#include "host/app/fixed_step.hpp"
#include "host/app/phase3_trace.hpp"
#include "host/network/remote_input.hpp"
#include "host/rendering/arena_renderer.hpp"
#include "host/rendering/quiz_overlay.hpp"
#include "host/rendering/sdl_input.hpp"
#include "common/utility/udp_diagnostic.hpp"

#include <SDL_mixer.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>

#ifdef EOS_THREADED_SERVER
#include "host/app/display_mailbox.hpp"

#include <pthread.h>
#include <time.h>
#endif

namespace {

using namespace eos::host;
namespace game = eos::game;
using Clock = std::chrono::steady_clock;
constexpr std::int64_t nanosecondsPerSecond = 1'000'000'000;

struct NetworkOptions {
    sockaddr_in local{};
    sockaddr_in peer{};
};

#ifdef EOS_THREADED_SERVER
struct ThreadOptions {
    std::chrono::milliseconds work{0};
    std::optional<int> cpu;
};
#endif

struct Options {
    int fps = 60;
    bool demo = false;
    bool verify = false;
    bool autoStart = false;
    bool sevenseg = false;
    bool buzzer = false;
    std::chrono::seconds duration{0};
    std::optional<NetworkOptions> network;
#ifdef EOS_THREADED_SERVER
    ThreadOptions gameThread;
    ThreadOptions displayThread;
#endif
};

struct SdlLifetime {
    ~SdlLifetime() { SDL_Quit(); }
};

class MatchMusic {
public:
    explicit MatchMusic(const std::string& assetDirectory)
    {
        audioOpen_ = Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, MIX_DEFAULT_CHANNELS, 1024) == 0;
        if (!audioOpen_) {
            std::cerr << "Game audio unavailable: " << Mix_GetError() << '\n';
            return;
        }
        background_ = load(assetDirectory + "bgm.ogg");
        result_ = load(assetDirectory + "result_music.mp3");
    }

    ~MatchMusic()
    {
        if (audioOpen_) {
            Mix_HaltMusic();
            background_.reset();
            result_.reset();
            Mix_CloseAudio();
        }
        Mix_Quit();
    }

    void update(eos::protocol::Stage stage)
    {
        using eos::protocol::Stage;
        if (!audioOpen_ || stage == stage_) {
            return;
        }
        stage_ = stage;
        Mix_HaltMusic();
        const bool playing = stage == Stage::playing;
        const auto& track = playing ? background_ : result_;
        if (stage != Stage::lobby && track && Mix_PlayMusic(track.get(), playing ? -1 : 0) != 0) {
            std::cerr << "Music playback failed: " << Mix_GetError() << '\n';
        }
    }

private:
    using Music = std::unique_ptr<Mix_Music, decltype(&Mix_FreeMusic)>;

    static Music load(const std::string& path)
    {
        Music track(Mix_LoadMUS(path.c_str()), Mix_FreeMusic);
        if (!track) {
            std::cerr << path << ": " << Mix_GetError() << '\n';
        }
        return track;
    }

    Music background_{nullptr, Mix_FreeMusic};
    Music result_{nullptr, Mix_FreeMusic};
    bool audioOpen_ = false;
    eos::protocol::Stage stage_ = eos::protocol::Stage::lobby;
};

class SevenSegmentHp {
public:
    SevenSegmentHp()
    {
        for (std::size_t i = 0; i < paths_.size(); ++i) {
            fds_[i] = open(paths_[i], O_WRONLY | O_CLOEXEC);
            if (fds_[i] < 0) {
                std::cerr << paths_[i] << ": " << std::strerror(errno) << '\n';
            }
        }
    }

    SevenSegmentHp(const SevenSegmentHp&) = delete;
    SevenSegmentHp& operator=(const SevenSegmentHp&) = delete;

    ~SevenSegmentHp()
    {
        for (const int fd : fds_) {
            if (fd >= 0) {
                close(fd);
            }
        }
    }

    void update(const game::GameState& state)
    {
        for (std::size_t i = 0; i < paths_.size(); ++i) {
            const int hp = state.players[i].hp;
            if (fds_[i] < 0 || hp == lastHp_[i]) {
                continue;
            }
            const auto digit = static_cast<char>('0' + hp);
            ssize_t written;
            do {
                written = write(fds_[i], &digit, 1);
            } while (written < 0 && errno == EINTR);
            if (written == 1) {
                lastHp_[i] = hp;
            } else {
                const auto error = written < 0 ? errno : EIO;
                std::cerr << paths_[i] << ": " << std::strerror(error) << '\n';
                close(fds_[i]);
                fds_[i] = -1;
            }
        }
    }

private:
    static_assert(game::maxHp <= 9, "Each player has one display digit");
    static constexpr std::array paths_{"/dev/sevenseg", "/dev/sevenseg2"};
    std::array<int, paths_.size()> fds_{-1, -1};
    std::array<int, paths_.size()> lastHp_{-1, -1};
};

void usage(std::ostream& output)
{
#ifdef EOS_THREADED_SERVER
    const char* executable = "threaded_server";
#else
    const char* executable = "phase3_game";
#endif
    output << "Usage: " << executable << " [--fps 30|60] [--demo | --verify] [--sevenseg] [--buzzer]\n"
           << "       " << executable << " --listen HOST_IP PEER_IP PORT [--fps 30|60] [--auto-start] [--seconds N] [--sevenseg] [--buzzer]\n"
           << "WASD moves P1. Mouse aims. Left click fires. Enter starts or restarts. Esc exits.\n"
              "Use --sevenseg to show P1 and P2 HP on the Host GPIO displays.\n"
              "Use --buzzer to sound the answering player's buzzer after a correct answer.\n"
              "Use --demo to watch the scripted match or --verify to check its replay at both frame rates.\n";
#ifdef EOS_THREADED_SERVER
    output << "Use --seconds N to stop demo or network mode after N seconds.\n"
              "Set optional CPU affinity with --game-cpu N and --display-cpu N.\n"
              "Set optional CPU work per update or frame with --game-work-ms N and --display-work-ms N.\n";
#endif
}

bool parse(int argc, char* argv[], Options& options)
{
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--demo") {
            options.demo = true;
        } else if (option == "--verify") {
            options.verify = true;
        } else if (option == "--auto-start") {
            options.autoStart = true;
        } else if (option == "--sevenseg") {
            options.sevenseg = true;
        } else if (option == "--buzzer") {
            options.buzzer = true;
        } else if (option == "--listen" && i + 3 < argc && !options.network) {
            std::uint64_t port = 0;
            NetworkOptions addresses;
            if (!eos::diagnostic::parseUnsigned(argv[i + 3], port) || port > 65535 ||
                !eos::diagnostic::makeAddress(argv[i + 1], static_cast<std::uint16_t>(port), addresses.local) ||
                !eos::diagnostic::makeAddress(argv[i + 2], 0, addresses.peer)) {
                return false;
            }
            options.network = addresses;
            i += 3;
        } else if (option == "--seconds" && i + 1 < argc) {
            std::uint64_t seconds = 0;
            if (!eos::diagnostic::parseUnsigned(argv[++i], seconds) || seconds > 86400) {
                return false;
            }
            options.duration = std::chrono::seconds(seconds);
        } else if (option == "--fps" && i + 1 < argc) {
            const std::string_view value = argv[++i];
            if (value != "30" && value != "60") {
                return false;
            }
            options.fps = value == "30" ? 30 : 60;
#ifdef EOS_THREADED_SERVER
        } else if ((option == "--game-cpu" || option == "--display-cpu") && i + 1 < argc) {
            std::uint64_t cpu = 0;
            if (!eos::diagnostic::parseUnsigned(argv[++i], cpu) || cpu >= CPU_SETSIZE) {
                return false;
            }
            auto& thread = option == "--game-cpu" ? options.gameThread : options.displayThread;
            thread.cpu = static_cast<int>(cpu);
        } else if ((option == "--game-work-ms" || option == "--display-work-ms") && i + 1 < argc) {
            std::uint64_t work = 0;
            if (!eos::diagnostic::parseUnsigned(argv[++i], work) || work > 1000) {
                return false;
            }
            auto& thread = option == "--game-work-ms" ? options.gameThread : options.displayThread;
            thread.work = std::chrono::milliseconds(work);
#endif
        } else {
            return false;
        }
    }
    if (options.network) {
        return !options.demo && !options.verify;
    }
#ifdef EOS_THREADED_SERVER
    if (options.demo && !options.verify) {
        return !options.autoStart;
    }
#endif
    return !(options.demo && options.verify) && !options.autoStart && options.duration.count() == 0;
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

std::optional<game::GameState> replay(ArenaRenderer& arena, int fps)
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
        if (!arena.draw(simulation.state(), std::chrono::duration_cast<std::chrono::milliseconds>(now))) {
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

int verifyReplay(ArenaRenderer& arena)
{
    const auto slow = replay(arena, 30);
    const auto fast = replay(arena, 60);
    if (!slow || !fast || !sameState(*slow, *fast)) {
        std::cerr << "replay_status=FAIL\n";
        return 1;
    }
    std::cout << "replay_status=PASS\n";
    return 0;
}

eos::protocol::Stage stageFor(game::RoundStatus status)
{
    if (status == game::RoundStatus::ready) {
        return eos::protocol::Stage::lobby;
    }
    return status == game::RoundStatus::playing ? eos::protocol::Stage::playing : eos::protocol::Stage::roundOver;
}

void reportRound(const game::GameState& state)
{
    std::cout << "round_result=" << roundLabel(state.status) << " ticks=" << state.roundTick
              << " p1_hp=" << state.players[0].hp << " p2_hp=" << state.players[1].hp << std::endl;
}

void beepForPlayer(unsigned player)
{
    const std::array paths{"/dev/buzzer", "/dev/buzzer2"};
    const auto* path = paths[player];
    const int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        const auto error = errno;
        std::cerr << path << ": " << std::strerror(error) << '\n';
        return;
    }
    const char pulse = 'b';
    ssize_t written;
    do {
        written = write(fd, &pulse, 1);
    } while (written < 0 && errno == EINTR);
    const auto error = written < 0 ? errno : EIO;
    close(fd);
    if (written != 1) {
        std::cerr << path << ": " << std::strerror(error) << '\n';
    }
}

void acceptQuiz(game::QuizMatch& quiz, game::Simulation& simulation, unsigned player,
                unsigned choice, Clock::time_point now, bool buzzer)
{
    if (choice == 0 || !quiz.prompt()) {
        return;
    }
    const auto id = quiz.prompt()->id;
    if (const auto reward = quiz.answer(player, id, choice, now)) {
        simulation.applyQuizAnswer(player, *reward);
        if (buzzer && *reward != game::QuizReward::none) {
            beepForPlayer(player);
        }
        const auto& state = simulation.state();
        std::cout << "quiz_answer id=" << id << " player=" << player + 1 << " choice=" << choice
                  << " correct=" << quiz.result()->correct << " tick=" << state.roundTick
                  << " p1_hp=" << state.players[0].hp << " p2_hp=" << state.players[1].hp << std::endl;
        if (state.status != game::RoundStatus::playing) {
            quiz.finish();
            reportRound(state);
        }
    }
}

class Match {
public:
    explicit Match(const Options& options)
        : options_(options), autoStart_(options.autoStart)
    {
        if (options.network) {
            remote_.emplace(options.network->local, options.network->peer.sin_addr);
            opponent_ = Opponent::remoteWaiting;
        }
        if (options.demo) {
            simulation_.startRound();
        }
    }

    Clock::time_point begin()
    {
        if (remote_) {
            std::cout << "network_listening port=" << remote_->port() << std::endl;
        }
        previous_ = Clock::now();
        if (options_.demo) {
            quiz_.start(previous_);
        }
        return previous_;
    }

    template <typename Input>
    void advance(Input& input, Clock::time_point now)
    {
        opponent_ = Opponent::simulated;
        bool canStart = true;
        const auto localChoice = input.takeQuizChoice();
        const bool previousPrompt = static_cast<bool>(quiz_.prompt());
        if (quiz_.update(now)) {
            simulation_.finishByHp();
            reportRound(simulation_.state());
            std::cout << "match_time_limit=100" << std::endl;
        }
        const bool paused = previousPrompt || quiz_.prompt().has_value();
        if (quiz_.prompt() && !previousPrompt) {
            std::cout << "quiz_started id=" << quiz_.prompt()->id << " bank_index=" << quiz_.prompt()->index + 1
                      << " elapsed=" << 100 - quiz_.secondsLeft(now) << " tick=" << simulation_.state().roundTick
                      << std::endl;
        }
        if (previousPrompt) {
            acceptQuiz(quiz_, simulation_, 0, localChoice, now, options_.buzzer);
        }
        if (remote_) {
            const auto choice = remote_->service(now, roundId_, stageFor(simulation_.state().status),
                                                quiz_.prompt() ? quiz_.prompt()->id : 0,
                                                quiz_.acceptsAnswers(now));
            acceptQuiz(quiz_, simulation_, 1, choice, now, options_.buzzer);
            const auto status = remote_->status(now);
            canStart = status == RemoteStatus::active;
            opponent_ = canStart ? Opponent::remoteActive :
                       status == RemoteStatus::stale ? Opponent::remoteStale : Opponent::remoteWaiting;
        }
        const bool start = input.takeStartRequest() || autoStart_;
        if (start && canStart && simulation_.state().status != game::RoundStatus::playing) {
            // Discard clicks queued before this round while preserving the current held keys and aim.
            input.takeSnapshot();
            simulation_.startRound();
            quiz_.start(now);
            scheduler_ = FixedStep{};
            previous_ = now;
            ++roundId_;
            autoStart_ = false;
            waitForFireRelease_ = {};
        }
        if (paused) {
            input.takeSnapshot();
            if (previousPrompt && !quiz_.prompt()) {
                waitForFireRelease_[0] = (input.snapshot().buttons & eos::InputState::fire) != 0;
                waitForFireRelease_[1] = remote_ && (remote_->snapshot(now).buttons & eos::InputState::fire) != 0;
            }
            scheduler_ = FixedStep{};
            previous_ = now;
        }
        const auto batch = scheduler_.advance(std::chrono::duration_cast<std::chrono::nanoseconds>(now - previous_));
        previous_ = now;
        if (simulation_.state().status == game::RoundStatus::playing) {
            dropped_ += batch.dropped;
        }
        for (unsigned i = 0; i < batch.steps; ++i) {
            if (simulation_.state().status != game::RoundStatus::playing) {
                break;
            }
            const auto tick = simulation_.state().roundTick;
            std::array inputs{options_.demo ? scriptedPlayerOne(tick) : input.takeSnapshot(),
                              remote_ ? remote_->snapshot(Clock::now()) : scriptedOpponent(tick)};
            for (std::size_t player = 0; player < inputs.size(); ++player) {
                waitForFireRelease_[player] = waitForFireRelease_[player] &&
                                             (inputs[player].buttons & eos::InputState::fire) != 0;
                if (waitForFireRelease_[player]) {
                    inputs[player].buttons &= ~eos::InputState::fire;
                }
            }
            simulation_.step(inputs);
            if (simulation_.state().status != game::RoundStatus::playing) {
                quiz_.finish();
                reportRound(simulation_.state());
            }
        }
    }

    const game::GameState& state() const { return simulation_.state(); }
    const game::QuizMatch& quiz() const { return quiz_; }
    Opponent opponent() const { return opponent_; }
    eos::InputState remoteSnapshot(Clock::time_point now) const
    {
        return remote_ ? remote_->snapshot(now) : scriptedOpponent(state().roundTick);
    }

    Clock::time_point nextTick() const { return previous_ + scheduler_.untilNextTick(); }

    void printSummary() const
    {
        if (remote_) {
            const auto& players = simulation_.state().players;
            const auto& p2 = players[1];
            std::cout << "remote_player x=" << p2.position.x << " y=" << p2.position.y << " hp=" << p2.hp
                      << " p1_hp=" << players[0].hp << '\n';
            remote_->printSummary(std::cout);
        }
        std::cout << "dropped_tick_slots=" << dropped_ << '\n';
    }

private:
    const Options& options_;
    std::optional<RemoteInput> remote_;
    game::Simulation simulation_;
    game::QuizMatch quiz_;
    FixedStep scheduler_;
    Clock::time_point previous_{};
    Opponent opponent_ = Opponent::simulated;
    std::uint64_t dropped_ = 0;
    std::uint64_t roundId_ = 0;
    std::array<bool, 2> waitForFireRelease_{};
    bool autoStart_;
};

bool drawFrame(SDL_Renderer* renderer, ArenaRenderer& arena, QuizOverlay& overlay,
               const game::GameState& state, const game::QuizMatch& quiz,
               eos::InputState p1, eos::InputState p2, Opponent opponent,
               Clock::time_point startedAt, Clock::time_point now)
{
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - startedAt);
    if (!arena.draw(state, elapsed, opponent, false, quiz.prompt().has_value()) ||
        !overlay.draw(quiz, state, p1, p2, now)) {
        std::cerr << "Arena rendering failed: " << SDL_GetError() << '\n';
        return false;
    }
    SDL_RenderPresent(renderer);
    return true;
}

#ifndef EOS_THREADED_SERVER
int play(SDL_Renderer* renderer, ArenaRenderer& arena, const std::string& assetDirectory, const Options& options)
{
    const bool relative = !options.demo && !options.autoStart && SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
    Match match(options);
    std::cout << "p1_input=" << (options.demo ? "scripted" : relative ? "relative_mouse" : "absolute_mouse")
              << " p2_input=" << (options.network ? "udp" : "scripted") << '\n' << std::flush;
    SdlInput input(relative);
    QuizOverlay overlay(renderer);
    MatchMusic music(assetDirectory);
    if (!overlay.valid()) {
        std::cerr << "Quiz font initialization failed: " << SDL_GetError() << '\n';
        return 1;
    }
    std::optional<SevenSegmentHp> hpDisplays;
    if (options.sevenseg) {
        hpDisplays.emplace();
        hpDisplays->update(match.state());
    }
    // Initialize the display resources before measuring elapsed gameplay time.
    if (!arena.draw(match.state(), {}, match.opponent())) {
        std::cerr << "Arena rendering failed: " << SDL_GetError() << '\n';
        return 1;
    }

    const auto period = std::chrono::nanoseconds(nanosecondsPerSecond / options.fps);
    const auto startedAt = match.begin();
    auto nextFrame = startedAt + period;
    const auto stopAt = options.duration.count() > 0 ? startedAt + options.duration : Clock::time_point::max();

    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            input.handle(event);
        }
        const auto now = Clock::now();
        if (input.quitRequested() || now >= stopAt) {
            break;
        }
        match.advance(input, now);
        music.update(stageFor(match.state().status));
        if (hpDisplays) {
            hpDisplays->update(match.state());
        }
        if (now >= nextFrame) {
            if (!drawFrame(renderer, arena, overlay, match.state(), match.quiz(), input.snapshot(),
                           match.remoteSnapshot(now), match.opponent(), startedAt, now)) {
                return 1;
            }
            nextFrame += period * ((now - nextFrame) / period + 1);
        }
        std::this_thread::sleep_until(std::min(nextFrame, match.nextTick()));
    }
    match.printSummary();
    return 0;
}
#else
void setAffinity(const char* name, const ThreadOptions& options)
{
    if (!options.cpu) {
        return;
    }
    cpu_set_t cpus;
    CPU_ZERO(&cpus);
    CPU_SET(*options.cpu, &cpus);
    const auto error = pthread_setaffinity_np(pthread_self(), sizeof(cpus), &cpus);
    if (error != 0) {
        throw std::runtime_error(std::string(name) + " CPU affinity: " + std::strerror(error));
    }
}

std::chrono::nanoseconds threadCpuTime()
{
    timespec time{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time) != 0) {
        throw std::runtime_error(std::string("Thread CPU clock: ") + std::strerror(errno));
    }
    return std::chrono::seconds(time.tv_sec) + std::chrono::nanoseconds(time.tv_nsec);
}

void simulateWork(std::chrono::milliseconds work)
{
    if (work > std::chrono::milliseconds::zero()) {
        const auto end = threadCpuTime() + work;
        while (threadCpuTime() < end) {
            // Intentionally consume thread CPU time for the scheduling experiment.
        }
    }
}

void runGame(DisplayMailbox& mailbox, const Options& options)
{
    setAffinity("Game thread", options.gameThread);
    Match match(options);
    LocalControls input;
    const auto startedAt = match.begin();
    const auto stopAt = options.duration.count() > 0 ? startedAt + options.duration : Clock::time_point::max();
    std::uint64_t tickId = 0;
    std::uint64_t overwritten = 0;
    while (mailbox.receiveInput(input)) {
        const auto now = Clock::now();
        if (now >= stopAt) {
            break;
        }
        match.advance(input, now);
        simulateWork(options.gameThread.work);
        overwritten += mailbox.publish({++tickId, match.state(), match.quiz(), input.snapshot(),
                                        match.remoteSnapshot(now), match.opponent()});
        if (mailbox.waitUntilClosed(std::min(match.nextTick(), stopAt))) {
            break;
        }
    }
    match.printSummary();
    std::cout << "game_updates=" << tickId << " game_ticks=" << match.state().roundTick
              << " overwritten_packets=" << overwritten << '\n';
}

class GameThread {
public:
    GameThread(DisplayMailbox& mailbox, const Options& options)
        : mailbox_(mailbox), worker_([&mailbox, &options] {
            try {
                runGame(mailbox, options);
                mailbox.close();
            } catch (const std::exception& error) {
                std::cerr << "Game thread: " << error.what() << '\n';
                mailbox.close(true);
            }
        })
    {}

    ~GameThread()
    {
        mailbox_.close();
        worker_.join();
    }

private:
    DisplayMailbox& mailbox_;
    std::thread worker_;
};

std::optional<LocalControls> pollLocalInput(SdlInput& input)
{
    bool focusLost = false;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        focusLost |= event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST;
        input.handle(event);
    }
    if (input.quitRequested()) {
        return std::nullopt;
    }
    return LocalControls{input.snapshot(), input.takeFirePress(), input.takeStartRequest(), input.takeQuizChoice(),
                         focusLost};
}

int play(SDL_Renderer* renderer, ArenaRenderer& arena, const std::string& assetDirectory, const Options& options)
{
    const bool relative = !options.demo && !options.autoStart && SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
    SdlInput input(relative);
    QuizOverlay overlay(renderer);
    MatchMusic music(assetDirectory);
    if (!overlay.valid()) {
        std::cerr << "Quiz font initialization failed: " << SDL_GetError() << '\n';
        return 1;
    }
    std::optional<SevenSegmentHp> hpDisplays;
    if (options.sevenseg) {
        hpDisplays.emplace();
    }
    std::cout << "p1_input=" << (options.demo ? "scripted" : relative ? "relative_mouse" : "absolute_mouse")
              << " p2_input=" << (options.network ? "udp" : "scripted") << '\n' << std::flush;

    const auto period = std::chrono::nanoseconds(nanosecondsPerSecond / options.fps);
    constexpr auto inputPollPeriod = std::chrono::milliseconds(8);
    const auto startedAt = Clock::now();
    auto nextFrame = startedAt;
    std::uint64_t frames = 0;
    std::uint64_t lastTickId = 0;
    DisplayMailbox mailbox;
    {
        const GameThread gameThread(mailbox, options);
        setAffinity("Display thread", options.displayThread);
        while (const auto local = pollLocalInput(input)) {
            mailbox.submitInput(*local);
            const auto now = Clock::now();
            if (now < nextFrame && !mailbox.waitUntilClosed(std::min(nextFrame, now + inputPollPeriod))) {
                continue;
            }
            const auto delivery = mailbox.takeUntil(Clock::now() + inputPollPeriod);
            if (delivery.packet) {
                const auto& packet = *delivery.packet;
                simulateWork(options.displayThread.work);
                music.update(stageFor(packet.state.status));
                if (hpDisplays) {
                    hpDisplays->update(packet.state);
                }
                const auto drawTime = Clock::now();
                if (!drawFrame(renderer, arena, overlay, packet.state, packet.quiz, packet.p1, packet.p2,
                               packet.opponent, startedAt, drawTime)) {
                    return 1;
                }
                ++frames;
                lastTickId = packet.tickId;
                nextFrame = std::max(nextFrame + period, drawTime);
            }
            if (delivery.closed) {
                break;
            }
        }
    }
    std::cout << "display_frames=" << frames << " last_tick_id=" << lastTickId << '\n';
    return mailbox.failed() ? 1 : 0;
}
#endif

}  // namespace

#ifdef EOS_THREADED_SERVER
int runThreadedServer(int argc, char* argv[])
#else
int main(int argc, char* argv[])
#endif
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
        SDL_CreateWindow("Signal Arena", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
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
    try {
        const std::unique_ptr<char, decltype(&SDL_free)> basePath(SDL_GetBasePath(), SDL_free);
        if (!basePath) {
            throw std::runtime_error(std::string("Cannot find game assets: ") + SDL_GetError());
        }
        const auto assetDirectory = std::string(basePath.get()) + "assets/";
        ArenaRenderer arena(renderer.get(), assetDirectory);
        return options.verify ? verifyReplay(arena) : play(renderer.get(), arena, assetDirectory, options);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
