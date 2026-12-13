#include "host/rendering/arena_renderer.hpp"

#include <array>
#include <cmath>
#include <string>
#include <string_view>

namespace eos::host {
namespace {

constexpr SDL_Color backdrop{12, 19, 31, 255};
constexpr SDL_Color arenaSurface{17, 29, 45, 255};
constexpr SDL_Color grid{24, 40, 57, 255};
constexpr SDL_Color border{51, 74, 94, 255};
constexpr SDL_Color light{220, 235, 248, 255};
constexpr SDL_Color muted{145, 168, 185, 255};
constexpr std::array<SDL_Color, 2> playerColors{{{90, 222, 246, 255}, {255, 139, 111, 255}}};

// 3 by 5 pixel glyphs. Digits are followed by uppercase letters.
constexpr std::uint8_t glyphs[][5] = {
    {7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7}, {5,5,7,1,1},
    {7,4,7,1,7}, {7,4,7,5,7}, {7,1,2,2,2}, {7,5,7,5,7}, {7,5,7,1,7},
    {2,5,7,5,5}, {6,5,6,5,6}, {7,4,4,4,7}, {6,5,5,5,6}, {7,4,6,4,7},
    {7,4,6,4,4}, {7,4,5,5,7}, {5,5,7,5,5}, {7,2,2,2,7}, {1,1,1,5,7},
    {5,5,6,5,5}, {4,4,4,4,7}, {5,7,7,5,5}, {5,7,7,7,5}, {7,5,5,5,7},
    {7,5,7,4,4}, {7,5,5,7,1}, {6,5,6,5,5}, {7,4,7,1,7}, {7,2,2,2,2},
    {5,5,5,5,7}, {5,5,5,5,2}, {5,5,7,7,5}, {5,5,2,5,5}, {5,5,2,2,2},
    {7,1,2,4,7},
};

class Painter {
public:
    explicit Painter(SDL_Renderer* renderer) : renderer_(renderer) {}

    void ink(SDL_Color color)
    {
        check(SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a));
    }
    void clear() { check(SDL_RenderClear(renderer_)); }
    void clip(const SDL_Rect* region) { check(SDL_RenderSetClipRect(renderer_, region)); }
    void fill(SDL_Rect box) { check(SDL_RenderFillRect(renderer_, &box)); }
    void outline(SDL_Rect box) { check(SDL_RenderDrawRect(renderer_, &box)); }
    void line(int x, int y, int toX, int toY) { check(SDL_RenderDrawLine(renderer_, x, y, toX, toY)); }
    void disc(int x, int y, int radius)
    {
        for (int row = -radius; row <= radius; ++row) {
            const auto extent = static_cast<int>(std::sqrt(radius * radius - row * row));
            line(x - extent, y + row, x + extent, y + row);
        }
    }
    void text(std::string_view label, int x, int y, int scale)
    {
        for (const char character : label) {
            int index = -1;
            if (character >= '0' && character <= '9') {
                index = character - '0';
            } else if (character >= 'A' && character <= 'Z') {
                index = character - 'A' + 10;
            }
            if (index >= 0) {
                for (int row = 0; row < 5; ++row) {
                    for (int col = 0; col < 3; ++col) {
                        if (glyphs[index][row] & (4 >> col)) {
                            fill({x + col * scale, y + row * scale, scale, scale});
                        }
                    }
                }
            }
            x += 4 * scale;
        }
    }
    void centered(std::string_view label, int y, int scale)
    {
        const auto width = (static_cast<int>(label.size()) * 4 - 1) * scale;
        text(label, (canvasWidth - width) / 2, y, scale);
    }
    bool ok() const { return ok_; }

private:
    void check(int result) { ok_ = ok_ && result == 0; }

    SDL_Renderer* renderer_;
    bool ok_ = true;
};

int screenX(double position) { return arenaX + static_cast<int>(std::lround(position)); }
int screenY(double position) { return arenaY + static_cast<int>(std::lround(position)); }

void drawCrosshair(Painter& painter, game::Vec2 aim, int gap, int extent)
{
    const auto x = screenX(aim.x);
    const auto y = screenY(aim.y);
    painter.line(x - extent, y, x - gap, y);
    painter.line(x + gap, y, x + extent, y);
    painter.line(x, y - extent, x, y - gap);
    painter.line(x, y + gap, x, y + extent);
}

void drawProjectile(Painter& painter, const game::Projectile& projectile)
{
    const auto axis = projectile.longitudinalOffset();
    const auto center = projectile.position;
    const game::Vec2 tail{center.x - axis.x, center.y - axis.y};
    const game::Vec2 tip{center.x + axis.x, center.y + axis.y};
    const game::Vec2 normal{-axis.y / game::projectileHalfLength, axis.x / game::projectileHalfLength};
    constexpr auto radius = static_cast<int>(game::projectileRadius);
    painter.ink(playerColors[projectile.owner]);
    for (int row = -radius; row <= radius; ++row) {
        const auto dx = normal.x * row;
        const auto dy = normal.y * row;
        painter.line(screenX(tail.x + dx), screenY(tail.y + dy),
                     screenX(tip.x + dx), screenY(tip.y + dy));
    }
    painter.disc(screenX(tail.x), screenY(tail.y), radius);
    painter.disc(screenX(tip.x), screenY(tip.y), radius);
}

void drawPlayer(Painter& painter, const game::Player& player, SDL_Color color)
{
    const auto x = screenX(player.position.x);
    const auto y = screenY(player.position.y);
    painter.ink(color);
    if (player.hp > 0) {
        painter.line(x, y, screenX(player.position.x + player.direction.x * 29),
                    screenY(player.position.y + player.direction.y * 29));
        painter.disc(x, y, static_cast<int>(game::playerRadius));
        painter.ink(arenaSurface);
        painter.disc(x, y, 12);
        painter.ink(color);
        painter.disc(x, y, 5);
    } else {
        painter.line(x - 9, y - 9, x + 9, y + 9);
        painter.line(x - 9, y + 9, x + 9, y - 9);
    }
}

std::string_view opponentName(Opponent opponent)
{
    switch (opponent) {
    case Opponent::simulated: return "P2 SIM";
    case Opponent::remoteWaiting: return "P2 WAIT";
    case Opponent::remoteStale: return "P2 IDLE";
    case Opponent::remoteActive: return "P2 LIVE";
    }
    return "P2";
}

void drawHealth(Painter& painter, const game::GameState& state, Opponent opponent)
{
    constexpr int width = 256;
    for (std::size_t i = 0; i < state.players.size(); ++i) {
        const auto x = i == 0 ? arenaX : canvasWidth - arenaX - width;
        const auto hp = state.players[i].hp;
        const auto label = std::string(i == 0 ? "P1" : opponentName(opponent)) + "   " +
                           std::to_string(hp) + " HP";
        painter.ink(playerColors[i]);
        painter.text(label, x, 23, 2);
        painter.ink(border);
        painter.fill({x, 43, width, 9});
        painter.ink(playerColors[i]);
        painter.fill({x, 43, width * hp / game::maxHp, 9});
    }
}

}  // namespace

const char* roundLabel(game::RoundStatus status)
{
    switch (status) {
    case game::RoundStatus::ready: return "READY";
    case game::RoundStatus::playing: return "ROUND LIVE";
    case game::RoundStatus::playerOneWon: return "P1 WINS";
    case game::RoundStatus::playerTwoWon: return "P2 WINS";
    case game::RoundStatus::draw: return "DRAW";
    }
    return "";
}

bool drawArena(SDL_Renderer* renderer, const game::GameState& state, Opponent opponent, bool present, bool quizPaused)
{
    Painter painter(renderer);
    painter.ink(backdrop);
    painter.clear();

    const SDL_Rect arena{arenaX, arenaY, game::arenaWidth, game::arenaHeight};
    painter.ink(arenaSurface);
    painter.fill(arena);
    painter.clip(&arena);
    painter.ink(grid);
    for (int x = arenaX + 32; x < arenaX + arena.w; x += 32) {
        painter.line(x, arenaY, x, arenaY + arena.h);
    }
    for (int y = arenaY + 32; y < arenaY + arena.h; y += 32) {
        painter.line(arenaX, y, arenaX + arena.w, y);
    }
    painter.ink(border);
    painter.line(canvasWidth / 2, arenaY, canvasWidth / 2, arenaY + arena.h);
    for (const auto& projectile : state.projectiles) {
        drawProjectile(painter, projectile);
    }
    for (std::size_t i = 0; i < state.players.size(); ++i) {
        drawPlayer(painter, state.players[i], playerColors[i]);
    }
    painter.ink(playerColors[0]);
    drawCrosshair(painter, state.players[0].aim, 4, 11);
    painter.ink(playerColors[1]);
    drawCrosshair(painter, state.players[1].aim, 13, 19);
    painter.clip(nullptr);
    painter.ink(border);
    painter.outline(arena);
    drawHealth(painter, state, opponent);
    painter.ink(light);
    painter.centered(quizPaused ? "QUIZ PAUSED" : roundLabel(state.status), 30, 2);

    if (state.status != game::RoundStatus::playing) {
        const SDL_Rect card{314, arenaY + arena.h / 2 - 42, 332, 84};
        painter.ink(backdrop);
        painter.fill(card);
        painter.ink(border);
        painter.outline(card);
        painter.ink(light);
        painter.centered(roundLabel(state.status), card.y + 17, 4);
        painter.ink(muted);
        const bool needsInput = opponent == Opponent::remoteWaiting || opponent == Opponent::remoteStale;
        const auto hint = needsInput ? "WAITING FOR P2" :
                          state.status == game::RoundStatus::ready ? "ENTER TO START" : "ENTER TO RESTART";
        painter.centered(hint, card.y + 55, 2);
    }
    painter.ink(muted);
    painter.centered(quizPaused ? "ESC EXIT" : "WASD MOVE   MOUSE AIM   LEFT CLICK FIRE   ESC EXIT", 520, 2);

    if (!painter.ok()) {
        return false;
    }
    if (present) {
        SDL_RenderPresent(renderer);
    }
    return true;
}

}  // namespace eos::host
