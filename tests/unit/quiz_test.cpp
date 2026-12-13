#include "common/game/simulation.hpp"
#include "common/input/quiz_layout.hpp"
#include "common/protocol/input_packet.hpp"

#include <iostream>

namespace {
using namespace eos;
using namespace eos::game;
using namespace std::chrono_literals;

bool check(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << message << '\n';
    }
    return condition;
}

bool quizRules()
{
    const QuizMatch::Clock::time_point start{};
    QuizMatch quiz;
    quiz.start(start);
    quiz.update(start + 19999ms);
    if (!check(!quiz.prompt(), "quiz opened before twenty seconds")) {
        return false;
    }
    quiz.update(start + 20s);
    if (!check(quiz.prompt() && quiz.prompt()->index == 0, "question one did not open on schedule")) {
        return false;
    }
    const auto first = quiz.prompt()->id;
    if (!check(!quiz.answer(0, first, 2, start + 20s), "early answer passed the preparation window") ||
        !check(!quiz.answer(0, first + 1, 2, start + 21s), "wrong question ID was accepted") ||
        !check(!quiz.update(start + 121s) && quiz.prompt() && quiz.prompt()->id == first &&
                   quiz.secondsLeft(start + 121s) == 80,
               "an unanswered prompt must keep the clock frozen past the original deadline") ||
        !check(quiz.answer(1, first, 2, start + 121s) == QuizReward::attack && !quiz.prompt() &&
                   quiz.secondsLeft(start + 121s) == 80,
               "first valid answer should resume the clock and give the reward") ||
        !check(!quiz.answer(0, first, 2, start + 121s) && quiz.scores()[1] == 1,
               "second answer should not score")) {
        return false;
    }
    quiz.update(start + 140999ms);
    if (!check(!quiz.prompt(), "the next question opened before twenty seconds of gameplay")) {
        return false;
    }
    quiz.update(start + 141s);
    if (!check(quiz.prompt() && quiz.prompt()->index == 1 && quiz.secondsLeft(start + 141s) == 60,
               "second question did not open at forty seconds of gameplay") ||
        !check(quiz.answer(0, quiz.prompt()->id, 2, start + 149s) == QuizReward::none && !quiz.prompt(),
               "a wrong answer should still resume the match")) {
        return false;
    }
    quiz.update(start + 169s);
    if (!check(quiz.prompt() && quiz.prompt()->index == 2 && quiz.secondsLeft(start + 169s) == 40,
               "third question did not open at sixty seconds of gameplay") ||
        !check(quiz.answer(0, quiz.prompt()->id, 3, start + 170s) == QuizReward::attack,
               "the third question should accept an answer")) {
        return false;
    }
    quiz.update(start + 190s);
    return check(quiz.prompt() && quiz.prompt()->index == 3 && quiz.secondsLeft(start + 190s) == 20,
                 "fourth question did not open at eighty seconds of gameplay") &&
           check(quiz.answer(0, quiz.prompt()->id, 2, start + 191s) == QuizReward::shield,
                 "the fourth question should accept an answer") &&
           check(!quiz.update(start + 210999ms) && !quiz.prompt(), "the match ended early") &&
           check(quiz.update(start + 211s) && quiz.secondsLeft(start + 211s) == 0 && !quiz.prompt(),
                 "the match must end after 100 seconds of gameplay") &&
           check(!quiz.answer(0, 4, 2, start + 211s), "answer was accepted after the time limit");
}

bool combatRewards()
{
    Simulation simulation;
    simulation.startRound();
    simulation.applyQuizAnswer(0, QuizReward::attack);
    simulation.applyQuizAnswer(1, QuizReward::shield);
    const std::array normal{inputAt({rightSpawnX, spawnY}), inputAt({leftSpawnX, spawnY})};
    auto firing = normal;
    firing[0].buttons = InputState::fire;
    simulation.step(firing);
    for (int tick = 1; tick < 3 * ticksPerSecond; ++tick) {
        simulation.step(normal);
    }
    if (!check(simulation.state().players[1].hp == maxHp && !simulation.state().players[1].shield,
               "shield must block even an upgraded projectile")) {
        return false;
    }
    simulation.applyQuizAnswer(0, QuizReward::attack);
    simulation.step(firing);
    for (int tick = 0; tick < 60; ++tick) {
        simulation.step(normal);
    }
    simulation.finishByHp();
    return check(simulation.state().players[1].hp == 80, "the boosted shot should deal 20 HP") &&
           check(simulation.state().status == RoundStatus::playerOneWon, "time limit should compare HP");
}

bool wrongAnswerPenalty()
{
    Simulation simulation;
    simulation.startRound();
    const std::array normal{inputAt({rightSpawnX, spawnY}), inputAt({leftSpawnX, spawnY})};
    auto firing = normal;
    firing[0].buttons = InputState::fire;
    simulation.applyQuizAnswer(0, QuizReward::attack);
    simulation.step(firing);
    for (int tick = 0; tick < 60; ++tick) {
        simulation.step(normal);
    }
    simulation.applyQuizAnswer(1, QuizReward::shield);
    simulation.applyQuizAnswer(1, QuizReward::none);
    const auto& state = simulation.state();
    if (!check(state.players[0].hp == maxHp && state.players[1].hp == 70 && state.players[1].shield,
               "a wrong answer must take 10 HP from only the answering player, even with a shield")) {
        return false;
    }
    for (int answers = 0; answers < 7; ++answers) {
        simulation.applyQuizAnswer(1, QuizReward::none);
    }
    return check(state.players[1].hp == 0 && state.status == RoundStatus::playerOneWon,
                 "a lethal wrong answer should stop the round and clamp HP at zero");
}

bool controlsAndWire()
{
    const auto target = inputAt({QuizLayout::optionX + 20.0, QuizLayout::optionY + QuizLayout::optionStride + 5.0});
    const auto datagram = protocol::encodeAnswer({8, 1, 3, 2, 5, 2});
    protocol::AnswerPacket decoded{};
    auto bad = datagram;
    bad[57] = 0;
    return check(quizOptionAt(target) == 2, "clicking the second row should select 2") &&
           check(quizOptionAt(inputAt({0, 0})) == 0, "clicks outside the options must be ignored") &&
           check(protocol::decodeAnswer(datagram.data(), datagram.size(), decoded) && decoded.questionId == 5 &&
                 decoded.choice == 2, "ANSWER packet does not round trip") &&
           check(!protocol::decodeAnswer(bad.data(), bad.size(), decoded), "invalid choice was accepted");
}
}  // namespace

int main()
{
    return quizRules() && combatRewards() && wrongAnswerPenalty() && controlsAndWire() ? 0 : 1;
}
