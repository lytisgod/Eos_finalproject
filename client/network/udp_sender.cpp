#include "common/protocol/input_packet.hpp"
#include "common/utility/udp_diagnostic.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <limits>
#include <thread>

namespace {

using Clock = std::chrono::steady_clock;
using namespace eos::diagnostic;

struct Options {
    sockaddr_in source{};
    sockaddr_in host{};
    unsigned rate = 60;
    std::uint64_t count = 0;
    bool verbose = false;
};

void usage(std::ostream& output)
{
    output << "Usage: udp_sender SOURCE_IP HOST_IP PORT [--rate 30|60|120] "
              "[--count N] [--verbose]\n"
              "Use --count 0 to send until interrupted.\n";
}

bool parseOptions(int argc, char* argv[], Options& options)
{
    std::uint64_t port = 0;
    if (argc < 4 || !parseUnsigned(argv[3], port) || port == 0 || port > 65535 ||
        !makeAddress(argv[1], 0, options.source) ||
        !makeAddress(argv[2], static_cast<std::uint16_t>(port), options.host)) {
        return false;
    }
    for (int i = 4; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--verbose") {
            options.verbose = true;
            continue;
        }
        std::uint64_t value = 0;
        if (++i == argc || !parseUnsigned(argv[i], value)) {
            return false;
        }
        if (option == "--rate" && (value == 30 || value == 60 || value == 120)) {
            options.rate = static_cast<unsigned>(value);
        } else if (option == "--count") {
            options.count = value;
        } else {
            return false;
        }
    }
    return true;
}

eos::InputState simulatedInput(std::uint64_t sequence, unsigned rate)
{
    const auto direction = ((sequence - 1) / rate) % 4;
    const auto aim = static_cast<std::uint16_t>((sequence % 256) * 257);
    return {static_cast<std::uint8_t>(1u << direction), aim, static_cast<std::uint16_t>(65535 - aim)};
}

int sendInputs(int socket, const Options& options)
{
    const auto period = std::chrono::nanoseconds(1'000'000'000 / options.rate);
    const auto start = Clock::now();
    auto deadline = start;
    std::uint64_t attempted = 0;
    std::uint64_t sent = 0;
    std::uint64_t errors = 0;
    std::uint64_t skippedSlots = 0;
    while (!stopRequested && (options.count == 0 || attempted < options.count) &&
           attempted < std::numeric_limits<std::uint64_t>::max()) {
        std::this_thread::sleep_until(deadline);
        if (stopRequested) {
            break;
        }
        const auto timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
            Clock::now() - start).count();
        const auto sequence = ++attempted;
        const auto bytes = eos::protocol::encodeInput(
            {0, sequence, static_cast<std::uint64_t>(timestamp), simulatedInput(sequence, options.rate)});
        const auto length = sendto(socket, bytes.data(), bytes.size(), 0,
                                   reinterpret_cast<const sockaddr*>(&options.host), sizeof(options.host));
        if (length == static_cast<ssize_t>(bytes.size())) {
            ++sent;
            if (options.verbose) {
                std::cout << "sent_seq=" << sequence << " sender_us=" << timestamp << '\n';
            }
        } else {
            ++errors;
            if (errors == 1 || options.verbose) {
                if (length < 0) {
                    std::perror("sendto");
                } else {
                    std::cerr << "sendto returned an unexpected datagram length\n";
                }
            }
        }

        deadline += period;
        const auto now = Clock::now();
        if (deadline <= now) {
            // Advance the schedule without sending a burst of missed snapshots.
            const auto missed = (now - deadline) / period + 1;
            deadline += period * missed;
            skippedSlots += static_cast<std::uint64_t>(missed);
        }
    }
    std::cout << "sender_summary rate_hz=" << options.rate << " attempted=" << attempted
              << " sent=" << sent << " send_errors=" << errors
              << " skipped_slots=" << skippedSlots << " last_seq=" << attempted << '\n';
    return errors == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        usage(std::cout);
        return 0;
    }
    Options options;
    if (!parseOptions(argc, argv, options)) {
        usage(std::cerr);
        return 2;
    }
    const FileDescriptor socketFd(socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (socketFd.get() < 0) {
        std::perror("socket");
        return 1;
    }
    if (bind(socketFd.get(), reinterpret_cast<const sockaddr*>(&options.source), sizeof(options.source)) < 0) {
        std::perror("bind source IPv4");
        return 1;
    }
    if (!installStopHandlers()) {
        std::perror("sigaction");
        return 1;
    }
    std::cout << "sending source_ip=" << argv[1] << " host_ip=" << argv[2]
              << " port=" << argv[3] << " rate_hz=" << options.rate << std::endl;
    return sendInputs(socketFd.get(), options);
}
