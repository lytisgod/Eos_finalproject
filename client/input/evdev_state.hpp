#pragma once

#include "common/input/input_state.hpp"

#include <linux/input.h>

namespace eos::client {

enum class DeviceKind { keyboard, mouse };
enum class FrameResult { pending, report, dropped, resync };

std::uint8_t buttonFor(DeviceKind kind, std::uint16_t code);

class EvdevState {
public:
    FrameResult consume(DeviceKind kind, const input_event& event);
    void resetDevice(DeviceKind kind, std::uint8_t buttons = 0);
    InputState snapshot() const;
    unsigned takeQuizChoice();

private:
    struct DeviceFrame {
        std::uint8_t held = 0;
        std::uint8_t pending = 0;
        std::int64_t dx = 0;
        std::int64_t dy = 0;
        bool discarding = false;
        unsigned choice = 0;
        unsigned reportedChoice = 0;
    };

    DeviceFrame& frameFor(DeviceKind kind);

    DeviceFrame keyboard_;
    DeviceFrame mouse_;
    int x_ = aimWidth / 2;
    int y_ = aimHeight / 2;
};

}  // namespace eos::client
