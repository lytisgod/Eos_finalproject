#pragma once

#include <SDL.h>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace eos::host {

class GifAnimation {
public:
    GifAnimation(SDL_Renderer* renderer, const std::string& path, int maxWidth, int maxHeight);

    bool draw(SDL_Renderer* renderer, int centerX, int centerY, std::chrono::milliseconds elapsed);

private:
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
    struct Frame {
        Surface pixels;
        std::chrono::milliseconds end;
    };

    std::vector<Frame> frames_;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture_{nullptr, SDL_DestroyTexture};
    int width_ = 0;
    int height_ = 0;
    const SDL_Surface* uploaded_ = nullptr;
};

}  // namespace eos::host
