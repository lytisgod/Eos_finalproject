#include "common/protocol/input_packet.hpp"

namespace eos::protocol {

namespace {

constexpr std::uint16_t magic = 0x4450;
constexpr std::uint8_t version = 1;
constexpr std::uint8_t inputType = 3;

void writeBigEndian(std::uint8_t* bytes, std::size_t width, std::uint64_t value)
{
    for (std::size_t i = width; i > 0; --i) {
        bytes[i - 1] = static_cast<std::uint8_t>(value);
        value >>= 8;
    }
}

std::uint64_t readBigEndian(const std::uint8_t* bytes, std::size_t width)
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < width; ++i) {
        value = (value << 8) | bytes[i];
    }
    return value;
}

void writeHeader(std::uint8_t* bytes, std::uint8_t type, std::size_t payloadSize,
                 std::uint64_t session, std::uint64_t sequence, std::uint64_t timestamp)
{
    writeBigEndian(bytes, 2, magic);
    bytes[2] = version;
    bytes[3] = type;
    writeBigEndian(bytes + 4, 2, payloadSize);
    writeBigEndian(bytes + 8, 8, session);
    writeBigEndian(bytes + 16, 8, sequence);
    writeBigEndian(bytes + 32, 8, timestamp);
}

bool zeroReserved(const std::uint8_t* bytes)
{
    return readBigEndian(bytes + 6, 2) == 0 && readBigEndian(bytes + 24, 8) == 0;
}

int controlPayloadSize(SessionType type)
{
    switch (type) {
    case SessionType::hello:
    case SessionType::welcome: return 8;
    case SessionType::heartbeat: return 0;
    case SessionType::heartbeatReply: return 17;
    }
    return -1;
}

}  // namespace

InputDatagram encodeInput(const InputPacket& packet)
{
    InputDatagram bytes{};
    writeHeader(bytes.data(), inputType, inputPayloadSize, packet.sessionId, packet.sequence, packet.timestampUs);
    bytes[40] = packet.input.buttons;
    writeBigEndian(bytes.data() + 42, 2, packet.input.aimX);
    writeBigEndian(bytes.data() + 44, 2, packet.input.aimY);
    return bytes;
}

DecodeStatus decodeInput(const std::uint8_t* data, std::size_t size, InputPacket& packet)
{
    if (size != headerSize + inputPayloadSize || readBigEndian(data + 4, 2) != inputPayloadSize) {
        return DecodeStatus::length;
    }
    if (readBigEndian(data, 2) != magic) {
        return DecodeStatus::magic;
    }
    if (data[2] != version) {
        return DecodeStatus::version;
    }
    if (data[3] != inputType) {
        return DecodeStatus::type;
    }
    // INPUT_STATE leaves both reserved fields and the event ID at zero.
    if (!zeroReserved(data) || data[41] != 0) {
        return DecodeStatus::reserved;
    }
    const auto sequence = readBigEndian(data + 16, 8);
    if (sequence == 0) {
        return DecodeStatus::sequence;
    }
    if ((data[40] & ~InputState::allowedButtons) != 0) {
        return DecodeStatus::buttons;
    }
    packet = {
        readBigEndian(data + 8, 8),
        sequence,
        readBigEndian(data + 32, 8),
        {data[40], static_cast<std::uint16_t>(readBigEndian(data + 42, 2)),
         static_cast<std::uint16_t>(readBigEndian(data + 44, 2))},
    };
    return DecodeStatus::ok;
}

SessionDatagram encodeSession(const SessionPacket& packet)
{
    SessionDatagram result;
    const auto payloadSize = controlPayloadSize(packet.type);
    if (payloadSize < 0) {
        return result;
    }
    result.size = headerSize + static_cast<std::size_t>(payloadSize);
    auto* bytes = result.bytes.data();
    writeHeader(bytes, static_cast<std::uint8_t>(packet.type), static_cast<std::size_t>(payloadSize),
                packet.sessionId, packet.sequence, packet.timestampUs);
    if (packet.type == SessionType::hello || packet.type == SessionType::welcome) {
        writeBigEndian(bytes + headerSize, 8, packet.nonce);
    } else if (packet.type == SessionType::heartbeatReply) {
        writeBigEndian(bytes + headerSize, 8, packet.roundId);
        writeBigEndian(bytes + headerSize + 8, 8, packet.questionId);
        bytes[headerSize + 16] = static_cast<std::uint8_t>(packet.stage);
    }
    return result;
}

DecodeStatus decodeSession(const std::uint8_t* data, std::size_t size, SessionPacket& packet)
{
    if (size < headerSize || readBigEndian(data + 4, 2) != size - headerSize) {
        return DecodeStatus::length;
    }
    if (readBigEndian(data, 2) != magic) {
        return DecodeStatus::magic;
    }
    if (data[2] != version) {
        return DecodeStatus::version;
    }
    const auto type = static_cast<SessionType>(data[3]);
    const auto payloadSize = controlPayloadSize(type);
    if (payloadSize < 0) {
        return DecodeStatus::type;
    }
    if (size != headerSize + static_cast<std::size_t>(payloadSize)) {
        return DecodeStatus::length;
    }
    if (!zeroReserved(data)) {
        return DecodeStatus::reserved;
    }
    SessionPacket decoded{type, readBigEndian(data + 8, 8), readBigEndian(data + 16, 8),
                          readBigEndian(data + 32, 8)};
    if ((type == SessionType::hello) != (decoded.sessionId == 0)) {
        return DecodeStatus::reserved;
    }
    if (type == SessionType::hello || type == SessionType::welcome) {
        decoded.nonce = readBigEndian(data + headerSize, 8);
        if (decoded.sequence != 0 || decoded.nonce == 0) {
            return DecodeStatus::sequence;
        }
    } else {
        if (decoded.sequence == 0) {
            return DecodeStatus::sequence;
        }
        if (type == SessionType::heartbeatReply) {
            decoded.roundId = readBigEndian(data + headerSize, 8);
            decoded.questionId = readBigEndian(data + headerSize + 8, 8);
            const auto stage = data[headerSize + 16];
            if (stage < static_cast<std::uint8_t>(Stage::lobby) ||
                stage > static_cast<std::uint8_t>(Stage::matchOver)) {
                return DecodeStatus::reserved;
            }
            decoded.stage = static_cast<Stage>(stage);
        }
    }
    packet = decoded;
    return DecodeStatus::ok;
}

AnswerDatagram encodeAnswer(const AnswerPacket& packet)
{
    AnswerDatagram bytes{};
    writeHeader(bytes.data(), 4, 18, packet.sessionId, 0, packet.timestampUs);
    writeBigEndian(bytes.data() + 24, 8, packet.eventId);
    bytes[40] = 2;
    writeBigEndian(bytes.data() + 41, 8, packet.roundId);
    writeBigEndian(bytes.data() + 49, 8, packet.questionId);
    bytes[57] = packet.choice;
    return bytes;
}

bool decodeAnswer(const std::uint8_t* data, std::size_t size, AnswerPacket& packet)
{
    if (size != headerSize + 18 || readBigEndian(data, 2) != magic ||
        data[2] != version || data[3] != 4 || readBigEndian(data + 4, 2) != 18 ||
        readBigEndian(data + 6, 2) != 0 || readBigEndian(data + 16, 8) != 0 ||
        data[40] != 2 || data[57] < 1 || data[57] > 3) {
        return false;
    }
    const AnswerPacket decoded{readBigEndian(data + 8, 8), readBigEndian(data + 24, 8),
                               readBigEndian(data + 32, 8), readBigEndian(data + 41, 8),
                               readBigEndian(data + 49, 8), data[57]};
    if (decoded.sessionId == 0 || decoded.eventId == 0 || decoded.roundId == 0 || decoded.questionId == 0) {
        return false;
    }
    packet = decoded;
    return true;
}

const char* describe(DecodeStatus status)
{
    switch (status) {
    case DecodeStatus::ok: return "ok";
    case DecodeStatus::length: return "length";
    case DecodeStatus::magic: return "magic";
    case DecodeStatus::version: return "version";
    case DecodeStatus::type: return "type";
    case DecodeStatus::reserved: return "reserved";
    case DecodeStatus::sequence: return "sequence";
    case DecodeStatus::buttons: return "buttons";
    }
    return "unknown";
}

}  // namespace eos::protocol
