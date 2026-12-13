#pragma once

#include "common/game/simulation.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>

namespace eos::host {

class FixedStep {
public:
    struct Batch {
        unsigned steps = 0;
        std::uint64_t dropped = 0;
    };

    Batch advance(std::chrono::nanoseconds elapsed)
    {
        if (elapsed <= std::chrono::nanoseconds::zero()) {
            return {};
        }
        // Accumulate integer fractions of a tick so 60 ticks take exactly one second.
        const auto wholeSeconds = static_cast<std::uint64_t>(elapsed.count() / nanosecondsPerSecond);
        fraction_ += (elapsed.count() % nanosecondsPerSecond) * game::ticksPerSecond;
        const auto due = wholeSeconds * game::ticksPerSecond + fraction_ / nanosecondsPerSecond;
        fraction_ %= nanosecondsPerSecond;
        const auto steps = std::min<std::uint64_t>(due, 4);
        return {static_cast<unsigned>(steps), due - steps};
    }

    std::chrono::nanoseconds untilNextTick() const
    {
        return std::chrono::nanoseconds(
            (nanosecondsPerSecond - fraction_ + game::ticksPerSecond - 1) / game::ticksPerSecond);
    }

private:
    static constexpr std::int64_t nanosecondsPerSecond = 1'000'000'000;
    std::int64_t fraction_ = 0;
};

}  // namespace eos::host
