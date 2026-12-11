#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <mxvk/mxvk.hpp>

#include <cstdio>
#include <exception>
#include <memory>

#ifdef _WIN32
#define LS_MXVK_EXPORT extern "C" __declspec(dllexport)
#else
#define LS_MXVK_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
    class DemoWindow final : public mxvk::VK_Window {
      public:
        bool open(const char *title, int width, int height) {
            present_mode_preference = PresentModePreference::Vsync;
            setEnableScreenshot(false);
            return initWindow(title, width, height, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE) && initVulkan(false);
        }

        bool running = true;

      private:
        void event(SDL_Event &input) override {
            const auto window_id = SDL_GetWindowID(getSDLWindow());
            const bool close_requested = input.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && input.window.windowID == window_id;
            const bool escape_pressed = input.type == SDL_EVENT_KEY_DOWN && input.key.windowID == window_id && input.key.key == SDLK_ESCAPE;
            if (input.type == SDL_EVENT_QUIT || close_requested || escape_pressed) {
                running = false;
                exit();
            }
        }

        // MXVK processes events and resizes before proc(), and renders once after it.
        void proc() override { exit(); }

        void render() override {
            if (running)
                VK_Window::render();
        }
    };

    std::unique_ptr<DemoWindow> active_window;

    void report_error(const char *message) { std::fprintf(stderr, "ls-mxvk: %s\n", message); }

    bool valid_channel(int channel) { return channel >= 0 && channel <= 255; }
} // namespace

LS_MXVK_EXPORT int mxvk_open(const char *title, int width, int height) {
    if (active_window || !title || width <= 0 || height <= 0) {
        report_error("open requires a title, positive dimensions, and no open MXVK window");
        return 0;
    }
    try {
        SDL_SetMainReady();
        auto window = std::make_unique<DemoWindow>();
        if (window->open(title, width, height)) {
            active_window = std::move(window);
            return 1;
        }
        report_error("could not initialize the MXVK window");
    } catch (const std::exception &error) {
        report_error(error.what());
    } catch (...) {
        report_error("unexpected error opening the MXVK window");
    }
    return 0;
}

LS_MXVK_EXPORT void mxvk_close(void) { active_window.reset(); }

LS_MXVK_EXPORT int mxvk_running(void) { return active_window && active_window->running; }

LS_MXVK_EXPORT int mxvk_clear_color(int red, int green, int blue, int alpha) {
    if (!mxvk_running()) {
        report_error("call mxvk_open before setting the clear color");
        return 0;
    }
    if (!valid_channel(red) || !valid_channel(green) || !valid_channel(blue) || !valid_channel(alpha)) {
        report_error("color components must be between 0 and 255");
        return 0;
    }
    active_window->setClearColor(red / 255.0f, green / 255.0f, blue / 255.0f, alpha / 255.0f);
    return 1;
}

LS_MXVK_EXPORT int mxvk_present(void) {
    if (!active_window) {
        report_error("call mxvk_open before presenting a frame");
        return -1;
    }
    if (!active_window->running)
        return 0;
    try {
        active_window->loop();
        return active_window->running;
    } catch (const std::exception &error) {
        report_error(error.what());
    } catch (...) {
        report_error("unexpected error presenting a frame");
    }
    active_window->running = false;
    return -1;
}
