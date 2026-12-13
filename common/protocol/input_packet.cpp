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

}  // namespace

InputDatagram encodeInput(const InputPacket& packet)
{
    InputDatagram bytes{};
    writeBigEndian(bytes.data(), 2, magic);
    bytes[2] = version;
    bytes[3] = inputType;
    writeBigEndian(bytes.data() + 4, 2, inputPayloadSize);
    writeBigEndian(bytes.data() + 8, 8, packet.sessionId);
    writeBigEndian(bytes.data() + 16, 8, packet.sequence);
    writeBigEndian(bytes.data() + 32, 8, packet.timestampUs);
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
    if (readBigEndian(data + 6, 2) != 0 || readBigEndian(data + 24, 8) != 0 || data[41] != 0) {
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
