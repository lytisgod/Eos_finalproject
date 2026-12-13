#include "host/network/remote_input.hpp"

#include <iostream>

namespace eos::host {
using namespace eos::protocol;

RemoteInput::RemoteInput(sockaddr_in local, in_addr expectedPeer)
    : socket_(local), expectedPeer_(expectedPeer)
{
}

bool RemoteInput::matches(std::uint64_t id, const sockaddr_in& sender) const
{
    return peer_ && peer_->id == id && peer_->address.sin_port == sender.sin_port;
}

void RemoteInput::send(SessionPacket packet, Clock::time_point now)
{
    packet.timestampUs = timestampUs(start_, now);
    const auto bytes = encodeSession(packet);
    if (!socket_.send(bytes.bytes.data(), bytes.size, peer_->address)) {
        ++sendErrors_;
    }
}

void RemoteInput::activate(Clock::time_point now)
{
    if (!peer_->active) {
        peer_->active = true;
        ++connections_;
        std::cout << "remote_session=connected id=" << peer_->id << std::endl;
    }
    peer_->deadline = now + sessionTimeout;
}

void RemoteInput::control(const SessionPacket& packet, const sockaddr_in& sender,
                          Clock::time_point now, std::uint64_t round, Stage stage, std::uint64_t question)
{
    if (packet.type == SessionType::hello) {
        if (!peer_) {
            peer_ = Peer{sender, packet.nonce, randomToken(), now + sessionTimeout, std::nullopt};
        }
        if (matches(peer_->id, sender) && packet.nonce == peer_->nonce) {
            SessionPacket welcome{SessionType::welcome, peer_->id};
            welcome.nonce = peer_->nonce;
            send(welcome, now);
        } else {
            ++rejected_;
        }
        return;
    }
    if (packet.type != SessionType::heartbeat || !matches(packet.sessionId, sender)) {
        ++rejected_;
        return;
    }
    if (packet.sequence <= peer_->lastProbe) {
        ++stalePackets_;
        return;
    }
    peer_->lastProbe = packet.sequence;
    activate(now);
    SessionPacket reply{SessionType::heartbeatReply, peer_->id, packet.sequence};
    reply.roundId = round;
    reply.questionId = question;
    reply.stage = stage;
    send(reply, now);
}

void RemoteInput::acceptSnapshot(const InputPacket& packet, const sockaddr_in& sender, Clock::time_point now)
{
    if (!matches(packet.sessionId, sender)) {
        ++rejected_;
        return;
    }
    if (packet.sequence <= peer_->lastInputSequence) {
        ++stalePackets_;
        return;
    }
    activate(now);
    peer_->lastInputSequence = packet.sequence;
    peer_->lastInput = now;
    latest_ = packet.input;
    ++snapshots_;
}

unsigned RemoteInput::service(Clock::time_point now, std::uint64_t round, Stage stage,
                              std::uint64_t question, bool acceptingAnswers)
{
    if (peer_ && now >= peer_->deadline) {
        if (peer_->active) {
            std::cout << "remote_session=expired id=" << peer_->id << std::endl;
        }
        peer_.reset();
    }
    ReceivedDatagram datagram;
    unsigned choice = 0;
    for (int i = 0; i < packetsPerPoll && socket_.receive(datagram); ++i) {
        if (datagram.source.sin_family != AF_INET || datagram.source.sin_port == 0 ||
            datagram.source.sin_addr.s_addr != expectedPeer_.s_addr || datagram.size > datagram.bytes.size()) {
            ++rejected_;
            continue;
        }
        InputPacket input;
        SessionPacket packet{};
        AnswerPacket answer{};
        if (decodeInput(datagram.bytes.data(), datagram.size, input) == DecodeStatus::ok) {
            acceptSnapshot(input, datagram.source, now);
        } else if (decodeSession(datagram.bytes.data(), datagram.size, packet) == DecodeStatus::ok) {
            control(packet, datagram.source, now, round, stage, question);
        } else if (decodeAnswer(datagram.bytes.data(), datagram.size, answer) && acceptingAnswers &&
                   matches(answer.sessionId, datagram.source) && peer_->active &&
                   answer.roundId == round && answer.questionId == question && choice == 0) {
            choice = answer.choice;
        } else {
            ++rejected_;
        }
    }
    const auto current = status(now);
    if (current != reported_) {
        reported_ = current;
        const auto label = current == RemoteStatus::active ? "active" :
                           current == RemoteStatus::stale ? "stale" : "waiting";
        std::cout << "remote_input=" << label << " buttons=" << static_cast<unsigned>(snapshot(now).buttons)
                  << std::endl;
    }
    return choice;
}

RemoteStatus RemoteInput::status(Clock::time_point now) const
{
    if (!peer_ || !peer_->active || now >= peer_->deadline) {
        return RemoteStatus::waiting;
    }
    if (!peer_->lastInput || now - *peer_->lastInput >= inputTimeout) {
        return RemoteStatus::stale;
    }
    return RemoteStatus::active;
}

InputState RemoteInput::snapshot(Clock::time_point now) const
{
    auto result = latest_;
    if (status(now) != RemoteStatus::active) {
        result.buttons = 0;
    }
    return result;
}

void RemoteInput::printSummary(std::ostream& output) const
{
    output << "remote_summary connections=" << connections_ << " snapshots=" << snapshots_
           << " stale_packets=" << stalePackets_ << " rejected=" << rejected_
           << " send_errors=" << sendErrors_ << " receive_errors=" << socket_.receiveErrors() << '\n';
}

}  // namespace eos::host
