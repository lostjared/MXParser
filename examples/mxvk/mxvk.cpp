#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <mxvk/mxvk.hpp>
#include <mxvk/mxvk_abstract_model.hpp>
#include <mxvk/mxvk_controller.hpp>
#ifdef MXVK_WITH_CV
#include <mxvk/mxvk_cv.hpp>
#endif
#ifdef MXVK_WITH_MIXER
#include <mxvk/mxvk_sound.hpp>
#endif
#ifdef MXVK_WITH_FFMPEG_CAPTURE
#include <mxwrite.hpp>
#endif
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifdef _WIN32
#define LS_MXVK_EXPORT extern "C" __declspec(dllexport)
#else
#define LS_MXVK_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
    struct Model {
        mxvk::VKAbstractModel model;
        mxvk::UniformBufferObject transform;
        bool queued = false;
    };

    class ModuleWindow final : public mxvk::VK_Window {
      public:
        ~ModuleWindow() override {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
            try {
                stop_recording();
            } catch (...) {
                std::fputs("ls-mxvk: could not finish recording during close\n", stderr);
            }
#endif
            if (getDevice() && !models.empty()) {
                vkDeviceWaitIdle(getDevice());
                for (auto &[id, entry] : models)
                    entry.model.cleanup(this);
            }
        }

        bool open(const char *title, int width, int height, bool offscreen, bool fullscreen, bool vsync) {
            present_mode_preference = vsync ? PresentModePreference::Vsync : PresentModePreference::LowLatency;
            setEnableScreenshot(false);
            if (offscreen) {
                runtime_mode = RuntimeMode::Headless;
                requested_headless_extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
                setFrameReadbackEnabled(true);
            } else {
                SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE;
                if (fullscreen)
                    flags |= SDL_WINDOW_FULLSCREEN;
                if (!initWindow(title, width, height, flags))
                    return false;
            }
            return initVulkan(false);
        }

        void remove_sprite(mxvk::VK_Sprite *sprite) {
            std::erase_if(sprites, [sprite](const auto &owned) { return owned.get() == sprite; });
        }

        void remove_sprite3d(mxvk::VK_Sprite3D *sprite) {
            std::erase_if(sprites3d, [sprite](const auto &owned) { return owned.get() == sprite; });
        }

        void clear_draw_queues() {
            for (auto &[id, sprite] : billboards)
                sprite->clearQueue();
            for (auto &[id, entry] : models)
                entry.queued = false;
        }

        void set_render_extent(int width, int height) {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
            if (recording())
                flushFrameReadbacks();
#endif
            setRenderExtent(width, height);
        }

        long long read_pixel(int x, int y) const {
            if (x < 0 || y < 0 || static_cast<uint32_t>(x) >= latest_frame_readback_width || static_cast<uint32_t>(y) >= latest_frame_readback_height)
                return -1;
            const size_t offset = (static_cast<size_t>(y) * latest_frame_readback_width + x) * 4;
            if (offset + 3 >= latest_frame_readback_rgba.size())
                return -1;
            const auto *rgba = latest_frame_readback_rgba.data() + offset;
            return (static_cast<long long>(rgba[0]) << 24) | (static_cast<long long>(rgba[1]) << 16) | (static_cast<long long>(rgba[2]) << 8) | rgba[3];
        }

        bool running = true;
        int last_key = 0;
        int last_button = 0;
        mxvk::VK_Controller controller;
        std::map<int, mxvk::VK_Sprite *> sprites2d;
        std::map<int, mxvk::VK_Sprite3D *> billboards;
        std::map<int, Model> models;
        glm::mat4 view{1.0f};
        float field_of_view = 60.0f;
        float near_clip = 0.1f;
        float far_clip = 1000.0f;
#ifdef MXVK_WITH_CV
        std::map<int, mxvk::VK_Capture> captures;
#endif
#ifdef MXVK_WITH_MIXER
        std::unique_ptr<mxvk::VK_Mixer> mixer;
#endif
#ifdef MXVK_WITH_FFMPEG_CAPTURE
        bool start_recording(const char *path, float fps, const char *codec, const char *encoder_options, bool manual) {
            if (writer || !ensureRenderResources())
                return false;
            flushFrameReadbacks();
            const auto extent = getRenderExtent();
            EncodeOptions options;
            if (codec && *codec)
                options.codec = codec;
            if (encoder_options)
                options.ffmpeg_options = encoder_options;
            options.block_when_full = true;
            auto recording = std::make_unique<Writer>();
            if (!recording->open(path, static_cast<int>(extent.width), static_cast<int>(extent.height), fps, options))
                return false;
            recording_extent = extent;
            recording_failed = false;
            manual_recording = manual;
            readback_before_recording = frame_readback_enabled;
            setFrameReadbackEnabled(true);
            writer = std::move(recording);
            return true;
        }

        bool stop_recording() {
            if (!writer)
                return false;
            try {
                flushFrameReadbacks();
            } catch (...) {
                recording_failed = true;
            }
            const bool success = !recording_failed && frame_selection.empty();
            auto recording = std::move(writer);
            frame_selection.clear();
            setFrameReadbackEnabled(readback_before_recording);
            recording->close();
            return success;
        }

        bool recording() const { return writer != nullptr; }
        bool recording_manually() const { return recording() && manual_recording; }
        bool record_present = false;
#endif

      private:
        void event(SDL_Event &input) override {
            const auto window_id = SDL_GetWindowID(getSDLWindow());
            if (input.type == SDL_EVENT_KEY_DOWN && input.key.windowID == window_id)
                last_key = static_cast<int>(input.key.key);
            if (input.type == SDL_EVENT_MOUSE_BUTTON_DOWN && input.button.windowID == window_id)
                last_button = input.button.button;
            if (input.type == SDL_EVENT_GAMEPAD_REMOVED)
                controller.connectEvent(input);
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

        void onSwapchainRecreated() override {
            for (auto &[id, entry] : models)
                entry.model.resize(this);
            // Windowed swapchain recreation resizes billboards inside MXVK.
            if (headless()) {
                for (auto &[id, sprite] : billboards)
                    sprite->resize(this);
            }
        }

        void onRecordCustomRendering(VkCommandBuffer cmd, uint32_t image) override {
            if (models.empty() && billboards.empty())
                return;
            const auto extent = getRenderExtent();
            auto projection = glm::perspectiveRH_ZO(glm::radians(field_of_view), static_cast<float>(extent.width) / extent.height, near_clip, far_clip);
            projection[1][1] *= -1.0f;
            for (auto &[id, entry] : models) {
                if (entry.queued) {
                    entry.transform.view = view;
                    entry.transform.proj = projection;
                    entry.model.updateUBO(image, entry.transform);
                    entry.model.render(cmd, image);
                }
            }
            for (auto &[id, sprite] : billboards) {
                sprite->updateCamera(image, view, projection);
                sprite->render(cmd, image);
            }
        }

#ifdef MXVK_WITH_FFMPEG_CAPTURE
        std::unique_ptr<Writer> writer;
        VkExtent2D recording_extent{};
        bool recording_failed = false;
        bool readback_before_recording = false;
        bool manual_recording = false;
        std::deque<bool> frame_selection;

        void onSwapchainAboutToRecreate() override {
            if (writer)
                flushFrameReadbacks();
        }

        void onFrameReadbackScheduled() override {
            // Readback can arrive on a later present, including for preview frames.
            if (recording_manually())
                frame_selection.push_back(record_present);
        }

        void onFrameReadback(std::vector<std::uint8_t> &pixels, uint32_t width, uint32_t height) override {
            if (!writer)
                return;
            if (manual_recording) {
                if (frame_selection.empty()) {
                    recording_failed = true;
                    return;
                }
                const bool selected = frame_selection.front();
                frame_selection.pop_front();
                if (!selected)
                    return;
            }
            if (recording_failed)
                return;
            if (width != recording_extent.width || height != recording_extent.height) {
                recording_failed = true;
                return;
            }
            const auto frame_count = writer->get_frame_count();
            writer->write(pixels.data());
            recording_failed = writer->get_frame_count() == frame_count;
        }
#endif
    };

    std::unique_ptr<ModuleWindow> active_window;
    int last_handle = 0;

    void report_error(const char *message) { std::fprintf(stderr, "ls-mxvk: %s\n", message); }

    bool valid_channel(int channel) { return channel >= 0 && channel <= 255; }

    SDL_Color color(int red, int green, int blue, int alpha) {
        if (!valid_channel(red) || !valid_channel(green) || !valid_channel(blue) || !valid_channel(alpha))
            throw std::invalid_argument("color components must be between 0 and 255");
        return {static_cast<Uint8>(red), static_cast<Uint8>(green), static_cast<Uint8>(blue), static_cast<Uint8>(alpha)};
    }

    const char *required_string(const char *value) {
        if (!value || !*value)
            throw std::invalid_argument("a nonempty string is required");
        return value;
    }

    const char *optional_string(const char *value) { return value ? value : ""; }

    int new_handle() {
        if (last_handle == std::numeric_limits<int>::max())
            throw std::runtime_error("resource handles exhausted");
        return ++last_handle;
    }

    template <typename Action, typename Result = int> Result checked(Action action, Result failure = 0) noexcept {
        try {
            return action();
        } catch (const std::exception &error) {
            report_error(error.what());
        } catch (...) {
            report_error("unexpected native error");
        }
        return failure;
    }

    template <typename Action, typename Result = int> Result with_window(Action action, Result failure = 0) noexcept {
        if (!active_window || !active_window->running)
            return failure;
        return checked([&] { return action(*active_window); }, failure);
    }

    template <typename Action> int with_sprite(int id, Action action) noexcept {
        return with_window([&](ModuleWindow &window) {
            const auto sprite = window.sprites2d.find(id);
            return sprite != window.sprites2d.end() ? action(*sprite->second) : 0;
        });
    }

    template <typename Action> int with_billboard(int id, Action action) noexcept {
        return with_window([&](ModuleWindow &window) {
            const auto sprite = window.billboards.find(id);
            return sprite != window.billboards.end() ? action(*sprite->second) : 0;
        });
    }

    template <typename Resources, typename Create> int add_sprite(Resources &resources, Create create) {
        const int id = new_handle();
        auto entry = resources.try_emplace(id, nullptr).first;
        try {
            entry->second = create();
        } catch (...) {
            resources.erase(entry);
            throw;
        }
        return id;
    }

    int hex_digit(char value) {
        if (value >= '0' && value <= '9')
            return value - '0';
        if (value >= 'a' && value <= 'f')
            return value - 'a' + 10;
        if (value >= 'A' && value <= 'F')
            return value - 'A' + 10;
        throw std::invalid_argument("RGBA upload requires hexadecimal digits");
    }

    int open_window(const char *title, int width, int height, bool offscreen, bool fullscreen, bool vsync) {
        if (active_window || !title || width <= 0 || height <= 0) {
            report_error("open requires a title, positive dimensions, and no open MXVK window");
            return 0;
        }
        return checked([&] {
            SDL_SetMainReady();
            auto window = std::make_unique<ModuleWindow>();
            if (!window->open(title, width, height, offscreen, fullscreen, vsync)) {
                report_error("could not initialize MXVK");
                return 0;
            }
            active_window = std::move(window);
            return 1;
        });
    }
} // namespace

LS_MXVK_EXPORT int mxvk_open(const char *title, int width, int height) {
    return open_window(title, width, height, false, false, true);
}

LS_MXVK_EXPORT int mxvk_open_window(const char *title, int width, int height, int fullscreen, int vsync) {
    return open_window(title, width, height, false, fullscreen != 0, vsync != 0);
}

LS_MXVK_EXPORT int mxvk_open_headless(int width, int height) { return open_window("ls-c", width, height, true, false, false); }

LS_MXVK_EXPORT void mxvk_close(void) { active_window.reset(); }

LS_MXVK_EXPORT int mxvk_running(void) { return active_window && active_window->running; }

LS_MXVK_EXPORT int mxvk_clear_color(int red, int green, int blue, int alpha) {
    if (!mxvk_running()) {
        report_error("call mxvk_open before setting the clear color");
        return 0;
    }
    return checked([&] {
        const auto rgba = color(red, green, blue, alpha);
        active_window->setClearColor(rgba.r / 255.0f, rgba.g / 255.0f, rgba.b / 255.0f, rgba.a / 255.0f);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_present(void) {
    if (!active_window) {
        report_error("call mxvk_open before presenting a frame");
        return -1;
    }
    if (!active_window->running)
        return 0;
    const int status = checked([] {
        active_window->loop();
        active_window->clear_draw_queues();
        return static_cast<int>(active_window->running);
    }, -1);
    if (status < 0)
        active_window->running = false;
    return status;
}

LS_MXVK_EXPORT int mxvk_headless(void) { return active_window && active_window->headless(); }

LS_MXVK_EXPORT int mxvk_width(void) {
    return with_window([](ModuleWindow &window) { return static_cast<int>(window.getRenderExtent().width); });
}

LS_MXVK_EXPORT int mxvk_height(void) {
    return with_window([](ModuleWindow &window) { return static_cast<int>(window.getRenderExtent().height); });
}

LS_MXVK_EXPORT int mxvk_render_size(int width, int height) {
    return with_window([&](ModuleWindow &window) {
        if (width < 0 || height < 0 || ((width == 0) != (height == 0)) || (window.headless() && width == 0))
            return 0;
        window.set_render_extent(width, height);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_window_title(const char *title) {
    return with_window([&](ModuleWindow &window) { return window.getSDLWindow() && SDL_SetWindowTitle(window.getSDLWindow(), required_string(title)); });
}

LS_MXVK_EXPORT int mxvk_window_resizable(int enabled) {
    return with_window([&](ModuleWindow &window) { return window.getSDLWindow() && SDL_SetWindowResizable(window.getSDLWindow(), enabled != 0); });
}

LS_MXVK_EXPORT int mxvk_window_fullscreen(int enabled) {
    return with_window([&](ModuleWindow &window) { return window.getSDLWindow() && SDL_SetWindowFullscreen(window.getSDLWindow(), enabled != 0); });
}

LS_MXVK_EXPORT int mxvk_cursor(int visible) {
    return with_window([&](ModuleWindow &window) {
        if (!window.getSDLWindow())
            return 0;
        window.showCursor(visible != 0);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_key(void) {
    return with_window([](ModuleWindow &window) { return std::exchange(window.last_key, 0); });
}

LS_MXVK_EXPORT int mxvk_key_down(int key) {
    if (!active_window || !active_window->getSDLWindow())
        return 0;
    int count = 0;
    const auto *keys = SDL_GetKeyboardState(&count);
    const auto index = SDL_GetScancodeFromKey(static_cast<SDL_Keycode>(key), nullptr);
    return index > SDL_SCANCODE_UNKNOWN && index < count && keys[index];
}

LS_MXVK_EXPORT int mxvk_mouse_button(void) {
    return with_window([](ModuleWindow &window) { return std::exchange(window.last_button, 0); });
}

LS_MXVK_EXPORT float mxvk_mouse_x(void) {
    float x = 0;
    if (active_window && active_window->getSDLWindow())
        SDL_GetMouseState(&x, nullptr);
    return x;
}

LS_MXVK_EXPORT float mxvk_mouse_y(void) {
    float y = 0;
    if (active_window && active_window->getSDLWindow())
        SDL_GetMouseState(nullptr, &y);
    return y;
}

LS_MXVK_EXPORT unsigned long long mxvk_ticks(void) { return SDL_GetTicks(); }

LS_MXVK_EXPORT void mxvk_delay(unsigned int milliseconds) { SDL_Delay(milliseconds); }

LS_MXVK_EXPORT int mxvk_gamepads(void) {
    return with_window([](ModuleWindow &window) { return window.headless() ? 0 : mxvk::VK_Controller::joysticks(); });
}

LS_MXVK_EXPORT int mxvk_gamepad_open(int index) {
    return with_window([&](ModuleWindow &window) { return !window.headless() && index >= 0 && window.controller.open(index); });
}

LS_MXVK_EXPORT int mxvk_gamepad_button(int button) {
    return with_window([&](ModuleWindow &window) {
        return button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT && window.controller.getButton(static_cast<SDL_GamepadButton>(button));
    });
}

LS_MXVK_EXPORT int mxvk_gamepad_axis(int axis) {
    return with_window([&](ModuleWindow &window) {
        return axis >= 0 && axis < SDL_GAMEPAD_AXIS_COUNT ? window.controller.getAxis(static_cast<SDL_GamepadAxis>(axis)) : 0;
    });
}

LS_MXVK_EXPORT void mxvk_gamepad_close(void) {
    if (active_window)
        active_window->controller.close();
}

LS_MXVK_EXPORT int mxvk_snapshot(const char *path) {
    return with_window([&](ModuleWindow &window) {
        window.saveSnapshot(required_string(path));
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_readback(int enabled) {
    return with_window([&](ModuleWindow &window) {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
        if (window.recording())
            return 0;
#endif
        window.setFrameReadbackEnabled(enabled != 0);
        return 1;
    });
}

LS_MXVK_EXPORT long long mxvk_pixel(int x, int y) { return active_window ? active_window->read_pixel(x, y) : -1; }

LS_MXVK_EXPORT int mxvk_font(const char *path, int size) {
    return with_window([&](ModuleWindow &window) {
        window.setFont(required_string(path), size);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_preview_font(const char *path, int size) {
    return with_window([&](ModuleWindow &window) {
        window.setPreviewFont(required_string(path), size);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_text(const char *text, int x, int y, int red, int green, int blue, int alpha) {
    return with_window([&](ModuleWindow &window) {
        window.printText(optional_string(text), x, y, color(red, green, blue, alpha));
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_preview_text(const char *text, int x, int y, int red, int green, int blue, int alpha) {
    return with_window([&](ModuleWindow &window) {
        if (window.headless())
            return 0;
        window.printPreviewText(optional_string(text), x, y, color(red, green, blue, alpha));
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_text_width(const char *text) {
    return with_window([&](ModuleWindow &window) {
        int width = 0, height = 0;
        return window.getTextDimensions(optional_string(text), width, height) ? width : 0;
    });
}

LS_MXVK_EXPORT int mxvk_text_height(const char *text) {
    return with_window([&](ModuleWindow &window) {
        int width = 0, height = 0;
        return window.getTextDimensions(optional_string(text), width, height) ? height : 0;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_load(const char *path, const char *vertex_shader, const char *fragment_shader) {
    return with_window([&](ModuleWindow &window) {
        return add_sprite(window.sprites2d, [&] { return window.createSprite(required_string(path), optional_string(vertex_shader), optional_string(fragment_shader)); });
    });
}

LS_MXVK_EXPORT int mxvk_sprite_create(int width, int height, const char *vertex_shader, const char *fragment_shader) {
    return with_window([&](ModuleWindow &window) {
        if (width <= 0 || height <= 0)
            return 0;
        return add_sprite(window.sprites2d, [&] { return window.createSprite(width, height, optional_string(vertex_shader), optional_string(fragment_shader)); });
    });
}

LS_MXVK_EXPORT int mxvk_sprite_destroy(int sprite) {
    return with_window([&](ModuleWindow &window) {
        const auto entry = window.sprites2d.find(sprite);
        if (entry == window.sprites2d.end())
            return 0;
        window.remove_sprite(entry->second);
        window.sprites2d.erase(entry);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_width(int sprite) { return with_sprite(sprite, [](auto &image) { return image.getWidth(); }); }
LS_MXVK_EXPORT int mxvk_sprite_height(int sprite) { return with_sprite(sprite, [](auto &image) { return image.getHeight(); }); }

LS_MXVK_EXPORT int mxvk_sprite_draw(int sprite, int x, int y, int width, int height) {
    return with_sprite(sprite, [&](auto &image) {
        if (width <= 0 || height <= 0)
            return 0;
        image.drawSpriteRect(x, y, width, height);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_rotate(int sprite, int x, int y, float scale_x, float scale_y, float radians) {
    return with_sprite(sprite, [&](auto &image) {
        const double width = image.getWidth() * scale_x;
        const double height = image.getHeight() * scale_y;
        const double limit = std::numeric_limits<int>::max();
        if (!(width >= 1 && width <= limit && height >= 1 && height <= limit) || !std::isfinite(radians))
            return 0;
        image.drawSprite(x, y, scale_x, scale_y, radians);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_fill(int sprite, int red, int green, int blue, int alpha) {
    return with_sprite(sprite, [&](auto &image) {
        const auto rgba = color(red, green, blue, alpha);
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        Surface surface(SDL_CreateSurface(image.getWidth(), image.getHeight(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
        if (!surface || !SDL_FillSurfaceRect(surface.get(), nullptr, SDL_MapSurfaceRGBA(surface.get(), rgba.r, rgba.g, rgba.b, rgba.a)))
            throw std::runtime_error(SDL_GetError());
        image.updateTexture(surface.get());
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_upload_hex(int sprite, int width, int height, const char *rgba) {
    return with_sprite(sprite, [&](auto &image) {
        if (width <= 0 || height <= 0 || width > std::numeric_limits<int>::max() / 4)
            return 0;
        const std::string_view encoded(optional_string(rgba));
        const size_t row_size = static_cast<size_t>(width) * 8;
        if (encoded.size() % row_size != 0 || encoded.size() / row_size != static_cast<size_t>(height))
            return 0;
        std::vector<unsigned char> bytes(encoded.size() / 2);
        for (size_t i = 0; i < bytes.size(); ++i)
            bytes[i] = static_cast<unsigned char>(hex_digit(encoded[i * 2]) * 16 + hex_digit(encoded[i * 2 + 1]));
        image.updateTexture(bytes.data(), width, height);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_filter(int sprite, int linear) {
    return with_sprite(sprite, [&](auto &image) {
        vkDeviceWaitIdle(active_window->getDevice());
        image.setTextureFilter(linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_params(int sprite, float p1, float p2, float p3, float p4) {
    return with_sprite(sprite, [&](auto &image) {
        image.setShaderParams(p1, p2, p3, p4);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite_effects(int sprite, int enabled) {
    return with_sprite(sprite, [&](auto &image) {
        image.setEffectsEnabled(enabled != 0);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_post_shader(const char *fragment_shader) {
    return with_window([&](ModuleWindow &window) {
        window.attachPostProcessingShader(required_string(fragment_shader));
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_post_params(float p1, float p2, float p3, float p4) {
    return with_window([&](ModuleWindow &window) {
        window.setPostProcessingShaderParams(p1, p2, p3, p4);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_post_time(int enabled) {
    return with_window([&](ModuleWindow &window) {
        window.setPostProcessingShaderTimeEnabled(enabled != 0);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_post_clear(void) {
    return with_window([](ModuleWindow &window) {
        window.detachPostProcessingShader();
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_camera(float x, float y, float z, float target_x, float target_y, float target_z, float fov, float near_clip, float far_clip) {
    return with_window([&](ModuleWindow &window) {
        const glm::vec3 eye(x, y, z);
        const glm::vec3 direction = glm::vec3(target_x, target_y, target_z) - eye;
        const glm::vec3 right = glm::cross(direction, glm::vec3(0, 1, 0));
        const float length = glm::dot(right, right);
        if (!std::isfinite(length) || length <= 0 || !std::isfinite(y) || !std::isfinite(direction.y) || !(fov > 0 && fov < 180 && near_clip > 0 && far_clip > near_clip && std::isfinite(far_clip)))
            return 0;
        window.view = glm::lookAtRH(eye, eye + direction, glm::vec3(0, 1, 0));
        window.field_of_view = fov;
        window.near_clip = near_clip;
        window.far_clip = far_clip;
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite3d_load(const char *path, const char *vertex_shader, const char *fragment_shader) {
    return with_window([&](ModuleWindow &window) {
        return add_sprite(window.billboards, [&] { return window.createSprite3D(required_string(path), optional_string(vertex_shader), optional_string(fragment_shader)); });
    });
}

LS_MXVK_EXPORT int mxvk_sprite3d_draw(int sprite, float x, float y, float z, float width, float height, float radians, int red, int green, int blue, int alpha) {
    return with_billboard(sprite, [&](auto &image) {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(width) || !std::isfinite(height) || !std::isfinite(radians) || width <= 0 || height <= 0)
            return 0;
        const auto rgba = color(red, green, blue, alpha);
        image.drawSprite({x, y, z}, {width, height}, glm::vec4(rgba.r, rgba.g, rgba.b, rgba.a) / 255.0f, radians);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite3d_depth(int sprite, int test, int write) {
    return with_billboard(sprite, [&](auto &image) {
        vkDeviceWaitIdle(active_window->getDevice());
        image.setDepthTestEnabled(test != 0);
        image.setDepthWriteEnabled(write != 0);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_sprite3d_destroy(int sprite) {
    return with_window([&](ModuleWindow &window) {
        const auto entry = window.billboards.find(sprite);
        if (entry == window.billboards.end())
            return 0;
        vkDeviceWaitIdle(window.getDevice());
        window.remove_sprite3d(entry->second);
        window.billboards.erase(entry);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_model_load(const char *path, const char *vertex_shader, const char *fragment_shader, const char *texture_manifest, const char *texture_base) {
    return with_window([&](ModuleWindow &window) {
        required_string(path);
        required_string(vertex_shader);
        required_string(fragment_shader);
        const int id = new_handle();
        auto entry = window.models.try_emplace(id).first;
        auto &model = entry->second.model;
        try {
            model.load(&window, path, optional_string(texture_manifest), optional_string(texture_base));
            model.setShaders(&window, vertex_shader, fragment_shader);
        } catch (...) {
            vkDeviceWaitIdle(window.getDevice());
            model.cleanup(&window);
            window.models.erase(entry);
            throw;
        }
        return id;
    });
}

LS_MXVK_EXPORT int mxvk_model_draw(int model, float x, float y, float z, float rotate_x, float rotate_y, float rotate_z, float scale) {
    return with_window([&](ModuleWindow &window) {
        const auto entry = window.models.find(model);
        if (entry == window.models.end() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(rotate_x) || !std::isfinite(rotate_y) || !std::isfinite(rotate_z) || !std::isfinite(scale) || scale <= 0)
            return 0;
        auto transform = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
        transform = glm::rotate(transform, rotate_x, glm::vec3(1, 0, 0));
        transform = glm::rotate(transform, rotate_y, glm::vec3(0, 1, 0));
        transform = glm::rotate(transform, rotate_z, glm::vec3(0, 0, 1));
        entry->second.transform.model = glm::scale(transform, glm::vec3(scale));
        entry->second.queued = true;
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_model_destroy(int model) {
    return with_window([&](ModuleWindow &window) {
        const auto entry = window.models.find(model);
        if (entry == window.models.end())
            return 0;
        vkDeviceWaitIdle(window.getDevice());
        entry->second.model.cleanup(&window);
        window.models.erase(entry);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_has_cuda(void) {
#ifdef MXVK_CUDA
    return 1;
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_has_capture(void) {
#ifdef MXVK_WITH_CV
    return 1;
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_has_audio(void) {
#ifdef MXVK_WITH_MIXER
    return 1;
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_has_recording(void) {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
    return 1;
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_record_start_options([[maybe_unused]] const char *path, [[maybe_unused]] float fps, [[maybe_unused]] const char *codec,
                                           [[maybe_unused]] const char *encoder_options, [[maybe_unused]] int manual) {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
    return with_window([&](ModuleWindow &window) {
        return std::isfinite(fps) && fps >= 0.001f && fps < std::numeric_limits<int>::max() / 1000.0 &&
               window.start_recording(required_string(path), fps, codec, encoder_options, manual != 0);
    });
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_record_start(const char *path, float fps, const char *codec) {
    return mxvk_record_start_options(path, fps, codec, "", 0);
}

LS_MXVK_EXPORT int mxvk_record_present(void) {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
    if (!active_window || !active_window->recording_manually())
        return -1;
    active_window->record_present = true;
    const int result = mxvk_present();
    active_window->record_present = false;
    return result;
#else
    return -1;
#endif
}

LS_MXVK_EXPORT int mxvk_record_stop(void) {
#ifdef MXVK_WITH_FFMPEG_CAPTURE
    return active_window ? checked([] { return active_window->stop_recording(); }) : 0;
#else
    return 0;
#endif
}

namespace {
#ifdef MXVK_WITH_CV
    template <typename Open> int capture_open(Open open) {
        return with_window([&](ModuleWindow &window) {
            const int id = new_handle();
            auto entry = window.captures.try_emplace(id).first;
            try {
                if (open(entry->second))
                    return id;
            } catch (...) {
                window.captures.erase(entry);
                throw;
            }
            window.captures.erase(entry);
            return 0;
        });
    }
#endif
}

LS_MXVK_EXPORT int mxvk_capture_file([[maybe_unused]] const char *path) {
#ifdef MXVK_WITH_CV
    return capture_open([&](auto &capture) { return capture.open(required_string(path)); });
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_capture_camera([[maybe_unused]] int device) {
#ifdef MXVK_WITH_CV
    return device >= 0 ? capture_open([&](auto &capture) { return capture.open(device); }) : 0;
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_capture_read([[maybe_unused]] int capture, [[maybe_unused]] int sprite, [[maybe_unused]] int flip_y) {
#ifdef MXVK_WITH_CV
    return with_sprite(sprite, [&](auto &image) {
        const auto entry = active_window->captures.find(capture);
        return entry != active_window->captures.end() && entry->second.readToSprite(image, flip_y != 0);
    });
#else
    return 0;
#endif
}

LS_MXVK_EXPORT double mxvk_capture_get([[maybe_unused]] int capture, [[maybe_unused]] int property) {
#ifdef MXVK_WITH_CV
    return with_window([&](ModuleWindow &window) {
        const auto entry = window.captures.find(capture);
        return entry != window.captures.end() && property >= 0 ? entry->second.get(property) : -1.0;
    }, -1.0);
#else
    return -1.0;
#endif
}

LS_MXVK_EXPORT int mxvk_capture_close([[maybe_unused]] int capture) {
#ifdef MXVK_WITH_CV
    return with_window([&](ModuleWindow &window) { return window.captures.erase(capture) != 0; });
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_audio_load([[maybe_unused]] const char *path, [[maybe_unused]] int music) {
#ifdef MXVK_WITH_MIXER
    return with_window([&](ModuleWindow &window) {
        required_string(path);
        if (!window.mixer)
            window.mixer = std::make_unique<mxvk::VK_Mixer>();
        return music ? window.mixer->loadMusic(path) : window.mixer->loadWav(path);
    }, -1);
#else
    return -1;
#endif
}

LS_MXVK_EXPORT int mxvk_audio_play([[maybe_unused]] int id, [[maybe_unused]] int music, [[maybe_unused]] int loops) {
#ifdef MXVK_WITH_MIXER
    return with_window([&](ModuleWindow &window) {
        if (!window.mixer || id < 0 || loops < -1)
            return -1;
        return music ? window.mixer->playMusic(id, loops) : window.mixer->playWav(id, loops);
    }, -1);
#else
    return -1;
#endif
}

LS_MXVK_EXPORT int mxvk_audio_playing([[maybe_unused]] int id, [[maybe_unused]] int music) {
#ifdef MXVK_WITH_MIXER
    return with_window([&](ModuleWindow &window) {
        return window.mixer && id >= 0 && (music ? window.mixer->isMusicPlaying(id) : window.mixer->isPlaying(id));
    });
#else
    return 0;
#endif
}

LS_MXVK_EXPORT int mxvk_audio_stop_music(void) {
#ifdef MXVK_WITH_MIXER
    return with_window([](ModuleWindow &window) {
        if (!window.mixer)
            return 0;
        window.mixer->stopMusic();
        return 1;
    });
#else
    return 0;
#endif
}
