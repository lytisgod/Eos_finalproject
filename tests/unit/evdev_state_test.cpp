#include "client/input/evdev_state.hpp"
#include "common/input/quiz_layout.hpp"

#include <iostream>

namespace {

using eos::InputState;
using namespace eos::client;
constexpr auto keyboard = DeviceKind::keyboard;
constexpr auto mouse = DeviceKind::mouse;

FrameResult event(EvdevState& state, DeviceKind kind, std::uint16_t type, std::uint16_t code,
                  std::int32_t value = 0)
{
    input_event input{};
    input.type = type;
    input.code = code;
    input.value = value;
    return state.consume(kind, input);
}

bool check(bool ok, const char* message)
{
    if (!ok) {
        std::cerr << message << '\n';
    }
    return ok;
}

bool keyboardAndMouse()
{
    EvdevState state;
    event(state, keyboard, EV_KEY, KEY_W, 1);
    event(state, keyboard, EV_KEY, KEY_A, 1);
    event(state, keyboard, EV_KEY, KEY_Q, 1);
    event(state, keyboard, EV_KEY, KEY_S, 2);
    if (!check(state.snapshot().buttons == 0, "keyboard state changed before its report")) {
        return false;
    }
    event(state, keyboard, EV_SYN, SYN_REPORT);
    if (!check(state.snapshot().buttons == (InputState::up | InputState::left),
               "only supported non-repeat keys should be committed")) {
        return false;
    }
    event(state, keyboard, EV_KEY, KEY_W, 0);
    event(state, keyboard, EV_SYN, SYN_REPORT);
    if (!check(state.snapshot().buttons == InputState::left, "W release should leave A held")) {
        return false;
    }

    const auto before = state.snapshot();
    event(state, mouse, EV_REL, REL_X, 100);
    event(state, mouse, EV_REL, REL_Y, -100);
    event(state, mouse, EV_KEY, BTN_LEFT, 1);
    if (!check(state.snapshot().aimX == before.aimX && state.snapshot().buttons == before.buttons,
               "mouse motion and fire changed before a complete report")) {
        return false;
    }
    event(state, mouse, EV_SYN, SYN_REPORT);
    const auto moved = state.snapshot();
    if (!check(moved.aimX > before.aimX && moved.aimY < before.aimY &&
               moved.buttons == (InputState::left | InputState::fire),
               "mouse motion and fire should compose with the keyboard")) {
        return false;
    }
    event(state, mouse, EV_REL, REL_X, 100'000);
    event(state, mouse, EV_REL, REL_Y, -100'000);
    event(state, mouse, EV_SYN, SYN_REPORT);
    if (!check(state.snapshot().aimX == 65535 && state.snapshot().aimY == 0,
               "aim should stay within the virtual arena")) {
        return false;
    }
    state.resetDevice(keyboard);
    if (!check(state.snapshot().buttons == InputState::fire, "unplugging the keyboard clears only movement")) {
        return false;
    }
    state.resetDevice(mouse);
    return check(state.snapshot().buttons == 0 && state.snapshot().aimX == 65535,
                 "unplugging the mouse clears fire and preserves the cursor");
}

bool droppedReport()
{
    EvdevState state;
    state.resetDevice(keyboard, InputState::right);
    state.resetDevice(mouse, InputState::fire);
    const auto before = state.snapshot();
    event(state, mouse, EV_REL, REL_X, 123);
    if (!check(event(state, mouse, EV_SYN, SYN_DROPPED) == FrameResult::dropped &&
               state.snapshot().buttons == InputState::right,
               "SYN_DROPPED should immediately neutralize the affected device")) {
        return false;
    }
    event(state, mouse, EV_REL, REL_Y, 123);
    event(state, mouse, EV_KEY, BTN_LEFT, 1);
    if (!check(event(state, mouse, EV_SYN, SYN_REPORT) == FrameResult::resync &&
               state.snapshot().aimX == before.aimX && state.snapshot().aimY == before.aimY &&
               state.snapshot().buttons == InputState::right,
               "discard through the recovery report without replaying lost relative motion")) {
        return false;
    }
    state.resetDevice(mouse, InputState::fire);
    event(state, mouse, EV_REL, REL_X, -1);
    event(state, mouse, EV_SYN, SYN_REPORT);
    return check(state.snapshot().aimX < before.aimX &&
                 state.snapshot().buttons == (InputState::right | InputState::fire),
                 "restore current buttons and accept fresh reports after resync");
}

bool quizControls()
{
    EvdevState state;
    event(state, keyboard, EV_KEY, KEY_2, 1);
    if (!check(state.takeQuizChoice() == 0, "answer should wait for a complete evdev report")) {
        return false;
    }
    event(state, keyboard, EV_SYN, SYN_REPORT);
    if (!check(state.takeQuizChoice() == 2 && state.takeQuizChoice() == 0 && state.snapshot().buttons == 0,
               "2 should submit one answer without changing movement")) {
        return false;
    }
    event(state, keyboard, EV_KEY, KEY_A, 1);
    event(state, keyboard, EV_SYN, SYN_REPORT);
    if (!check(state.takeQuizChoice() == 0 && state.snapshot().buttons == eos::InputState::left,
               "A should still move left without submitting an answer")) {
        return false;
    }
    event(state, keyboard, EV_KEY, KEY_KP3, 1);
    event(state, keyboard, EV_SYN, SYN_REPORT);
    if (!check(state.takeQuizChoice() == 3, "keypad 3 should submit choice 3")) {
        return false;
    }
    event(state, keyboard, EV_KEY, KEY_KP3, 2);
    event(state, keyboard, EV_SYN, SYN_REPORT);
    event(state, mouse, EV_REL, REL_X, eos::QuizLayout::optionX + 8 - eos::aimWidth / 2);
    event(state, mouse, EV_REL, REL_Y, eos::QuizLayout::optionY + 8 - eos::aimHeight / 2);
    event(state, mouse, EV_KEY, BTN_LEFT, 1);
    event(state, mouse, EV_SYN, SYN_REPORT);
    return check(state.takeQuizChoice() == 1 && state.takeQuizChoice() == 0,
                 "the mouse report should use its new cursor and ignore keyboard repeat");
}

}  // namespace

int main()
{
    return keyboardAndMouse() && droppedReport() && quizControls() ? 0 : 1;
}
