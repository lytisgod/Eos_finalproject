#include "common/protocol/session_transport.hpp"

#include <cerrno>
#include <random>
#include <sys/socket.h>
#include <system_error>

namespace eos::protocol {

std::uint64_t randomToken()
{
    std::random_device source;
    std::uint64_t token = 0;
    while (token == 0) {
        token = (static_cast<std::uint64_t>(source()) << 32) | source();
    }
    return token;
}

std::uint64_t timestampUs(Clock::time_point start, Clock::time_point now)
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now - start).count());
}

SessionSocket::SessionSocket(sockaddr_in local)
    : fd_(socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0))
{
    if (!fd_) {
        throw std::system_error(errno, std::generic_category(), "UDP socket");
    }
    if (bind(fd(), reinterpret_cast<const sockaddr*>(&local), sizeof(local)) < 0) {
        throw std::system_error(errno, std::generic_category(), "UDP bind");
    }
    socklen_t size = sizeof(local);
    if (getsockname(fd(), reinterpret_cast<sockaddr*>(&local), &size) < 0) {
        throw std::system_error(errno, std::generic_category(), "UDP getsockname");
    }
    port_ = ntohs(local.sin_port);
}

bool SessionSocket::receive(ReceivedDatagram& packet)
{
    socklen_t from = sizeof(packet.source);
    const auto length = recvfrom(fd(), packet.bytes.data(), packet.bytes.size(), MSG_TRUNC,
                                 reinterpret_cast<sockaddr*>(&packet.source), &from);
    if (length < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            ++receiveErrors_;
        }
        return false;
    }
    packet.size = static_cast<std::size_t>(length);
    return true;
}

bool SessionSocket::send(const std::uint8_t* bytes, std::size_t size, const sockaddr_in& address)
{
    return sendto(fd(), bytes, size, 0, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) ==
           static_cast<ssize_t>(size);
}

}  // namespace eos::protocol
