#include "host/rendering/arena_renderer.hpp"

#include <SDL_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

namespace eos::host {
namespace {

constexpr SDL_Color backdrop{12, 19, 31, 255};
constexpr SDL_Color arenaSurface{17, 29, 45, 255};
constexpr SDL_Color border{51, 74, 94, 255};
constexpr SDL_Color light{220, 235, 248, 255};
constexpr SDL_Color muted{145, 168, 185, 255};
constexpr std::array<SDL_Color, 2> playerColors{{{90, 222, 246, 255}, {255, 139, 111, 255}}};
constexpr int gunWidth = 44;
constexpr int gunHeight = 21;

using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

Surface loadImage(const std::string& path)
{
    Surface image(IMG_Load(path.c_str()), SDL_FreeSurface);
    if (!image) {
        throw std::runtime_error(path + ": " + IMG_GetError());
    }
    return image;
}

Texture makeTexture(SDL_Renderer* renderer, SDL_Surface* surface, const std::string& path)
{
    Texture texture(SDL_CreateTextureFromSurface(renderer, surface), SDL_DestroyTexture);
    if (!texture) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }
    return texture;
}

Texture loadBackground(SDL_Renderer* renderer, const std::string& path)
{
    const auto image = loadImage(path);
    // Crop to the arena's aspect ratio and keep only the pixels needed at its logical size.
    const int width = std::min(image->w, image->h * game::arenaWidth / game::arenaHeight);
    const int height = std::min(image->h, image->w * game::arenaHeight / game::arenaWidth);
    const SDL_Rect crop{(image->w - width) / 2, (image->h - height) / 2, width, height};
    Surface field(SDL_CreateRGBSurfaceWithFormat(0, game::arenaWidth, game::arenaHeight, 32, SDL_PIXELFORMAT_RGBA32),
                  SDL_FreeSurface);
    if (!field || SDL_SetSurfaceBlendMode(image.get(), SDL_BLENDMODE_NONE) != 0 ||
        SDL_BlitScaled(image.get(), &crop, field.get(), nullptr) != 0) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }
    auto texture = makeTexture(renderer, field.get(), path);
    if (SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_NONE) != 0 ||
        SDL_SetTextureColorMod(texture.get(), 140, 140, 140) != 0) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }
    return texture;
}

Texture loadGun(SDL_Renderer* renderer, const std::string& path)
{
    const auto image = loadImage(path);
    Surface pixels(SDL_ConvertSurfaceFormat(image.get(), SDL_PIXELFORMAT_RGBA32, 0), SDL_FreeSurface);
    if (!pixels) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }
    // Key out the JPEG's white background, including the space inside the grip.
    for (int y = 0; y < pixels->h; ++y) {
        auto* row = static_cast<Uint8*>(pixels->pixels) + y * pixels->pitch;
        for (int x = 0; x < pixels->w; ++x) {
            auto* pixel = row + x * 4;
            if (std::min({pixel[0], pixel[1], pixel[2]}) >= 235) {
                pixel[3] = 0;
            }
        }
    }
    Surface sprite(SDL_CreateRGBSurfaceWithFormat(0, gunWidth, gunHeight, 32, SDL_PIXELFORMAT_RGBA32),
                   SDL_FreeSurface);
    if (!sprite || SDL_SetSurfaceBlendMode(pixels.get(), SDL_BLENDMODE_NONE) != 0 ||
        SDL_BlitScaled(pixels.get(), nullptr, sprite.get(), nullptr) != 0) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }
    auto texture = makeTexture(renderer, sprite.get(), path);
    if (SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND) != 0) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }
    return texture;
}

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
    void image(SDL_Texture* texture, SDL_Rect box) { check(SDL_RenderCopy(renderer_, texture, nullptr, &box)); }
    void rotated(SDL_Texture* texture, SDL_Rect box, double angle, SDL_Point pivot, SDL_RendererFlip flip)
    {
        check(SDL_RenderCopyEx(renderer_, texture, nullptr, &box, angle, &pivot, flip));
    }
    void animation(GifAnimation& gif, int x, int y, std::chrono::milliseconds elapsed)
    {
        ok_ = ok_ && gif.draw(renderer_, x, y, elapsed);
    }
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
    void centered(std::string_view label, int y, int scale, int x = canvasWidth / 2)
    {
        const auto width = (static_cast<int>(label.size()) * 4 - 1) * scale;
        text(label, x - width / 2, y, scale);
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

void drawGun(Painter& painter, SDL_Texture* gun, int x, int y, game::Vec2 direction)
{
    constexpr int muzzleY = 6;
    constexpr double degreesPerRadian = 180.0 / 3.14159265358979323846;
    // The muzzle faces left in gum.jpg. Keep it on the firing axis when flipping the grip.
    const bool facesRight = direction.x > 0;
    const SDL_Point pivot{30, facesRight ? gunHeight - muzzleY : muzzleY};
    const double angle = std::atan2(-direction.y, -direction.x) * degreesPerRadian;
    painter.rotated(gun, {x - pivot.x, y - pivot.y, gunWidth, gunHeight}, angle, pivot,
                    facesRight ? SDL_FLIP_VERTICAL : SDL_FLIP_NONE);
}

void drawPlayer(Painter& painter, const game::Player& player, SDL_Color color,
                GifAnimation& gif, SDL_Texture* gun, std::chrono::milliseconds elapsed)
{
    const auto x = screenX(player.position.x);
    const auto y = screenY(player.position.y);
    painter.ink(color);
    if (player.hp > 0) {
        painter.animation(gif, x, y, elapsed);
        drawGun(painter, gun, x, y, player.direction);
    } else {
        painter.line(x - 9, y - 9, x + 9, y + 9);
        painter.line(x - 9, y + 9, x + 9, y - 9);
    }
}

void drawBattlefield(Painter& painter, const SDL_Rect& arena, const game::GameState& state,
                     SDL_Texture* background, SDL_Texture* gun, std::array<GifAnimation, 2>& players,
                     std::chrono::milliseconds elapsed)
{
    painter.clip(&arena);
    painter.image(background, arena);
    for (const auto& obstacle : game::obstacles) {
        const SDL_Rect box{arena.x + obstacle.x, arena.y + obstacle.y, obstacle.width, obstacle.height};
        painter.ink({18, 35, 49, 255});
        painter.fill(box);
        painter.ink({52, 79, 94, 255});
        painter.fill({box.x + 4, box.y + 4, box.w - 8, box.h - 8});
        painter.ink({127, 178, 191, 255});
        painter.outline(box);
        painter.line(box.x + 5, box.y + 5, box.x + box.w - 6, box.y + 5);
    }
    for (const auto& projectile : state.projectiles) {
        drawProjectile(painter, projectile);
    }
    for (std::size_t i = 0; i < state.players.size(); ++i) {
        drawPlayer(painter, state.players[i], playerColors[i], players[i], gun, elapsed);
    }
    painter.ink(playerColors[0]);
    drawCrosshair(painter, state.players[0].aim, 4, 11);
    painter.ink(playerColors[1]);
    drawCrosshair(painter, state.players[1].aim, 13, 19);
    painter.clip(nullptr);
}

void drawResult(Painter& painter, const SDL_Rect& arena, bool playerOneWon,
                GifAnimation& winner, GifAnimation& loser, std::chrono::milliseconds elapsed)
{
    painter.ink(border);
    painter.line(canvasWidth / 2, arena.y, canvasWidth / 2, arena.y + arena.h);
    for (std::size_t i = 0; i < playerColors.size(); ++i) {
        const bool won = (i == 0) == playerOneWon;
        const auto x = arena.x + arena.w / 4 + static_cast<int>(i) * arena.w / 2;
        const auto label = std::string(i == 0 ? "P1" : "P2") + (won ? " WINNER" : " LOSER");
        painter.ink(playerColors[i]);
        painter.centered(label, arena.y + 30, 3, x);
        painter.animation(won ? winner : loser, x, arena.y + arena.h / 2 + 20, elapsed);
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

ArenaRenderer::ArenaRenderer(SDL_Renderer* renderer, const std::string& assetDirectory)
    : renderer_(renderer),
      background_(loadBackground(renderer, assetDirectory + "arena_background.png")),
      gun_(loadGun(renderer, assetDirectory + "gum.jpg")),
      players_{{{renderer, assetDirectory + "pro_p1.gif", 64, 54},
                {renderer, assetDirectory + "pro_p2.gif", 96, 81}}},
      winner_(renderer, assetDirectory + "winner.gif", 282, 282),
      loser_(renderer, assetDirectory + "loser.gif", 282, 282)
{
}

bool ArenaRenderer::draw(const game::GameState& state, std::chrono::milliseconds time,
                         Opponent opponent, bool present, bool quizPaused)
{
    if (state.status != shownStatus_ || time < animationStart_) {
        shownStatus_ = state.status;
        animationStart_ = time;
    }
    const auto elapsed = time - animationStart_;
    Painter painter(renderer_);
    painter.ink(backdrop);
    painter.clear();

    const SDL_Rect arena{arenaX, arenaY, game::arenaWidth, game::arenaHeight};
    painter.ink(arenaSurface);
    painter.fill(arena);
    const bool hasWinner = state.status == game::RoundStatus::playerOneWon ||
                           state.status == game::RoundStatus::playerTwoWon;
    if (hasWinner) {
        drawResult(painter, arena, state.status == game::RoundStatus::playerOneWon, winner_, loser_, elapsed);
    } else {
        drawBattlefield(painter, arena, state, background_.get(), gun_.get(), players_, elapsed);
    }
    painter.ink(border);
    painter.outline(arena);
    drawHealth(painter, state, opponent);
    painter.ink(light);
    painter.centered(quizPaused ? "QUIZ PAUSED" : roundLabel(state.status), 30, 2);

    const bool needsInput = opponent == Opponent::remoteWaiting || opponent == Opponent::remoteStale;
    const auto restartHint = needsInput ? "WAITING FOR P2" : "ENTER TO RESTART";
    if (!hasWinner && state.status != game::RoundStatus::playing) {
        const SDL_Rect card{314, arenaY + arena.h / 2 - 42, 332, 84};
        painter.ink(backdrop);
        painter.fill(card);
        painter.ink(border);
        painter.outline(card);
        painter.ink(light);
        painter.centered(roundLabel(state.status), card.y + 17, 4);
        painter.ink(muted);
        const auto hint = !needsInput && state.status == game::RoundStatus::ready ? "ENTER TO START" : restartHint;
        painter.centered(hint, card.y + 55, 2);
    }
    painter.ink(muted);
    if (hasWinner) {
        painter.centered(std::string(restartHint) + "   ESC EXIT", 520, 2);
    } else {
        painter.centered(quizPaused ? "ESC EXIT" : "WASD MOVE   MOUSE AIM   LEFT CLICK FIRE   ESC EXIT", 520, 2);
    }

    if (!painter.ok()) {
        return false;
    }
    if (present) {
        SDL_RenderPresent(renderer_);
    }
    return true;
}

}  // namespace eos::host
