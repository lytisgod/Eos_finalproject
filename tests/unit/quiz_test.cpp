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
        !check(quiz.answer(1, first, 2, start + 21s) == QuizReward::attack && !quiz.prompt(),
               "first valid answer should close the question and give the reward") ||
        !check(!quiz.answer(0, first, 2, start + 21s) && quiz.scores()[1] == 1,
               "second answer should not score")) {
        return false;
    }
    quiz.update(start + 40s);
    if (!check(quiz.prompt() && quiz.prompt()->index == 1, "second question did not open")) {
        return false;
    }
    const auto second = quiz.prompt()->id;
    quiz.update(start + 60s);
    if (!check(quiz.prompt()->id == second, "overlapping prompt replaced an unanswered question") ||
        !check(quiz.answer(0, second, 2, start + 61s) == QuizReward::none && !quiz.prompt(),
               "a wrong answer should still resume the match")) {
        return false;
    }
    quiz.update(start + 80s);
    return check(quiz.prompt() && quiz.prompt()->index == 2, "third question did not open") &&
           check(quiz.update(start + 100s) && quiz.secondsLeft(start + 100s) == 0 && !quiz.prompt(),
                 "the time limit must stop an unanswered question") &&
           check(!quiz.answer(0, 3, 3, start + 100s), "answer was accepted after the time limit");
}

bool combatRewards()
{
    Simulation simulation;
    simulation.startRound();
    simulation.reward(0, QuizReward::attack);
    simulation.reward(1, QuizReward::shield);
    const std::array normal{inputAt({rightSpawnX, spawnY}), inputAt({leftSpawnX, spawnY})};
    auto firing = normal;
    firing[0].buttons = InputState::fire;
    simulation.step(firing);
    for (int tick = 0; tick < 60; ++tick) {
        simulation.step(normal);
    }
    if (!check(simulation.state().players[1].hp == maxHp && !simulation.state().players[1].shield,
               "shield must block even an upgraded projectile")) {
        return false;
    }
    simulation.reward(0, QuizReward::attack);
    simulation.step(firing);
    for (int tick = 0; tick < 60; ++tick) {
        simulation.step(normal);
    }
    simulation.finishByHp();
    return check(simulation.state().players[1].hp == 50, "next shot should deal twice the standard damage") &&
           check(simulation.state().status == RoundStatus::playerOneWon, "time limit should compare HP");
}

bool controlsAndWire()
{
    const auto target = inputAt({QuizLayout::optionX + 20.0, QuizLayout::optionY + QuizLayout::optionStride + 5.0});
    const auto datagram = protocol::encodeAnswer({8, 1, 3, 2, 5, 2});
    protocol::AnswerPacket decoded{};
    auto bad = datagram;
    bad[57] = 0;
    return check(quizOptionAt(target) == 2, "clicking the second row should select B") &&
           check(quizOptionAt(inputAt({0, 0})) == 0, "clicks outside the options must be ignored") &&
           check(protocol::decodeAnswer(datagram.data(), datagram.size(), decoded) && decoded.questionId == 5 &&
                 decoded.choice == 2, "ANSWER packet does not round trip") &&
           check(!protocol::decodeAnswer(bad.data(), bad.size(), decoded), "invalid choice was accepted");
}
}  // namespace

int main()
{
    return quizRules() && combatRewards() && controlsAndWire() ? 0 : 1;
}
