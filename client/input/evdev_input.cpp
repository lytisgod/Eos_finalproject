#include "client/input/evdev_input.hpp"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <utility>

namespace eos::client {
using namespace std::chrono_literals;

EvdevInput::EvdevInput(const std::string& keyboard, const std::string& mouse, bool logSnapshots)
    : slots_{Slot(DeviceKind::keyboard, keyboard), Slot(DeviceKind::mouse, mouse)}, logSnapshots_(logSnapshots)
{
    printSnapshot();
}

std::array<pollfd, 2> EvdevInput::descriptors() const
{
    return {{{slots_[0].fd.get(), POLLIN, 0}, {slots_[1].fd.get(), POLLIN, 0}}};
}

void EvdevInput::process(short keyboardEvents, short mouseEvents)
{
    const std::array events{keyboardEvents, mouseEvents};
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (events[i] & (POLLERR | POLLHUP | POLLNVAL)) {
            detach(slots_[i], "device removed or unavailable");
        } else if (events[i] & POLLIN) {
            drain(slots_[i]);
        }
    }
}

void EvdevInput::refresh(Clock::time_point now)
{
    if (now < nextScan_ || (slots_[0].fd && slots_[1].fd)) {
        return;
    }
    const bool discover = (!slots_[0].fd && slots_[0].selectedPath.empty()) ||
                          (!slots_[1].fd && slots_[1].selectedPath.empty());
    const auto candidates = discover ? discoverDevices() : std::vector<DeviceCandidate>{};
    for (auto& slot : slots_) {
        if (!slot.fd) {
            attach(slot, candidates);
        }
    }
    nextScan_ = Clock::now() + 1s;
}

bool EvdevInput::bothSeen() const
{
    return slots_[0].connections > 0 && slots_[1].connections > 0;
}

void EvdevInput::printSummary() const
{
    for (const auto& slot : slots_) {
        std::cout << "input_summary device=" << deviceName(slot.kind)
                  << " connections=" << slot.connections << " disconnects=" << slot.disconnects
                  << " sync_dropped=" << slot.dropped << " online=" << static_cast<bool>(slot.fd) << '\n';
    }
}

void EvdevInput::status(Slot& slot, const std::string& message)
{
    if (slot.status != message) {
        slot.status = message;
        std::cout << "device=" << deviceName(slot.kind) << ' ' << message << std::endl;
    }
}

void EvdevInput::printSnapshot()
{
    if (!logSnapshots_) {
        return;
    }
    const auto current = state_.snapshot();
    if (snapshots_ != 0 && current.buttons == last_.buttons && current.aimX == last_.aimX &&
        current.aimY == last_.aimY) {
        return;
    }
    last_ = current;
    ++snapshots_;
    std::cout << "snapshot buttons=" << static_cast<unsigned>(current.buttons)
              << " aim_x=" << current.aimX << " aim_y=" << current.aimY << std::endl;
}

void EvdevInput::attach(Slot& slot, const std::vector<DeviceCandidate>& candidates)
{
    auto path = slot.selectedPath;
    if (path.empty()) {
        for (const auto& candidate : candidates) {
            if (!candidate.supports(slot.kind)) {
                continue;
            }
            if (!path.empty()) {
                status(slot, "status=ambiguous. Use --list and choose a device path.");
                return;
            }
            path = candidate.path;
        }
        if (path.empty()) {
            status(slot, "status=waiting. Use --list to check devices and permissions.");
            return;
        }
    }

    std::string error;
    auto fd = openDevice(path, slot.kind, error);
    if (!fd) {
        status(slot, "status=waiting path=" + path + " error=" + error);
        return;
    }
    std::uint8_t held = 0;
    if (!readHeldButtons(fd.get(), slot.kind, held)) {
        const int errorNumber = errno;
        status(slot, "status=waiting path=" + path + " error=" + std::strerror(errorNumber));
        return;
    }
    if (path.find("/dev/input/by-") == 0) {
        slot.selectedPath = path;
    }
    slot.fd = std::move(fd);
    ++slot.connections;
    state_.resetDevice(slot.kind, held);
    status(slot, "status=online path=" + path);
    printSnapshot();
}

void EvdevInput::detach(Slot& slot, const std::string& reason)
{
    slot.fd = {};
    ++slot.disconnects;
    state_.resetDevice(slot.kind);
    status(slot, "status=offline reason=" + reason);
    printSnapshot();
}

void EvdevInput::drain(Slot& slot)
{
    std::array<input_event, 64> events{};
    const auto length = read(slot.fd.get(), events.data(), sizeof(events));
    if (length < 0) {
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
            detach(slot, std::strerror(errno));
        }
        return;
    }
    if (length == 0 || length % sizeof(input_event) != 0) {
        detach(slot, length == 0 ? "end of input" : "incomplete evdev event");
        return;
    }
    for (std::size_t i = 0; i < static_cast<std::size_t>(length) / sizeof(input_event); ++i) {
        const auto result = state_.consume(slot.kind, events[i]);
        if (result == FrameResult::dropped) {
            ++slot.dropped;
            std::cout << "device=" << deviceName(slot.kind) << " sync=dropped" << std::endl;
            printSnapshot();
        } else if (result == FrameResult::report) {
            printSnapshot();
        } else if (result == FrameResult::resync) {
            std::uint8_t held = 0;
            if (!readHeldButtons(slot.fd.get(), slot.kind, held)) {
                detach(slot, std::strerror(errno));
                return;
            }
            state_.resetDevice(slot.kind, held);
            std::cout << "device=" << deviceName(slot.kind) << " sync=restored" << std::endl;
            printSnapshot();
        }
    }
}

}  // namespace eos::client
