#include "common/game/simulation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace eos::game {
namespace {

constexpr double inputMaximum = 65535.0;
constexpr double movementPerTick = 222.0 / ticksPerSecond;
constexpr double projectileSpeedPerTick = 840.0 / ticksPerSecond;
constexpr int projectileLifetime = 90;
constexpr int shotInterval = 3 * ticksPerSecond / 2;
constexpr double noContact = std::numeric_limits<double>::infinity();

Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 operator*(Vec2 v, double factor) { return {v.x * factor, v.y * factor}; }
double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }

Vec2 normalized(Vec2 vector)
{
    const auto length = std::sqrt(dot(vector, vector));
    return length > 0 ? vector * (1.0 / length) : Vec2{};
}

std::array<Player, 2> startingPlayers()
{
    return {{
        {{leftSpawnX, spawnY}, {rightSpawnX, spawnY}, {1, 0}},
        {{rightSpawnX, spawnY}, {leftSpawnX, spawnY}, {-1, 0}},
    }};
}

int axis(std::uint8_t buttons, std::uint8_t positive, std::uint8_t negative)
{
    return (buttons & positive ? 1 : 0) - (buttons & negative ? 1 : 0);
}

double moveAlongAxis(double position, double destination, double across, bool horizontal)
{
    constexpr double contactTolerance = 1e-9;
    for (const auto& obstacle : obstacles) {
        const double nearSide = horizontal ? obstacle.x : obstacle.y;
        const double farSide = nearSide + (horizontal ? obstacle.width : obstacle.height);
        const double acrossStart = horizontal ? obstacle.y : obstacle.x;
        const double acrossEnd = acrossStart + (horizontal ? obstacle.height : obstacle.width);
        const double gap = across - std::clamp(across, acrossStart, acrossEnd);
        if (std::abs(gap) >= playerRadius - contactTolerance) {
            continue;
        }

        // At this perpendicular coordinate, the player's circle extends this far along the movement axis.
        const double reach = std::sqrt(playerRadius * playerRadius - gap * gap);
        const double nearContact = nearSide - reach;
        const double farContact = farSide + reach;
        if (position <= nearContact + contactTolerance) {
            destination = std::min(destination, nearContact);
        } else if (position >= farContact - contactTolerance) {
            destination = std::max(destination, farContact);
        }
    }
    return destination;
}

void moveAndAim(Player& player, InputState input)
{
    const Vec2 movement{static_cast<double>(axis(input.buttons, InputState::right, InputState::left)),
                        static_cast<double>(axis(input.buttons, InputState::down, InputState::up))};
    const auto destination = player.position + normalized(movement) * movementPerTick;
    const double boundedX = std::clamp(destination.x, playerRadius, arenaWidth - playerRadius);
    const double boundedY = std::clamp(destination.y, playerRadius, arenaHeight - playerRadius);
    // Resolve each axis separately so movement parallel to a blocked side can continue.
    player.position.x = moveAlongAxis(player.position.x, boundedX, player.position.y, true);
    player.position.y = moveAlongAxis(player.position.y, boundedY, player.position.x, false);
    player.aim = {input.aimX * (arenaWidth / inputMaximum), input.aimY * (arenaHeight / inputMaximum)};
    const auto direction = normalized(player.aim - player.position);
    if (dot(direction, direction) > 0) {
        player.direction = direction;
    }
}

double circleContact(Vec2 start, Vec2 travel, Vec2 center, double radius)
{
    const auto towardsCenter = center - start;
    const auto travelSquared = dot(travel, travel);
    const auto closest = dot(towardsCenter, travel) / travelSquared;
    const auto separation = towardsCenter - travel * closest;
    const auto reachSquared = radius * radius - dot(separation, separation);
    if (reachSquared < 0) {
        return noContact;
    }
    const auto reach = std::sqrt(reachSquared / travelSquared);
    const auto first = std::max(0.0, closest - reach);
    return first <= std::min(1.0, closest + reach) ? first : noContact;
}

bool clipAxis(double start, double travel, double low, double high, double& first, double& last)
{
    if (travel == 0) {
        return start >= low && start <= high;
    }
    const auto entry = (low - start) / travel;
    const auto exit = (high - start) / travel;
    first = std::max(first, std::min(entry, exit));
    last = std::min(last, std::max(entry, exit));
    return first <= last;
}

bool hitsObstacle(Vec2 start, Vec2 travel, const Obstacle& obstacle, double limit)
{
    const double left = obstacle.x;
    const double right = obstacle.x + obstacle.width;
    const double top = obstacle.y;
    const double bottom = obstacle.y + obstacle.height;
    constexpr double radius = projectileRadius;
    const auto crossesBox = [&](double xMin, double xMax, double yMin, double yMax) {
        double first = 0;
        double last = limit;
        return clipAxis(start.x, travel.x, xMin, xMax, first, last) &&
               clipAxis(start.y, travel.y, yMin, yMax, first, last);
    };
    if (!crossesBox(left - radius, right + radius, top - radius, bottom + radius)) {
        return false;
    }

    // Expanding the obstacle by the projectile radius gives two strips and four rounded corners.
    const std::array corners{Vec2{left, top}, Vec2{right, top}, Vec2{left, bottom}, Vec2{right, bottom}};
    return crossesBox(left - radius, right + radius, top, bottom) ||
           crossesBox(left, right, top - radius, bottom + radius) ||
           std::any_of(corners.begin(), corners.end(), [&](Vec2 corner) {
               return circleContact(start, travel, corner, radius) <= limit;
           });
}

}  // namespace

Vec2 Projectile::longitudinalOffset() const
{
    return velocity * (projectileHalfLength / projectileSpeedPerTick);
}

InputState inputAt(Vec2 target, std::uint8_t buttons)
{
    const auto x = std::lround(std::clamp(target.x / arenaWidth, 0.0, 1.0) * inputMaximum);
    const auto y = std::lround(std::clamp(target.y / arenaHeight, 0.0, 1.0) * inputMaximum);
    return {buttons, static_cast<std::uint16_t>(x), static_cast<std::uint16_t>(y)};
}

Simulation::Simulation()
{
    state_.players = startingPlayers();
    state_.projectiles.reserve(2 * (projectileLifetime / shotInterval + 1));
}

void Simulation::startRound()
{
    state_.players = startingPlayers();
    state_.projectiles.clear();
    state_.status = RoundStatus::playing;
    state_.roundTick = 0;
}

void Simulation::finishByHp()
{
    if (state_.status == RoundStatus::playing) {
        const auto p1 = state_.players[0].hp;
        const auto p2 = state_.players[1].hp;
        state_.status = p1 == p2 ? RoundStatus::draw :
                        p1 > p2 ? RoundStatus::playerOneWon : RoundStatus::playerTwoWon;
    }
}

void Simulation::applyQuizAnswer(std::size_t player, QuizReward reward)
{
    if (state_.status != RoundStatus::playing || player >= state_.players.size()) {
        return;
    }
    auto& answering = state_.players[player];
    switch (reward) {
    case QuizReward::attack:
        answering.attackBoost = true;
        break;
    case QuizReward::shield:
        answering.shield = true;
        break;
    case QuizReward::none:
        answering.hp = std::max(0, answering.hp - wrongAnswerDamage);
        if (answering.hp == 0) {
            finishByHp();
        }
        break;
    }
}

void Simulation::step(const std::array<InputState, 2>& input)
{
    if (state_.status != RoundStatus::playing) {
        return;
    }
    ++state_.roundTick;
    for (std::size_t i = 0; i < state_.players.size(); ++i) {
        auto& player = state_.players[i];
        moveAndAim(player, input[i]);
        if (player.cooldown > 0) {
            --player.cooldown;
        }
        if (player.cooldown == 0 && (input[i].buttons & InputState::fire)) {
            state_.projectiles.push_back(
                {player.position, player.direction * projectileSpeedPerTick, i, projectileLifetime,
                 player.attackBoost ? 2 * projectileDamage : projectileDamage});
            player.attackBoost = false;
            player.cooldown = shotInterval;
        }
    }

    std::array<int, 2> damageThisTick{};
    auto& projectiles = state_.projectiles;
    const auto expired = std::remove_if(projectiles.begin(), projectiles.end(), [&](Projectile& projectile) {
        const auto next = projectile.position + projectile.velocity;
        const auto offset = projectile.longitudinalOffset();
        const auto start = projectile.position - offset;
        const auto travel = next + offset - start;
        const auto target = 1 - projectile.owner;
        const auto playerContact = circleContact(start, travel, state_.players[target].position,
                                                 playerRadius + projectileRadius);
        // Cover prevents damage when the projectile reaches it at or before the player.
        const auto limit = std::min(1.0, playerContact);
        if (std::any_of(obstacles.begin(), obstacles.end(), [&](const Obstacle& obstacle) {
                return hitsObstacle(start, travel, obstacle, limit);
            })) {
            return true;
        }
        if (playerContact <= 1.0) {
            if (state_.players[target].shield) {
                state_.players[target].shield = false;
            } else {
                damageThisTick[target] += projectile.damage;
            }
            return true;
        }
        projectile.position = next;
        return --projectile.ticksLeft == 0 || next.x < 0 || next.y < 0 ||
               next.x > arenaWidth || next.y > arenaHeight;
    });
    projectiles.erase(expired, projectiles.end());

    for (std::size_t i = 0; i < state_.players.size(); ++i) {
        auto& player = state_.players[i];
        player.hp = std::max(0, player.hp - damageThisTick[i]);
    }
    const bool playerOneDown = state_.players[0].hp == 0;
    const bool playerTwoDown = state_.players[1].hp == 0;
    if (playerOneDown || playerTwoDown) {
        if (playerOneDown && playerTwoDown) {
            state_.status = RoundStatus::draw;
        } else {
            state_.status = playerOneDown ? RoundStatus::playerTwoWon : RoundStatus::playerOneWon;
        }
    }
}

}  // namespace eos::game
