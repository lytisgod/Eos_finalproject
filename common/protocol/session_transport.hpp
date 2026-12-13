#pragma once

#include "common/protocol/input_packet.hpp"
#include "common/utility/file_descriptor.hpp"

#include <chrono>
#include <netinet/in.h>

namespace eos::protocol {

using Clock = std::chrono::steady_clock;
inline constexpr auto probeInterval = std::chrono::milliseconds(250);
inline constexpr auto inputTimeout = std::chrono::milliseconds(250);
inline constexpr auto sessionTimeout = std::chrono::seconds(2);
inline constexpr int packetsPerPoll = 64;

std::uint64_t randomToken();
std::uint64_t timestampUs(Clock::time_point start, Clock::time_point now);

struct ReceivedDatagram {
    std::array<std::uint8_t, maxDatagramSize> bytes;
    sockaddr_in source{};
    std::size_t size = 0;
};

class SessionSocket {
public:
    explicit SessionSocket(sockaddr_in local);
    int fd() const { return fd_.get(); }
    unsigned port() const { return port_; }
    bool receive(ReceivedDatagram& packet);
    bool send(const std::uint8_t* bytes, std::size_t size, const sockaddr_in& address);
    std::uint64_t receiveErrors() const { return receiveErrors_; }

private:
    FileDescriptor fd_;
    unsigned port_ = 0;
    std::uint64_t receiveErrors_ = 0;
};

}  // namespace eos::protocol
