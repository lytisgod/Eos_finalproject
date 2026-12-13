#include "client/input/evdev_state.hpp"
#include "common/input/quiz_layout.hpp"

#include <algorithm>

namespace eos::client {
namespace {

std::uint16_t normalized(int coordinate, int extent)
{
    return static_cast<std::uint16_t>((coordinate * 65535 + extent / 2) / extent);
}

void accumulate(std::int64_t& total, std::int32_t change)
{
    constexpr std::int64_t limit = std::int64_t{1} << 40;
    total = std::clamp(total + change, -limit, limit);
}

unsigned numberChoice(std::uint16_t code)
{
    switch (code) {
    case KEY_1:
    case KEY_KP1: return 1;
    case KEY_2:
    case KEY_KP2: return 2;
    case KEY_3:
    case KEY_KP3: return 3;
    default: return 0;
    }
}

}  // namespace

std::uint8_t buttonFor(DeviceKind kind, std::uint16_t code)
{
    if (kind == DeviceKind::mouse) {
        return code == BTN_LEFT ? InputState::fire : 0;
    }
    switch (code) {
    case KEY_W: return InputState::up;
    case KEY_A: return InputState::left;
    case KEY_S: return InputState::down;
    case KEY_D: return InputState::right;
    default: return 0;
    }
}

EvdevState::DeviceFrame& EvdevState::frameFor(DeviceKind kind)
{
    return kind == DeviceKind::keyboard ? keyboard_ : mouse_;
}

void EvdevState::resetDevice(DeviceKind kind, std::uint8_t buttons)
{
    const auto mask = kind == DeviceKind::keyboard ? (InputState::allowedButtons & ~InputState::fire)
                                                   : InputState::fire;
    const auto held = static_cast<std::uint8_t>(buttons & mask);
    frameFor(kind) = {held, held, 0, 0, false};
}

InputState EvdevState::snapshot() const
{
    return {static_cast<std::uint8_t>(keyboard_.held | mouse_.held),
            normalized(x_, aimWidth), normalized(y_, aimHeight)};
}

unsigned EvdevState::takeQuizChoice()
{
    const auto choice = keyboard_.reportedChoice ? keyboard_.reportedChoice : mouse_.reportedChoice;
    keyboard_.reportedChoice = 0;
    mouse_.reportedChoice = 0;
    return choice;
}

FrameResult EvdevState::consume(DeviceKind kind, const input_event& event)
{
    auto& frame = frameFor(kind);
    if (event.type == EV_SYN && event.code == SYN_DROPPED) {
        frame = {};
        frame.discarding = true;
        return FrameResult::dropped;
    }
    if (frame.discarding) {
        return event.type == EV_SYN && event.code == SYN_REPORT ? FrameResult::resync : FrameResult::pending;
    }
    if (event.type == EV_SYN && event.code == SYN_REPORT) {
        frame.held = frame.pending;
        if (kind == DeviceKind::mouse) {
            x_ = static_cast<int>(std::clamp<std::int64_t>(x_ + frame.dx, 0, aimWidth));
            y_ = static_cast<int>(std::clamp<std::int64_t>(y_ + frame.dy, 0, aimHeight));
            frame.dx = 0;
            frame.dy = 0;
        }
        if (frame.reportedChoice == 0 && frame.choice != 0) {
            frame.reportedChoice = kind == DeviceKind::mouse ? quizOptionAt(snapshot()) : frame.choice;
        }
        frame.choice = 0;
        return FrameResult::report;
    }
    if (event.type == EV_KEY) {
        const auto button = buttonFor(kind, event.code);
        if (event.value == 1) {
            if (frame.choice == 0) {
                if (kind == DeviceKind::mouse && event.code == BTN_LEFT && !(frame.pending & InputState::fire)) {
                    frame.choice = 1;
                } else if (kind == DeviceKind::keyboard) {
                    frame.choice = numberChoice(event.code);
                }
            }
            frame.pending |= button;
        } else if (event.value == 0) {
            frame.pending &= ~button;
        }
    } else if (kind == DeviceKind::mouse && event.type == EV_REL) {
        if (event.code == REL_X) {
            accumulate(frame.dx, event.value);
        } else if (event.code == REL_Y) {
            accumulate(frame.dy, event.value);
        }
    }
    return FrameResult::pending;
}

}  // namespace eos::client
