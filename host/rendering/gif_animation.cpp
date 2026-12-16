#include "host/rendering/gif_animation.hpp"

#include <SDL_image.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace eos::host {

GifAnimation::GifAnimation(SDL_Renderer* renderer, const std::string& path, int maxWidth, int maxHeight)
{
    const std::unique_ptr<IMG_Animation, decltype(&IMG_FreeAnimation)> animation(
        IMG_LoadAnimation(path.c_str()), IMG_FreeAnimation);
    if (!animation) {
        throw std::runtime_error(path + ": " + IMG_GetError());
    }
    if (animation->count <= 0 || animation->w <= 0 || animation->h <= 0) {
        throw std::runtime_error(path + ": empty GIF animation");
    }

    const double scale = std::min({1.0, static_cast<double>(maxWidth) / animation->w,
                                 static_cast<double>(maxHeight) / animation->h});
    width_ = std::max(1, static_cast<int>(std::lround(animation->w * scale)));
    height_ = std::max(1, static_cast<int>(std::lround(animation->h * scale)));
    texture_.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                     width_, height_));
    if (!texture_ || SDL_SetTextureBlendMode(texture_.get(), SDL_BLENDMODE_BLEND) != 0) {
        throw std::runtime_error(path + ": " + SDL_GetError());
    }

    // Keep sized frames in CPU memory and upload only the frame currently on screen.
    frames_.reserve(animation->count);
    std::chrono::milliseconds end{};
    for (int i = 0; i < animation->count; ++i) {
        Surface pixels(SDL_ConvertSurfaceFormat(animation->frames[i], SDL_PIXELFORMAT_RGBA32, 0),
                       SDL_FreeSurface);
        if (!pixels) {
            throw std::runtime_error(path + ": " + SDL_GetError());
        }
        if (pixels->w != width_ || pixels->h != height_) {
            Surface scaled(SDL_CreateRGBSurfaceWithFormat(0, width_, height_, 32, SDL_PIXELFORMAT_RGBA32),
                           SDL_FreeSurface);
            if (!scaled || SDL_SetSurfaceBlendMode(pixels.get(), SDL_BLENDMODE_NONE) != 0 ||
                SDL_BlitScaled(pixels.get(), nullptr, scaled.get(), nullptr) != 0) {
                throw std::runtime_error(path + ": " + SDL_GetError());
            }
            pixels = std::move(scaled);
        }
        const int delay = animation->delays[i];
        end += std::chrono::milliseconds(delay > 0 ? delay : 100);
        frames_.push_back({std::move(pixels), end});
    }
}

bool GifAnimation::draw(SDL_Renderer* renderer, int centerX, int centerY, std::chrono::milliseconds elapsed)
{
    const auto position = elapsed % frames_.back().end;
    const auto frame = std::upper_bound(frames_.begin(), frames_.end(), position,
        [](auto time, const Frame& candidate) { return time < candidate.end; });
    const auto* pixels = frame->pixels.get();
    if (uploaded_ != pixels) {
        if (SDL_UpdateTexture(texture_.get(), nullptr, pixels->pixels, pixels->pitch) != 0) {
            return false;
        }
        uploaded_ = pixels;
    }
    const SDL_Rect destination{centerX - width_ / 2, centerY - height_ / 2, width_, height_};
    return SDL_RenderCopy(renderer, texture_.get(), nullptr, &destination) == 0;
}

}  // namespace eos::host
