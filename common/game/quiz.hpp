#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>

namespace eos::game {

struct QuizQuestion {
    std::u32string_view chapter;
    std::u32string_view prompt;
    std::array<std::u32string_view, 3> options;
    unsigned correct;
};

inline constexpr std::array<QuizQuestion, 10> quizQuestions{{
    {U"Ch.2 I/O", U"I/O Subsystem 的主要用途是什麼？",
     {U"提高 CPU 時脈", U"提供統一的 I/O 介面", U"增加記憶體容量"}, 2},
    {U"Ch.2 I/O", U"DMA 的主要功能是什麼？",
     {U"讓裝置直接存取記憶體", U"建立新 Process", U"管理 CPU 排程"}, 1},
    {U"Ch.3 Multitasking", U"Task 處於 Ready 狀態代表什麼？",
     {U"正在執行", U"已經結束", U"等待 CPU 執行"}, 3},
    {U"Ch.3 Multitasking", U"Task 等待資源時通常進入哪個狀態？",
     {U"Running", U"Blocked", U"Ready"}, 2},
    {U"Ch.4 Memory", U"動態記憶體通常從哪裡分配？",
     {U"Heap", U"CPU Register", U"ROM"}, 1},
    {U"Ch.4 Memory", U"分配的記憶體比需求大，造成浪費稱為？",
     {U"External Fragmentation", U"Deadlock", U"Internal Fragmentation"}, 3},
    {U"Ch.5 Communication & Synchronization", U"Binary Semaphore 可以有哪兩種值？",
     {U"0 和 1", U"1 和 2", U"0 和 2"}, 1},
    {U"Ch.5 Communication & Synchronization", U"Mutex 主要用來做什麼？",
     {U"增加 CPU 速度", U"保護共享資源", U"傳送網路封包"}, 2},
    {U"Ch.6 Interrupts", U"下列何者屬於同步例外（Synchronous Exception）？",
     {U"鍵盤輸入", U"網路封包到達", U"除以零"}, 3},
    {U"Ch.6 Interrupts", U"外部硬體中斷（Interrupt）屬於哪種類型？",
     {U"Asynchronous", U"Synchronous", U"Normal Function Call"}, 1},
}};

enum class QuizReward { none, attack, shield };

class QuizMatch {
public:
    using Clock = std::chrono::steady_clock;

    struct Prompt {
        std::uint64_t id;
        std::size_t index;
        Clock::time_point opened;
        Clock::time_point ready;
    };
    struct Result {
        unsigned player;
        unsigned correct;
        QuizReward reward;
        Clock::time_point showUntil;
    };

    void start(Clock::time_point now);
    bool update(Clock::time_point now);
    void finish();
    int secondsLeft(Clock::time_point now) const;
    bool acceptsAnswers(Clock::time_point now) const;
    const std::optional<Prompt>& prompt() const { return prompt_; }
    const std::optional<Result>& result() const { return result_; }
    const std::array<unsigned, 2>& scores() const { return scores_; }
    std::optional<QuizReward> answer(unsigned player, std::uint64_t id, unsigned choice, Clock::time_point now);

private:
    Clock::time_point nextQuestion_{};
    Clock::time_point end_{};
    std::uint64_t lastId_ = 0;
    std::size_t nextIndex_ = 0;
    std::array<unsigned, 2> scores_{};
    std::optional<Prompt> prompt_;
    std::optional<Result> result_;
    bool started_ = false;
    bool running_ = false;
};

}  // namespace eos::game
