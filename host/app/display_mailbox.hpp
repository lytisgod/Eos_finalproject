#pragma once

#include "host/rendering/arena_renderer.hpp"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <utility>

namespace eos::host {

struct LocalControls {
    InputState held = game::inputAt({game::rightSpawnX, game::spawnY});
    bool firePressed = false;
    bool startRequested = false;
    unsigned quizChoice = 0;
    bool focusLost = false;

    void merge(const LocalControls& update)
    {
        if (update.focusLost) {
            clearEdges();
            focusLost = true;
        }
        held = update.held;
        firePressed |= update.firePressed;
        startRequested |= update.startRequested;
        if (quizChoice == 0) {
            quizChoice = update.quizChoice;
        }
    }

    void clearEdges()
    {
        firePressed = false;
        startRequested = false;
        quizChoice = 0;
        focusLost = false;
    }

    InputState snapshot() const { return held; }
    InputState takeSnapshot()
    {
        auto result = held;
        if (std::exchange(firePressed, false)) {
            result.buttons |= InputState::fire;
        }
        return result;
    }
    bool takeStartRequest() { return std::exchange(startRequested, false); }
    unsigned takeQuizChoice() { return std::exchange(quizChoice, 0); }
};

struct DisplayPacket {
    std::uint64_t tickId;
    game::GameState state;
    game::QuizMatch quiz;
    InputState p1;
    InputState p2;
    Opponent opponent;
};

class DisplayMailbox {
public:
    using Clock = std::chrono::steady_clock;

    struct Delivery {
        std::optional<DisplayPacket> packet;
        bool closed;
    };

    void submitInput(const LocalControls& input)
    {
        std::lock_guard lock(mutex_);
        input_.merge(input);
    }

    bool receiveInput(LocalControls& controls)
    {
        std::lock_guard lock(mutex_);
        controls.merge(input_);
        input_.clearEdges();
        return !closed_;
    }

    bool publish(DisplayPacket packet)
    {
        std::optional<DisplayPacket> replacement(std::move(packet));
        {
            std::lock_guard lock(mutex_);
            if (closed_) {
                return false;
            }
            packet_.swap(replacement);
        }
        changed_.notify_all();
        return replacement.has_value();
    }

    Delivery takeUntil(Clock::time_point deadline)
    {
        std::unique_lock lock(mutex_);
        while (!packet_ && !closed_) {
            if (changed_.wait_until(lock, deadline) == std::cv_status::timeout) {
                break;
            }
        }
        return {std::exchange(packet_, std::nullopt), closed_};
    }

    bool waitUntilClosed(Clock::time_point deadline)
    {
        std::unique_lock lock(mutex_);
        return changed_.wait_until(lock, deadline, [this] { return closed_; });
    }

    void close(bool failed = false)
    {
        {
            std::lock_guard lock(mutex_);
            closed_ = true;
            failed_ |= failed;
        }
        changed_.notify_all();
    }

    bool failed()
    {
        std::lock_guard lock(mutex_);
        return failed_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<DisplayPacket> packet_;
    LocalControls input_;
    bool closed_ = false;
    bool failed_ = false;
};

}  // namespace eos::host
