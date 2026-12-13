#include "common/game/quiz.hpp"

#include <algorithm>

namespace eos::game {
using namespace std::chrono_literals;

void QuizMatch::start(Clock::time_point now)
{
    started_ = true;
    running_ = true;
    nextQuestion_ = now + 20s;
    end_ = now + 100s;
    scores_ = {};
    prompt_.reset();
    result_.reset();
}

bool QuizMatch::update(Clock::time_point now)
{
    if (!running_) {
        return false;
    }
    if (now >= end_) {
        finish();
        return true;
    }
    if (now >= nextQuestion_) {
        nextQuestion_ += 20s * ((now - nextQuestion_) / 20s + 1);
        if (!prompt_) {
            prompt_ = Prompt{++lastId_, nextIndex_, now + 350ms};
            nextIndex_ = (nextIndex_ + 1) % quizQuestions.size();
            result_.reset();
        }
    }
    return false;
}

void QuizMatch::finish()
{
    running_ = false;
    prompt_.reset();
}

int QuizMatch::secondsLeft(Clock::time_point now) const
{
    if (!started_) {
        return 100;
    }
    return static_cast<int>(std::max(0s, std::chrono::ceil<std::chrono::seconds>(end_ - now)).count());
}

bool QuizMatch::acceptsAnswers(Clock::time_point now) const
{
    return running_ && prompt_ && now >= prompt_->ready && now < end_;
}

std::optional<QuizReward> QuizMatch::answer(unsigned player, std::uint64_t id, unsigned choice, Clock::time_point now)
{
    if (player >= scores_.size() || choice < 1 || choice > 3 || !acceptsAnswers(now) || id != prompt_->id) {
        return std::nullopt;
    }
    const auto correct = quizQuestions[prompt_->index].correct;
    auto reward = QuizReward::none;
    if (choice == correct) {
        ++scores_[player];
        reward = prompt_->index % 2 == 0 ? QuizReward::attack : QuizReward::shield;
    }
    result_ = Result{player, correct, reward, now + 2s};
    prompt_.reset();
    return reward;
}

}  // namespace eos::game
