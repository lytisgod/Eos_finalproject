#include "host/rendering/quiz_overlay.hpp"
#include "host/rendering/arena_renderer.hpp"
#include "host/rendering/quiz_glyphs.hpp"
#include "common/input/quiz_layout.hpp"

#include <algorithm>
#include <iterator>
#include <string>

namespace eos::host {
namespace {

constexpr int columns = 16;
constexpr SDL_Color pale{222, 239, 248, 255};
constexpr SDL_Color muted{170, 195, 212, 255};
constexpr SDL_Color cyan{90, 222, 246, 255};
constexpr SDL_Color coral{255, 139, 111, 255};
constexpr SDL_Color panel{15, 28, 44, 255};
constexpr SDL_Color card{25, 46, 64, 255};
constexpr SDL_Color border{65, 103, 130, 255};

std::u32string number(unsigned value)
{
    const auto text = std::to_string(value);
    return std::u32string(text.begin(), text.end());
}

const quiz_font::Glyph* findGlyph(char32_t code)
{
    using namespace quiz_font;
    const auto* found = std::lower_bound(std::begin(glyphs), std::end(glyphs), code,
                                         [](const auto& glyph, auto ch) { return glyph.code < ch; });
    return found != std::end(glyphs) && found->code == code ? found : nullptr;
}

int textAdvance(std::u32string_view label)
{
    int advance = 0;
    for (const auto ch : label) {
        if (const auto* glyph = findGlyph(ch)) {
            advance += glyph->advance;
        }
    }
    return advance;
}

SDL_Texture* createFont(SDL_Renderer* renderer)
{
    using namespace quiz_font;
    const auto rows = (std::size(glyphs) + columns - 1) / columns;
    const std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> surface(
        SDL_CreateRGBSurfaceWithFormat(0, width * columns, height * static_cast<int>(rows), 32,
                                       SDL_PIXELFORMAT_RGBA32), SDL_FreeSurface);
    if (!surface) {
        return nullptr;
    }
    SDL_FillRect(surface.get(), nullptr, 0);
    const auto white = SDL_MapRGBA(surface->format, 255, 255, 255, 255);
    auto* pixels = static_cast<std::uint32_t*>(surface->pixels);
    for (std::size_t index = 0; index < std::size(glyphs); ++index) {
        const auto base = index / columns * height * (surface->pitch / 4) + index % columns * width;
        for (int row = 0; row < height; ++row) {
            for (int x = 0; x < width; ++x) {
                if (glyphs[index].rows[row] & (1u << x)) {
                    pixels[base + row * (surface->pitch / 4) + x] = white;
                }
            }
        }
    }
    auto* texture = SDL_CreateTextureFromSurface(renderer, surface.get());
    if (texture && SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND) != 0) {
        SDL_DestroyTexture(texture);
        return nullptr;
    }
    return texture;
}

}  // namespace

QuizOverlay::QuizOverlay(SDL_Renderer* renderer)
    : renderer_(renderer), font_(createFont(renderer), SDL_DestroyTexture)
{
}

void QuizOverlay::text(std::u32string_view label, int x, int y, int maxWidth, SDL_Color color, int scale)
{
    using namespace quiz_font;
    ok_ = SDL_SetTextureColorMod(font_.get(), color.r, color.g, color.b) == 0 && ok_;
    const int left = x;
    for (const auto ch : label) {
        const auto* found = findGlyph(ch);
        if (!found) {
            ok_ = false;
            continue;
        }
        const auto advance = found->advance * scale;
        if (x > left && x + advance > left + maxWidth) {
            x = left;
            y += height * scale;
        }
        const auto index = static_cast<int>(found - std::begin(glyphs));
        const SDL_Rect source{index % columns * width, index / columns * height, width, height};
        const SDL_Rect destination{x, y, width * scale, height * scale};
        ok_ = SDL_RenderCopy(renderer_, font_.get(), &source, &destination) == 0 && ok_;
        x += advance;
    }
}

void QuizOverlay::fill(SDL_Rect rect, SDL_Color color)
{
    ok_ = SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a) == 0 && ok_;
    ok_ = SDL_RenderFillRect(renderer_, &rect) == 0 && ok_;
}

void QuizOverlay::outline(SDL_Rect rect, SDL_Color color)
{
    ok_ = SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a) == 0 && ok_;
    ok_ = SDL_RenderDrawRect(renderer_, &rect) == 0 && ok_;
}

void QuizOverlay::cursor(InputState input, SDL_Color color, int radius)
{
    const int x = arenaX + (static_cast<int>(input.aimX) * aimWidth + 32767) / 65535;
    const int y = arenaY + (static_cast<int>(input.aimY) * aimHeight + 32767) / 65535;
    outline({x - radius, y - radius, 2 * radius + 1, 2 * radius + 1}, color);
}

bool QuizOverlay::draw(const game::QuizMatch& quiz, const game::GameState& state, InputState p1, InputState p2,
                       game::QuizMatch::Clock::time_point now)
{
    using namespace game;
    ok_ = true;
    if (state.status == RoundStatus::playing) {
        text(U"剩餘 " + number(static_cast<unsigned>(quiz.secondsLeft(now))) + U" 秒", 404, 48, 168, pale);
    }
    const auto& scores = quiz.scores();
    text(U"答對 " + number(scores[0]), 49, 51, 105, cyan);
    text(U"答對 " + number(scores[1]), 656, 51, 105, coral);
    for (unsigned i = 0; i < state.players.size(); ++i) {
        const auto& player = state.players[i];
        const int x = i == 0 ? 173 : 778;
        if (player.attackBoost || player.shield) {
            const auto label = player.attackBoost && player.shield ? U"攻擊強化 護盾" :
                               player.attackBoost ? U"攻擊強化" : U"護盾";
            text(label, x, 51, 160, i == 0 ? cyan : coral);
        }
    }
    if (const auto& prompt = quiz.prompt()) {
        const SDL_Rect bounds{arenaX + QuizLayout::x, arenaY + QuizLayout::y,
                              QuizLayout::width, QuizLayout::height};
        fill(bounds, panel);
        outline(bounds, border);
        text(U"EOS 搶答", bounds.x + 24, bounds.y + 15, 220, cyan);
        if (!quiz.acceptsAnswers(now)) {
            constexpr std::u32string_view label = U"準備搶答";
            constexpr int scale = 3;
            const int x = bounds.x + (bounds.w - textAdvance(label) * scale) / 2;
            const int y = bounds.y + (bounds.h - quiz_font::height * scale) / 2;
            text(label, x, y, bounds.w, pale, scale);
            return ok_;
        }
        const auto& question = quizQuestions[prompt->index];
        text(question.chapter, bounds.x + 240, bounds.y + 15, 480, muted);
        text(number(static_cast<unsigned>(prompt->index + 1)) + U". " + std::u32string(question.prompt),
             bounds.x + 24, bounds.y + 65, QuizLayout::width - 48, pale);
        for (unsigned i = 0; i < question.options.size(); ++i) {
            const SDL_Rect option{arenaX + QuizLayout::optionX,
                                  arenaY + QuizLayout::optionY + QuizLayout::optionStride * static_cast<int>(i),
                                  QuizLayout::optionWidth, QuizLayout::optionHeight};
            fill(option, card);
            const bool hoverOne = quizOptionAt(p1) == i + 1;
            const bool hoverTwo = quizOptionAt(p2) == i + 1;
            outline(option, hoverOne ? cyan : hoverTwo ? coral : border);
            text(std::u32string(1, U'1' + i) + U". " + std::u32string(question.options[i]),
                 option.x + 16, option.y + 11, option.w - 32, pale);
        }
        text(U"1 2 3 作答或用滑鼠點選", bounds.x + 24, bounds.y + 328, 650, muted);
        cursor(p1, cyan, 8);
        cursor(p2, coral, 12);
    } else if (quiz.result() && now < quiz.result()->showUntil) {
        const auto& result = *quiz.result();
        const auto message = result.reward == QuizReward::attack ? U"答對 攻擊強化" :
                             result.reward == QuizReward::shield ? U"答對 獲得護盾" :
                             U"答錯 -" + number(wrongAnswerDamage) + U" HP";
        fill({300, 447, 360, 37}, panel);
        outline({300, 447, 360, 37}, border);
        text(std::u32string(result.player == 0 ? U"P1 " : U"P2 ") + message + U"  正解 " +
                 std::u32string(1, U'0' + result.correct),
             315, 451, 333, result.player == 0 ? cyan : coral);
    }
    return ok_;
}

}  // namespace eos::host
