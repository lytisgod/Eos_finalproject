#include "client/input/evdev_input.hpp"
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

int run(const Options& options)
{
    EvdevInput input(options.keyboard, options.mouse, true);
    const auto start = Clock::now();
    while (!diagnostic::stopRequested) {
        const auto now = Clock::now();
        if (options.duration > 0s && now - start >= options.duration) {
            break;
        }
        input.refresh(now);
        auto descriptors = input.descriptors();
        const auto ready = poll(descriptors.data(), descriptors.size(), 200);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("poll evdev");
            return 1;
        }
        input.process(descriptors[0].revents, descriptors[1].revents);
    }
    input.printSummary();
    return input.bothSeen() ? 0 : 1;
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
