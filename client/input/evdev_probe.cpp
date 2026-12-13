#include "client/input/evdev_devices.hpp"
#include "common/utility/diagnostic_cli.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <poll.h>

namespace {

using namespace eos;
using namespace eos::client;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Options {
    std::string keyboard;
    std::string mouse;
    std::chrono::seconds duration{0};
};

void usage(std::ostream& output)
{
    output << "Usage: evdev_probe --list\n"
              "       evdev_probe [--keyboard PATH] [--mouse PATH] [--seconds N]\n"
              "Only W/A/S/D, left mouse button, and relative X/Y affect the snapshots.\n";
}

bool parse(int argc, char* argv[], Options& options)
{
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (++i == argc || argv[i][0] == '\0') {
            return false;
        }
        if (option == "--keyboard") {
            options.keyboard = argv[i];
        } else if (option == "--mouse") {
            options.mouse = argv[i];
        } else if (option == "--seconds") {
            std::uint64_t seconds = 0;
            if (!diagnostic::parseUnsigned(argv[i], seconds) || seconds > 86400) {
                return false;
            }
            options.duration = std::chrono::seconds(seconds);
        } else {
            return false;
        }
    }
    return true;
}

void listDevices()
{
    const auto devices = discoverDevices();
    for (const auto& device : devices) {
        std::cout << "path=" << device.path << " keyboard=" << device.keyboard << " mouse=" << device.mouse;
        if (device.error) {
            std::cout << " error=" << std::strerror(device.error);
        }
        std::cout << '\n';
    }
    std::cout << "listed=" << devices.size() << '\n';
}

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

void status(Slot& slot, const std::string& message)
{
    if (slot.status != message) {
        slot.status = message;
        std::cout << "device=" << deviceName(slot.kind) << ' ' << message << std::endl;
    }
}

struct Probe {
    EvdevState state;
    InputState last{};
    std::uint64_t snapshots = 0;

    void printSnapshot()
    {
        const auto current = state.snapshot();
        if (snapshots != 0 && current.buttons == last.buttons && current.aimX == last.aimX &&
            current.aimY == last.aimY) {
            return;
        }
        last = current;
        ++snapshots;
        std::cout << "snapshot buttons=" << static_cast<unsigned>(current.buttons)
                  << " aim_x=" << current.aimX << " aim_y=" << current.aimY << std::endl;
    }

    void attach(Slot& slot, const std::vector<DeviceCandidate>& candidates)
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
        state.resetDevice(slot.kind, held);
        status(slot, "status=online path=" + path);
        printSnapshot();
    }

    void detach(Slot& slot, const std::string& reason)
    {
        slot.fd = {};
        ++slot.disconnects;
        state.resetDevice(slot.kind);
        status(slot, "status=offline reason=" + reason);
        printSnapshot();
    }

    void drain(Slot& slot)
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
            const auto result = state.consume(slot.kind, events[i]);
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
                state.resetDevice(slot.kind, held);
                std::cout << "device=" << deviceName(slot.kind) << " sync=restored" << std::endl;
                printSnapshot();
            }
        }
    }
};

int run(const Options& options)
{
    std::array slots{Slot(DeviceKind::keyboard, options.keyboard), Slot(DeviceKind::mouse, options.mouse)};
    Probe probe;
    probe.printSnapshot();
    const auto start = Clock::now();
    auto nextScan = start;
    while (!diagnostic::stopRequested) {
        const auto now = Clock::now();
        if (options.duration > 0s && now - start >= options.duration) {
            break;
        }
        if (now >= nextScan && (!slots[0].fd || !slots[1].fd)) {
            const bool discover = (!slots[0].fd && slots[0].selectedPath.empty()) ||
                                  (!slots[1].fd && slots[1].selectedPath.empty());
            const auto candidates = discover ? discoverDevices() : std::vector<DeviceCandidate>{};
            for (auto& slot : slots) {
                if (!slot.fd) {
                    probe.attach(slot, candidates);
                }
            }
            nextScan = Clock::now() + 1s;
        }

        std::array<pollfd, 2> descriptors{{
            {slots[0].fd.get(), POLLIN, 0}, {slots[1].fd.get(), POLLIN, 0},
        }};
        const auto ready = poll(descriptors.data(), descriptors.size(), 200);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("poll evdev");
            return 1;
        }
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (descriptors[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                probe.detach(slots[i], "device removed or unavailable");
            } else if (descriptors[i].revents & POLLIN) {
                probe.drain(slots[i]);
            }
        }
    }
    for (const auto& slot : slots) {
        std::cout << "input_summary device=" << deviceName(slot.kind)
                  << " connections=" << slot.connections << " disconnects=" << slot.disconnects
                  << " sync_dropped=" << slot.dropped << " online=" << static_cast<bool>(slot.fd) << '\n';
    }
    return slots[0].connections > 0 && slots[1].connections > 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc == 2) {
        if (std::string_view(argv[1]) == "--list") {
            listDevices();
            return 0;
        }
        if (std::string_view(argv[1]) == "--help") {
            usage(std::cout);
            return 0;
        }
    }
    Options options;
    if (!parse(argc, argv, options)) {
        usage(std::cerr);
        return 2;
    }
    if (!diagnostic::installStopHandlers()) {
        std::perror("sigaction");
        return 1;
    }
    return run(options);
}
