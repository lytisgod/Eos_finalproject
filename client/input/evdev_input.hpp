#pragma once

#include "client/input/evdev_devices.hpp"

#include <array>
#include <chrono>
#include <poll.h>

namespace eos::client {

class EvdevInput {
public:
    using Clock = std::chrono::steady_clock;

    EvdevInput(const std::string& keyboard, const std::string& mouse, bool logSnapshots = false);
    std::array<pollfd, 2> descriptors() const;
    void process(short keyboardEvents, short mouseEvents);
    void refresh(Clock::time_point now);
    InputState snapshot() const { return state_.snapshot(); }
    unsigned takeQuizChoice() { return state_.takeQuizChoice(); }
    bool bothSeen() const;
    void printSummary() const;

private:
    struct Slot {
        Slot(DeviceKind role, const std::string& path) : kind(role), selectedPath(path) {}
        DeviceKind kind;
        std::string selectedPath;
        std::string status;
        FileDescriptor fd;
        unsigned connections = 0;
        unsigned disconnects = 0;
        unsigned dropped = 0;
    };

    static void status(Slot& slot, const std::string& message);
    void attach(Slot& slot, const std::vector<DeviceCandidate>& candidates);
    void detach(Slot& slot, const std::string& reason);
    void drain(Slot& slot);
    void printSnapshot();

    std::array<Slot, 2> slots_;
    EvdevState state_;
    Clock::time_point nextScan_{};
    bool logSnapshots_;
    InputState last_{};
    std::uint64_t snapshots_ = 0;
};

}  // namespace eos::client
