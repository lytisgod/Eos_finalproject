#include "common/protocol/input_packet.hpp"
#include "common/utility/udp_diagnostic.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <poll.h>

namespace {

using Clock = std::chrono::steady_clock;
using namespace eos::diagnostic;
using eos::protocol::DecodeStatus;

constexpr std::size_t sequenceWindow = 1024;
constexpr auto maxPollWait = std::chrono::milliseconds(250);

struct Options {
    sockaddr_in local{};
    sockaddr_in peer{};
    std::chrono::milliseconds idleTimeout{0};
    bool verbose = false;
};

void usage(std::ostream& output)
{
    output << "Usage: udp_receiver BIND_IP PORT PEER_IP [--idle-ms N] [--verbose]\n"
              "Use port 0 for an OS-assigned port and idle time 0 to wait until interrupted.\n";
}

bool parseOptions(int argc, char* argv[], Options& options)
{
    std::uint64_t port = 0;
    if (argc < 4 || !parseUnsigned(argv[2], port) || port > 65535 ||
        !makeAddress(argv[1], static_cast<std::uint16_t>(port), options.local) ||
        !makeAddress(argv[3], 0, options.peer)) {
        return false;
    }
    for (int i = 4; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--verbose") {
            options.verbose = true;
            continue;
        }
        std::uint64_t value = 0;
        if (option != "--idle-ms" || ++i == argc || !parseUnsigned(argv[i], value) ||
            value > 86'400'000) {
            return false;
        }
        options.idleTimeout = std::chrono::milliseconds(value);
    }
    return true;
}

struct Statistics {
    std::array<std::uint64_t, sequenceWindow> seen{};
    std::uint64_t datagrams = 0;
    std::uint64_t unique = 0;
    std::uint64_t duplicates = 0;
    std::uint64_t reordered = 0;
    std::uint64_t tooOld = 0;
    std::uint64_t highest = 0;
    std::uint64_t malformed = 0;
    std::uint64_t truncated = 0;
    std::uint64_t foreign = 0;
    std::uint64_t wrongSession = 0;
    std::uint64_t receiveErrors = 0;
    Clock::time_point lastUnique{};
    std::uint64_t gapMinimum = 0;
    std::uint64_t gapMaximum = 0;
    std::uint64_t gapTotal = 0;

    void record(const eos::protocol::InputPacket& packet, Clock::time_point now, bool verbose)
    {
        const auto sequence = packet.sequence;
        if (sequence < highest && highest - sequence >= seen.size()) {
            ++tooOld;
            return;
        }
        auto& slot = seen[sequence % seen.size()];
        if (slot == sequence) {
            ++duplicates;
            return;
        }
        slot = sequence;
        if (sequence < highest) {
            ++reordered;
        }
        highest = std::max(highest, sequence);
        ++unique;
        if (verbose || unique == 1) {
            std::cout << "received_seq=" << sequence << " sender_us=" << packet.timestampUs;
        }
        if (unique > 1) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - lastUnique);
            const auto gap = static_cast<std::uint64_t>(elapsed.count());
            gapMinimum = unique == 2 ? gap : std::min(gapMinimum, gap);
            gapMaximum = std::max(gapMaximum, gap);
            gapTotal += gap;
            if (verbose) {
                std::cout << " arrival_gap_us=" << gap;
            }
        }
        if (verbose || unique == 1) {
            std::cout << '\n' << std::flush;
        }
        lastUnique = now;
    }

    void print() const
    {
        const auto gapSamples = unique > 0 ? unique - 1 : 0;
        std::cout << "receiver_summary datagrams=" << datagrams << " unique=" << unique
                  << " duplicates=" << duplicates << " reordered=" << reordered << " too_old=" << tooOld
                  << " highest_seq=" << highest << " missing_through_highest=" << highest - unique
                  << " malformed=" << malformed << " truncated=" << truncated << " foreign=" << foreign
                  << " wrong_session=" << wrongSession << " receive_errors=" << receiveErrors
                  << " gap_samples=" << gapSamples << " gap_min_us=" << gapMinimum
                  << " gap_mean_us=" << (gapSamples ? gapTotal / gapSamples : 0)
                  << " gap_max_us=" << gapMaximum << '\n';
    }
};

int receiveInputs(int socket, const Options& options)
{
    Statistics stats;
    auto lastValid = Clock::now();
    std::uint16_t peerPort = 0;
    pollfd descriptor{socket, POLLIN, 0};
    std::array<std::uint8_t, eos::protocol::maxDatagramSize> buffer{};
    while (!stopRequested) {
        auto wait = maxPollWait;
        if (options.idleTimeout.count() > 0) {
            const auto remaining = lastValid + options.idleTimeout - Clock::now();
            if (remaining <= Clock::duration::zero()) {
                break;
            }
            wait = std::min(wait, std::chrono::ceil<std::chrono::milliseconds>(remaining));
        }
        const auto ready = poll(&descriptor, 1, static_cast<int>(wait.count()));
        if (ready == 0 || (ready < 0 && errno == EINTR)) {
            continue;
        }
        if (ready < 0) {
            std::perror("poll");
            ++stats.receiveErrors;
            break;
        }
        if (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            std::cerr << "UDP socket error, poll returned flags=" << descriptor.revents << '\n';
            ++stats.receiveErrors;
            break;
        }

        sockaddr_in source{};
        iovec payload{buffer.data(), buffer.size()};
        msghdr message{};
        message.msg_name = &source;
        message.msg_namelen = sizeof(source);
        message.msg_iov = &payload;
        message.msg_iovlen = 1;
        const auto length = recvmsg(socket, &message, 0);
        if (length < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            std::perror("recvmsg");
            ++stats.receiveErrors;
            break;
        }
        const auto now = Clock::now();
        ++stats.datagrams;
        if (message.msg_namelen < sizeof(source) || source.sin_family != AF_INET ||
            source.sin_addr.s_addr != options.peer.sin_addr.s_addr ||
            (peerPort != 0 && source.sin_port != peerPort)) {
            ++stats.foreign;
            continue;
        }
        if (message.msg_flags & MSG_TRUNC) {
            ++stats.truncated;
            continue;
        }
        eos::protocol::InputPacket packet;
        const auto status = eos::protocol::decodeInput(buffer.data(), static_cast<std::size_t>(length), packet);
        if (status != DecodeStatus::ok) {
            ++stats.malformed;
            if (options.verbose) {
                std::cerr << "discard reason=" << eos::protocol::describe(status) << '\n';
            }
            continue;
        }
        if (packet.sessionId != 0) {
            ++stats.wrongSession;
            continue;
        }
        peerPort = source.sin_port;
        lastValid = now;
        stats.record(packet, now, options.verbose);
    }
    stats.print();
    return stats.receiveErrors == 0 ? 0 : 1;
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
    if (bind(socketFd.get(), reinterpret_cast<const sockaddr*>(&options.local), sizeof(options.local)) < 0) {
        std::perror("bind receiver IPv4");
        return 1;
    }
    socklen_t size = sizeof(options.local);
    if (getsockname(socketFd.get(), reinterpret_cast<sockaddr*>(&options.local), &size) < 0) {
        std::perror("getsockname");
        return 1;
    }
    if (!installStopHandlers()) {
        std::perror("sigaction");
        return 1;
    }
    std::cout << "listening bind_ip=" << argv[1] << " port=" << ntohs(options.local.sin_port)
              << " peer_ip=" << argv[3] << std::endl;
    return receiveInputs(socketFd.get(), options);
}
