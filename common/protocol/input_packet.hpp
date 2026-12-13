#pragma once

#include "common/input/input_state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace eos::protocol {

inline constexpr std::size_t headerSize = 40;
inline constexpr std::size_t inputPayloadSize = 6;
inline constexpr std::size_t maxDatagramSize = 256;

struct InputPacket {
    std::uint64_t sessionId = 0;
    std::uint64_t sequence = 0;
    std::uint64_t timestampUs = 0;
    InputState input;
};

using InputDatagram = std::array<std::uint8_t, headerSize + inputPayloadSize>;

enum class DecodeStatus {
    ok,
    length,
    magic,
    version,
    type,
    reserved,
    sequence,
    buttons,
};

InputDatagram encodeInput(const InputPacket& packet);
DecodeStatus decodeInput(const std::uint8_t* data, std::size_t size, InputPacket& packet);
const char* describe(DecodeStatus status);

enum class SessionType : std::uint8_t { hello = 1, welcome = 2, heartbeat = 6, heartbeatReply = 7 };
enum class Stage : std::uint8_t { lobby = 1, playing = 2, roundOver = 3, matchOver = 4 };

struct SessionPacket {
    SessionType type;
    std::uint64_t sessionId = 0;
    std::uint64_t sequence = 0;
    std::uint64_t timestampUs = 0;
    std::uint64_t nonce = 0;
    std::uint64_t roundId = 0;
    std::uint64_t questionId = 0;
    Stage stage = Stage::lobby;
};

struct SessionDatagram {
    std::array<std::uint8_t, headerSize + 17> bytes{};
    std::size_t size = 0;
};

SessionDatagram encodeSession(const SessionPacket& packet);
DecodeStatus decodeSession(const std::uint8_t* data, std::size_t size, SessionPacket& packet);

struct AnswerPacket {
    std::uint64_t sessionId;
    std::uint64_t eventId;
    std::uint64_t timestampUs;
    std::uint64_t roundId;
    std::uint64_t questionId;
    std::uint8_t choice;
};

using AnswerDatagram = std::array<std::uint8_t, headerSize + 18>;
AnswerDatagram encodeAnswer(const AnswerPacket& packet);
bool decodeAnswer(const std::uint8_t* data, std::size_t size, AnswerPacket& packet);

}  // namespace eos::protocol
