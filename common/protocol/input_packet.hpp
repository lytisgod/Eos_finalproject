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

}  // namespace eos::protocol
