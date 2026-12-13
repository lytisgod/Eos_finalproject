#pragma once

#include <charconv>
#include <csignal>
#include <cstdint>
#include <string_view>

namespace eos::diagnostic {

inline bool parseUnsigned(std::string_view text, std::uint64_t& value)
{
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

inline volatile std::sig_atomic_t stopRequested = 0;

inline void requestStop(int) { stopRequested = 1; }

inline bool installStopHandlers()
{
    struct sigaction action {};
    action.sa_handler = requestStop;
    sigemptyset(&action.sa_mask);
    return sigaction(SIGINT, &action, nullptr) == 0 && sigaction(SIGTERM, &action, nullptr) == 0;
}

}  // namespace eos::diagnostic
