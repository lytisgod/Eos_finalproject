#include "common/protocol/input_packet.hpp"

#include <iostream>

int main()
{
    using namespace eos::protocol;

    constexpr InputDatagram expected{
        0x44, 0x50, 0x01, 0x03, 0x00, 0x06, 0x00, 0x00,
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28,
        0x15, 0x00, 0xab, 0xcd, 0xef, 0x12,
    };
    const InputPacket input{
        0x0102030405060708, 0x1112131415161718, 0x2122232425262728, {0x15, 0xabcd, 0xef12},
    };
    if (encodeInput(input) != expected) {
        std::cerr << "Encoding differs from the wire bytes\n";
        return 1;
    }

    InputPacket decoded;
    if (decodeInput(expected.data(), expected.size(), decoded) != DecodeStatus::ok ||
        decoded.sessionId != input.sessionId || decoded.sequence != input.sequence ||
        decoded.timestampUs != input.timestampUs || decoded.input.buttons != input.input.buttons ||
        decoded.input.aimX != input.input.aimX || decoded.input.aimY != input.input.aimY) {
        std::cerr << "Decoding differs from the expected fields\n";
        return 1;
    }

    if (decodeInput(expected.data(), 0, decoded) != DecodeStatus::length ||
        decodeInput(expected.data(), expected.size() - 1, decoded) != DecodeStatus::length) {
        std::cerr << "Invalid datagram size was accepted\n";
        return 1;
    }

    struct Mutation {
        std::size_t offset;
        std::uint8_t value;
        DecodeStatus status;
    };
    const Mutation mutations[] = {
        {0, 0, DecodeStatus::magic}, {2, 2, DecodeStatus::version},
        {3, 4, DecodeStatus::type}, {5, 5, DecodeStatus::length},
        {7, 1, DecodeStatus::reserved}, {31, 1, DecodeStatus::reserved},
        {40, 0x80, DecodeStatus::buttons}, {41, 1, DecodeStatus::reserved},
    };
    for (const auto& change : mutations) {
        auto bytes = expected;
        bytes[change.offset] = change.value;
        if (decodeInput(bytes.data(), bytes.size(), decoded) != change.status) {
            std::cerr << "Unexpected decoder result after changing byte " << change.offset << '\n';
            return 1;
        }
    }

    auto noSequence = input;
    noSequence.sequence = 0;
    const auto bytes = encodeInput(noSequence);
    if (decodeInput(bytes.data(), bytes.size(), decoded) != DecodeStatus::sequence) {
        std::cerr << "A zero snapshot sequence was accepted\n";
        return 1;
    }
}
