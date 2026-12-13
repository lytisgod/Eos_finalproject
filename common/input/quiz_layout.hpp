#pragma once

#include "common/input/input_state.hpp"

namespace eos {

struct QuizLayout {
    static constexpr int x = 48;
    static constexpr int y = 18;
    static constexpr int width = 768;
    static constexpr int height = 380;
    static constexpr int optionX = x + 24;
    static constexpr int optionY = y + 138;
    static constexpr int optionWidth = width - 48;
    static constexpr int optionHeight = 52;
    static constexpr int optionStride = 60;
};

inline unsigned quizOptionAt(InputState input)
{
    const int x = (static_cast<int>(input.aimX) * aimWidth + 32767) / 65535;
    const int y = (static_cast<int>(input.aimY) * aimHeight + 32767) / 65535;
    if (x < QuizLayout::optionX || x >= QuizLayout::optionX + QuizLayout::optionWidth) {
        return 0;
    }
    for (unsigned choice = 1; choice <= 3; ++choice) {
        const int top = QuizLayout::optionY + QuizLayout::optionStride * static_cast<int>(choice - 1);
        if (y >= top && y < top + QuizLayout::optionHeight) {
            return choice;
        }
    }
    return 0;
}

}  // namespace eos
