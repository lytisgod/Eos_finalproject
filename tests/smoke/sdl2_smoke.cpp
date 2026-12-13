#include <SDL.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <string_view>

namespace {

constexpr int width = 640;
constexpr int height = 360;

struct SdlLifetime {
    ~SdlLifetime() { SDL_Quit(); }
};

struct InputCheck {
    int x = width / 2;
    int y = height / 2;
    bool keyDown = false;
    bool keyUp = false;
    bool mouseMoved = false;
    bool buttonDown = false;
    bool buttonUp = false;

    bool passed() const { return keyDown && keyUp && mouseMoved && buttonDown && buttonUp; }
};

bool draw(SDL_Renderer* renderer, const InputCheck& input)
{
    const Uint8 red = input.passed() ? 80 : 245;
    const Uint8 blue = input.passed() ? 120 : 60;
    if (SDL_SetRenderDrawColor(renderer, 24, 34, 50, 255) != 0 ||
        SDL_RenderClear(renderer) != 0 ||
        SDL_SetRenderDrawColor(renderer, red, 220, blue, 255) != 0 ||
        SDL_RenderDrawLine(renderer, input.x - 12, input.y, input.x + 12, input.y) != 0 ||
        SDL_RenderDrawLine(renderer, input.x, input.y - 12, input.x, input.y + 12) != 0) {
        std::cerr << "SDL drawing failed: " << SDL_GetError() << '\n';
        return false;
    }
    SDL_RenderPresent(renderer);
    return true;
}

void recordInput(const SDL_Event& event, bool relative, InputCheck& input)
{
    switch (event.type) {
    case SDL_KEYDOWN:
        if (event.key.keysym.scancode == SDL_SCANCODE_W && event.key.repeat == 0) {
            input.keyDown = true;
        }
        break;
    case SDL_KEYUP:
        if (event.key.keysym.scancode == SDL_SCANCODE_W && input.keyDown) {
            input.keyUp = true;
        }
        break;
    case SDL_MOUSEMOTION:
        if (event.motion.xrel != 0 || event.motion.yrel != 0) {
            input.mouseMoved = true;
        }
        input.x = std::clamp(relative ? input.x + event.motion.xrel : event.motion.x, 0, width - 1);
        input.y = std::clamp(relative ? input.y + event.motion.yrel : event.motion.y, 0, height - 1);
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (event.button.button == SDL_BUTTON_LEFT) {
            input.buttonDown = true;
        }
        break;
    case SDL_MOUSEBUTTONUP:
        if (event.button.button == SDL_BUTTON_LEFT && input.buttonDown) {
            input.buttonUp = true;
        }
        break;
    }
}

int checkInput(SDL_Renderer* renderer, bool relative)
{
    InputCheck input;
    std::cout << "Press and release W, move the mouse, click the left button, then press Esc.\n"
              << std::flush;
    if (!draw(renderer, input)) {
        return 1;
    }

    for (;;) {
        SDL_Event event;
        if (SDL_WaitEvent(&event) == 0) {
            std::cerr << "SDL event wait failed: " << SDL_GetError() << '\n';
            return 1;
        }
        if (event.type == SDL_QUIT ||
            (event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_ESCAPE)) {
            break;
        }
        recordInput(event, relative, input);
        if (!draw(renderer, input)) {
            return 1;
        }
    }

    std::cout << std::boolalpha
              << "key_down=" << input.keyDown << '\n'
              << "key_up=" << input.keyUp << '\n'
              << "mouse_motion=" << input.mouseMoved << '\n'
              << "left_button_down=" << input.buttonDown << '\n'
              << "left_button_up=" << input.buttonUp << '\n'
              << "input_status=" << (input.passed() ? "PASS" : "INCOMPLETE") << '\n';
    return input.passed() ? 0 : 1;
}

}  // namespace

int main(int argc, char* argv[])
{
    const bool once = argc == 2 && std::string_view(argv[1]) == "--once";
    if (argc != 1 && !once) {
        std::cerr << "Usage: sdl2_smoke [--once]\n";
        return 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << "SDL initialization failed: " << SDL_GetError() << '\n';
        return 1;
    }
    const SdlLifetime sdl;
    const std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Phase 0 | W, move and click mouse, Esc",
                         SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
                         once ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN),
        SDL_DestroyWindow);
    if (!window) {
        std::cerr << "SDL window creation failed: " << SDL_GetError() << '\n';
        return 1;
    }

    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_ACCELERATED), SDL_DestroyRenderer);
    if (!renderer) {
        renderer.reset(SDL_CreateRenderer(window.get(), -1, SDL_RENDERER_SOFTWARE));
    }
    if (!renderer) {
        std::cerr << "SDL renderer creation failed: " << SDL_GetError() << '\n';
        return 1;
    }

    SDL_version version{};
    SDL_GetVersion(&version);
    SDL_RendererInfo rendererInfo{};
    const bool rendererIdentified = SDL_GetRendererInfo(renderer.get(), &rendererInfo) == 0;
    const char* driver = SDL_GetCurrentVideoDriver();
    std::cout << "sdl_runtime=" << static_cast<int>(version.major) << '.'
              << static_cast<int>(version.minor) << '.' << static_cast<int>(version.patch) << '\n'
              << "video_driver=" << (driver ? driver : "unknown") << '\n'
              << "renderer=" << (rendererIdentified && rendererInfo.name ? rendererInfo.name : "unknown")
              << '\n';

    if (once) {
        if (!draw(renderer.get(), InputCheck{})) {
            return 1;
        }
        std::cout << "render_status=PASS\n";
        return 0;
    }

    const bool relative = SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
    std::cout << "relative_mouse=" << (relative ? "ACTIVE" : "UNAVAILABLE") << '\n';
    if (!relative) {
        std::cerr << "SDL is using absolute mouse positions: " << SDL_GetError() << '\n';
    }
    return checkInput(renderer.get(), relative);
}
