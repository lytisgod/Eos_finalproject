#pragma once

#include "common/protocol/session_transport.hpp"

#include <iosfwd>
#include <optional>

namespace eos::host {

enum class RemoteStatus { waiting, stale, active };

class RemoteInput {
public:
    RemoteInput(sockaddr_in local, in_addr expectedPeer);

    unsigned port() const { return socket_.port(); }
    unsigned service(protocol::Clock::time_point now, std::uint64_t round, protocol::Stage stage,
                     std::uint64_t question, bool acceptingAnswers);
    InputState snapshot(protocol::Clock::time_point now) const;
    RemoteStatus status(protocol::Clock::time_point now) const;
    void printSummary(std::ostream& output) const;

private:
    struct Peer {
        sockaddr_in address;
        std::uint64_t nonce;
        std::uint64_t id;
        protocol::Clock::time_point deadline;
        std::optional<protocol::Clock::time_point> lastInput;
        std::uint64_t lastInputSequence = 0;
        std::uint64_t lastProbe = 0;
        bool active = false;
    };

    void control(const protocol::SessionPacket& packet, const sockaddr_in& sender,
                 protocol::Clock::time_point now, std::uint64_t round, protocol::Stage stage,
                 std::uint64_t question);
    void acceptSnapshot(const protocol::InputPacket& packet, const sockaddr_in& sender,
                        protocol::Clock::time_point now);
    void activate(protocol::Clock::time_point now);
    void send(protocol::SessionPacket packet, protocol::Clock::time_point now);
    bool matches(std::uint64_t id, const sockaddr_in& sender) const;

    protocol::SessionSocket socket_;
    in_addr expectedPeer_;
    protocol::Clock::time_point start_{protocol::Clock::now()};
    std::optional<Peer> peer_;
    InputState latest_{0, 32768, 32768};
    RemoteStatus reported_ = RemoteStatus::waiting;
    std::uint64_t connections_ = 0;
    std::uint64_t snapshots_ = 0;
    std::uint64_t stalePackets_ = 0;
    std::uint64_t rejected_ = 0;
    std::uint64_t sendErrors_ = 0;
};

}  // namespace eos::host
