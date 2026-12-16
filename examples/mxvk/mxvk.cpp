#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_process.h>
#include <mxvk/mxvk.hpp>
#include <mxvk/mxvk_abstract_model.hpp>
#include <mxvk/mxvk_console.hpp>
#include <mxvk/mxvk_controller.hpp>
#include <mxvk/mxvk_png.hpp>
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
#include "../repl_input.hpp"
#include "../../source/interactive_console.hpp"
#include "../../source/native_path.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#define LS_MXVK_EXPORT extern "C" __declspec(dllexport)
#else
#define LS_MXVK_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
    namespace fs = std::filesystem;

    struct VideoShaders {
        static constexpr uint32_t history_layers = 8;

        struct Effect {
            fs::path source;
            fs::path binary;
            bool unavailable = false;
        };

        explicit VideoShaders(const fs::path &directory) {
            auto collect = [&](const fs::path &root) {
                for (const auto &file : fs::directory_iterator(root)) {
                    if (!file.is_regular_file())
                        continue;
                    const auto &path = file.path();
                    if (path.extension() == ".frag")
                        effects[path.filename().string()].source = path;
                    else if (path.extension() == ".spv" && path.stem().extension() == ".frag") {
                        auto &effect = effects[path.stem().string()];
                        if (effect.binary.empty())
                            effect.binary = path;
                    }
                }
            };
            collect(directory);
            const auto cache = directory / ".acmxvk-build";
            if (fs::is_directory(cache))
                collect(cache);
            if (effects.empty())
                throw std::runtime_error("No .frag or .frag.spv files in " + directory.string());

            for (auto entry = effects.begin(); entry != effects.end(); ++entry)
                ordered.push_back(entry);
            active = ordered.size();

            for (const auto &root : {directory, cache}) {
                const auto binary = root / "sprite.vert.spv";
                const auto source = root / "sprite.vert";
                if (fs::is_regular_file(binary)) {
                    vertex = binary.string();
                    break;
                }
                if (fs::is_regular_file(source)) {
                    vertex = compile(source).string();
                    break;
                }
            }
        }

        fs::path compile(const fs::path &source) {
            if (temp.path.empty()) {
                std::random_device random;
                const auto root = fs::temp_directory_path();
                for (int attempt = 0; attempt < 8 && temp.path.empty(); ++attempt) {
                    const auto candidate = root / ("ls-mxvk-shaders-" + std::to_string(random()));
                    if (fs::create_directory(candidate))
                        temp.path = candidate;
                }
                if (temp.path.empty())
                    throw std::runtime_error("Could not create a temporary shader directory");
            }
            const auto output = temp.path / (source.filename().string() + ".spv");
            const auto input_arg = source.string();
            const auto output_arg = output.string();
            const char *args[] = {"glslc", input_arg.c_str(), "-o", output_arg.c_str(), nullptr};
            auto *process = SDL_CreateProcess(args, false);
            if (!process)
                throw std::runtime_error(std::string("Could not run glslc: ") + SDL_GetError());
            int exit_code = -1;
            const bool finished = SDL_WaitProcess(process, true, &exit_code);
            SDL_DestroyProcess(process);
            if (!finished || exit_code != 0)
                throw std::runtime_error("glslc failed for " + input_arg);
            return output;
        }

        const fs::path &fragment(Effect &effect) {
            if (effect.binary.empty())
                effect.binary = compile(effect.source);
            std::ifstream input(effect.binary, std::ios::binary | std::ios::ate);
            const auto bytes = input.tellg();
            uint32_t magic = 0;
            if (bytes < 20 || bytes % 4 != 0 ||
                !input.seekg(0).read(reinterpret_cast<char *>(&magic), sizeof(magic)) || magic != 0x07230203)
                throw std::runtime_error("Invalid SPIR-V file: " + effect.binary.string());
            return effect.binary;
        }

        std::map<std::string, Effect> effects;
        std::vector<decltype(effects)::iterator> ordered;
        size_t active;
        int sprite = 0;
        std::string vertex = "sprite.vert.spv";
        struct ImagePlayback {
            Uint64 start = SDL_GetTicks();
            float last_elapsed = 0.0f;
            unsigned int frame = 0;
            std::deque<int> steps;
        };
        std::optional<ImagePlayback> image_playback;

      private:
        struct TemporaryDirectory {
            ~TemporaryDirectory() {
                if (!path.empty()) {
                    std::error_code ignored;
                    fs::remove_all(path, ignored);
                }
            }
            fs::path path;
        } temp;
    };

    struct Model {
        mxvk::VKAbstractModel model;
        mxvk::UniformBufferObject transform;
        bool normalize = false;
        bool queued = false;
    };

    class ModuleWindow final : public mxvk::VK_Window {
      public:
        ~ModuleWindow() override {
            if (console)
                console->hide();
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
        float mouse_wheel_y = 0.0f;
        mxvk::VK_Controller controller;
        std::unique_ptr<mxvk::VK_Console> console;
        std::string console_font_path;
        std::string console_prompt;
        int console_font_size = 0;
        Uint64 console_start = 0;
        struct ConsoleEvaluation {
            int background = 0;
            Uint64 next_frame = 0;
            bool cancelled = false;
            bool eof = false;
            std::deque<unsigned char> input;
            std::string output;
        };
        std::optional<ConsoleEvaluation> console_evaluation;
        std::deque<std::string> console_commands;
        size_t console_offset = 0;
        bool console_continuation = false;
        bool console_input_cancelled = false;
        std::map<int, mxvk::VK_Sprite *> sprites2d;
        std::unique_ptr<VideoShaders> video_shaders;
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

        void resize_console_font(int size) {
            if (size == console_font_size)
                return;

            // Check that the font can still be opened before replacing the live font.
            const mxvk::Font replacement(console_font_path, size);
            if (text_renderer) {
                // Cached glyph textures use the font pointer, which SDL_ttf can reuse.
                if (vkDeviceWaitIdle(getDevice()) != VK_SUCCESS)
                    throw std::runtime_error("could not wait for text rendering to finish");
                text_renderer->clearQueue();
                text_renderer->clearCache();
            }
            console->setFont(console_font_path, size);
            console_font_size = size;
        }

        void set_console_continuation(bool enabled) {
            if (enabled == console_continuation)
                return;
            if (enabled) {
                console->setPrompt("... ");
                console->setLineInputCallback([this](const std::string &line) { console_commands.push_back(line); });
            } else {
                console->setLineInputCallback({});
                console->setPrompt(console_prompt);
            }
            console_continuation = enabled;
        }

      private:
        void event(SDL_Event &input) override {
            const auto window_id = SDL_GetWindowID(getSDLWindow());
            const bool console_was_visible = console && console->isVisible();
            if (input.type == SDL_EVENT_KEY_DOWN && input.key.windowID == window_id &&
                video_shaders && video_shaders->image_playback &&
                (input.key.mod & SDL_KMOD_SHIFT) && (input.key.key == SDLK_UP || input.key.key == SDLK_DOWN)) {
                video_shaders->image_playback->steps.push_back(input.key.key == SDLK_UP ? 1 : -1);
                return;
            }
            if (console_was_visible && input.type == SDL_EVENT_KEY_DOWN &&
                input.key.windowID == window_id && (input.key.mod & SDL_KMOD_CTRL)) {
                if (input.key.key == SDLK_C && console_evaluation) {
                    console_evaluation->cancelled = true;
                    return;
                }
                if (input.key.key == SDLK_D && console_evaluation) {
                    console_evaluation->eof = true;
                    return;
                }
                if (input.key.key == SDLK_C && console_continuation) {
                    set_console_continuation(false);
                    console_commands.clear();
                    console_offset = 0;
                    console_input_cancelled = true;
                    console->printLine("KeyboardInterrupt");
                    return;
                }
            }
            if (console && SDL_GetWindowFromEvent(&input) == getSDLWindow())
                console->handleEvent(input);
            if (input.type == SDL_EVENT_KEY_DOWN && input.key.windowID == window_id)
                last_key = static_cast<int>(input.key.key);
            if (input.type == SDL_EVENT_MOUSE_BUTTON_DOWN && input.button.windowID == window_id)
                last_button = input.button.button;
            if (input.type == SDL_EVENT_MOUSE_WHEEL && input.wheel.windowID == window_id) {
                const float y = input.wheel.y != 0.0f ? input.wheel.y : static_cast<float>(input.wheel.integer_y);
                mouse_wheel_y += input.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -y : y;
            }
            if (input.type == SDL_EVENT_GAMEPAD_REMOVED)
                controller.connectEvent(input);
            const bool close_requested = input.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && input.window.windowID == window_id;
            const bool escape_pressed = input.type == SDL_EVENT_KEY_DOWN && input.key.windowID == window_id && input.key.key == SDLK_ESCAPE;
            if (input.type == SDL_EVENT_QUIT || close_requested || (escape_pressed && !console_was_visible)) {
                running = false;
                exit();
            }
        }

        // MXVK processes events and resizes before proc(), and renders once after it.
        void proc() override {
            if (console && running)
                console->draw();
            exit();
        }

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

LS_MXVK_EXPORT int mxvk_console_attach(const char *font, int size, const char *prompt) {
    return with_window([&](ModuleWindow &window) {
        if (window.headless() || window.console || size <= 0)
            return 0;
        auto console = std::make_unique<mxvk::VK_Console>();
        std::string font_path = required_string(font);
        console->attach(window, font_path, size);
        console->setSpriteYOriginTopLeft(true);
        console->setFullscreenPanel(true, 10);
        std::string prompt_text = required_string(prompt);
        console->setPrompt(prompt_text);
        console->setCommandCallback([&window](auto &, const auto &, auto &) {
            window.console_commands.push_back(window.console->inputBuffer());
            return true;
        });
        window.console_font_path = std::move(font_path);
        window.console_prompt = std::move(prompt_text);
        window.console_font_size = size;
        window.console_start = SDL_GetTicks();
        window.console = std::move(console);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_console_set_font_size(int size) {
    return with_window([&](ModuleWindow &window) {
        if (!window.console || size <= 0)
            return 0;
        window.resize_console_font(size);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_console_visible(void) {
    return active_window && active_window->console && active_window->console->isVisible();
}

LS_MXVK_EXPORT int mxvk_console_print(const char *text) {
    return with_window([&](ModuleWindow &window) {
        if (!window.console)
            return 0;
        window.console->printLine(required_string(text));
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_console_read(void) {
    if (active_window && std::exchange(active_window->console_input_cancelled, false))
        return -2;
    if (!active_window || active_window->console_commands.empty())
        return -1;
    auto &window = *active_window;
    const auto &command = window.console_commands.front();
    if (window.console_offset < command.size())
        return static_cast<unsigned char>(command[window.console_offset++]);
    window.console_commands.pop_front();
    window.console_offset = 0;
    return 0;
}

LS_MXVK_EXPORT int mxvk_console_wait_for_source(const char *source, int continuing, int blank) {
    return with_window([&](ModuleWindow &window) {
        if (!window.console || window.console_evaluation || !source)
            return -1;
        const bool waiting = mx::repl_input_needs_more(source, continuing != 0, blank != 0);
        window.set_console_continuation(waiting);
        return waiting ? 1 : 0;
    }, -1);
}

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

LS_MXVK_EXPORT int mxvk_mouse_button_down(int button) {
    return with_window([&](ModuleWindow &window) {
        if (button < 1 || button > 5 || !window.getSDLWindow() || SDL_GetMouseFocus() != window.getSDLWindow())
            return 0;
        return (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(button)) ? 1 : 0;
    });
}

LS_MXVK_EXPORT float mxvk_mouse_wheel_y(void) {
    return with_window([](ModuleWindow &window) { return std::exchange(window.mouse_wheel_y, 0.0f); }, 0.0f);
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

LS_MXVK_EXPORT int mxvk_font_default(int size) {
    return with_window([&](ModuleWindow &window) {
        if (size <= 0)
            return 0;
        const fs::path relative = fs::path("data") / "default.ttf";
        const char *base = SDL_GetBasePath();
        const fs::path bundled = base ? mx::native_path(base) / relative : relative;
        std::error_code error;
        const auto &font = fs::is_regular_file(bundled, error) ? bundled : relative;
        if (!fs::is_regular_file(font, error))
            throw std::runtime_error("Could not find the bundled data/default.ttf font");
        const auto path = font.u8string();
        window.setFont(std::string(path.begin(), path.end()), size);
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

LS_MXVK_EXPORT int mxvk_sprite_load_layers(int sprite, const char *directory, const char *filenames, const char *fragment_shader) {
    return with_sprite(sprite, [&](auto &image) {
        const std::filesystem::path root(optional_string(directory));
        std::string_view remaining(optional_string(filenames));
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        std::vector<Surface> layers;
        while (!remaining.empty()) {
            const auto end = remaining.find('\n');
            auto filename = remaining.substr(0, end);
            if (!filename.empty() && filename.back() == '\r')
                filename.remove_suffix(1);
            if (filename.empty() || layers.size() == 256)
                return 0;
            const auto path = (root / filename).string();
            const Surface png(mxvk::LoadPNG(path.c_str()), SDL_DestroySurface);
            if (!png)
                throw std::runtime_error("Failed to load texture layer: " + path);
            Surface rgba(SDL_ConvertSurface(png.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
            if (!rgba)
                throw std::runtime_error(SDL_GetError());
            if (!layers.empty() && (rgba->w != layers.front()->w || rgba->h != layers.front()->h))
                throw std::runtime_error("Sprite texture layers must have equal dimensions");
            layers.push_back(std::move(rgba));
            remaining.remove_prefix(end == std::string_view::npos ? remaining.size() : end + 1);
        }
        if (layers.empty())
            return 0;
        image.enableHistoryTexture(layers.front()->w, layers.front()->h, static_cast<uint32_t>(layers.size()));
        for (const auto &layer : layers)
            image.updateHistoryTexture(layer->pixels, layer->w, layer->h, layer->pitch);
        const auto *shader = optional_string(fragment_shader);
        if (*shader)
            image.setFragmentShaderPath(shader);
        return 1;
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
        if (window.video_shaders && window.video_shaders->sprite == sprite)
            window.video_shaders.reset();
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_video_sprite_create(const char *directory) {
    return with_window([&](ModuleWindow &window) {
        if (window.video_shaders)
            return 0;
        auto shaders = std::make_unique<VideoShaders>(fs::absolute(required_string(directory)));
        // Keep the pack's spectrum bindings valid for video playback without an audio source.
        shaders->sprite = add_sprite(window.sprites2d, [&] {
            return window.createSprite(1, 1, shaders->vertex, "", 512, 32);
        });
        const int sprite = shaders->sprite;
        window.video_shaders = std::move(shaders);
        return sprite;
    });
}

LS_MXVK_EXPORT int mxvk_video_shader_step(int sprite, int direction) {
    return with_sprite(sprite, [&](auto &image) {
        auto &window = *active_window;
        auto *shaders = window.video_shaders.get();
        if (!shaders || shaders->sprite != sprite)
            return 0;

        const auto count = shaders->ordered.size();
        const auto previous = shaders->active;
        auto index = previous;
        bool idle = false;
        for (size_t attempt = 0; attempt < count; ++attempt) {
            if (direction < 0)
                index = index == 0 || index == count ? count - 1 : index - 1;
            else
                index = index >= count - 1 ? 0 : index + 1;
            if (index == previous)
                break;
            auto &[name, effect] = *shaders->ordered[index];
            if (effect.unavailable)
                continue;
            try {
                const auto path = shaders->fragment(effect).string();
                if (!idle) {
                    VK_CHECK_RESULT(vkDeviceWaitIdle(window.getDevice()));
                    idle = true;
                }
                image.setFragmentShaderPath(path);
            } catch (const std::exception &error) {
                std::fprintf(stderr, "ls-mxvk: skipping %s: %s\n", name.c_str(), error.what());
                effect.unavailable = true;
                continue;
            }
            shaders->active = index;
            if (window.getSDLWindow()) {
                const auto *prefix = shaders->image_playback ? "MXVK Console Demo - " : "MXVK Video - ";
                const auto title = prefix + name + " (" + std::to_string(index + 1) + "/" + std::to_string(count) + ")";
                SDL_SetWindowTitle(window.getSDLWindow(), title.c_str());
            }
            return 1;
        }
        if (previous == count)
            return 0;
        if (idle)
            image.setFragmentShaderPath(shaders->ordered[previous]->second.binary.string());
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_video_shader_frame(int sprite, float elapsed, float delta, float fps, unsigned int frame) {
    return with_sprite(sprite, [&](auto &image) {
        float mouse_x = 0.0f, mouse_y = 0.0f;
        const auto buttons = active_window->getSDLWindow() ? SDL_GetMouseState(&mouse_x, &mouse_y) : 0;
        const auto extent = active_window->getRenderExtent();
        const auto phase = frame <= 58 ? frame : (frame - 59) % 100;
        const float alpha = frame <= 58 ? 0.2f + 0.1f * phase
                                       : phase < 50 ? 5.9f - 0.1f * phase : 1.1f + 0.1f * (phase - 50);
        image.setShaderParams(1.0f, 1.0f, 1.0f, elapsed);
        image.setMouseState(mouse_x, mouse_y, buttons & SDL_BUTTON_LMASK ? 1.0f : 0.0f);
        image.setUniform0(alpha, elapsed, static_cast<float>(extent.width), static_cast<float>(extent.height));
        image.setUniform1(delta, 0.0f, 0.0f, fps);
        image.setUniform2(static_cast<float>(frame), elapsed, 0.0f, 0.0f);
        image.setUniform3(static_cast<float>(image.getHistoryHead()), static_cast<float>(image.getHistoryLayerCount()), 0.0f, 0.0f);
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

LS_MXVK_EXPORT int mxvk_sprite_params(int sprite, float p1, float p2, float p3, float p4) {
    return with_sprite(sprite, [&](auto &image) {
        image.setShaderParams(p1, p2, p3, p4);
        return 1;
    });
}

LS_MXVK_EXPORT int mxvk_console_background_load(const char *path, const char *directory) {
    return with_window([&](ModuleWindow &window) {
        if (window.video_shaders)
            return 0;
        auto shaders = std::make_unique<VideoShaders>(fs::absolute(required_string(directory)));
        const auto *image_path = required_string(path);
        const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(mxvk::LoadPNG(image_path), SDL_DestroySurface);
        if (!surface)
            throw std::runtime_error(std::string("Failed to load console background: ") + image_path);
        shaders->sprite = add_sprite(window.sprites2d, [&] {
            auto *sprite = window.createSprite(surface->w, surface->h, shaders->vertex, "", 512, 32);
            try {
                sprite->updateTexture(surface->pixels, surface->w, surface->h, surface->pitch);
                sprite->enableHistoryTexture(surface->w, surface->h, VideoShaders::history_layers);
                for (uint32_t layer = 0; layer < VideoShaders::history_layers; ++layer)
                    sprite->updateHistoryTexture(surface->pixels, surface->w, surface->h, surface->pitch);
            } catch (...) {
                window.remove_sprite(sprite);
                throw;
            }
            return sprite;
        });
        const int sprite = shaders->sprite;
        shaders->image_playback.emplace();
        window.video_shaders = std::move(shaders);
        if (!mxvk_video_shader_step(sprite, 1)) {
            mxvk_sprite_destroy(sprite);
            return 0;
        }
        return sprite;
    });
}

LS_MXVK_EXPORT int mxvk_console_background_draw(int sprite, float elapsed, int width, int height) {
    return with_window([&](ModuleWindow &window) {
        auto *shaders = window.video_shaders.get();
        if (shaders && shaders->sprite == sprite && shaders->image_playback) {
            auto &playback = *shaders->image_playback;
            while (!playback.steps.empty()) {
                const int direction = playback.steps.front();
                playback.steps.pop_front();
                if (!mxvk_video_shader_step(sprite, direction))
                    return 0;
            }
            const float time = static_cast<float>(SDL_GetTicks() - playback.start) / 1000.0f;
            const float delta = playback.frame ? time - playback.last_elapsed : 1.0f / 60.0f;
            const float fps = delta > 0.0f ? 1.0f / delta : 60.0f;
            if (!mxvk_video_shader_frame(sprite, time, delta, fps, playback.frame++))
                return 0;
            playback.last_elapsed = time;
        } else if (!mxvk_sprite_params(sprite, elapsed, 0.0f, 0.0f, 0.0f)) {
            return 0;
        }
        return mxvk_sprite_draw(sprite, 0, 0, width, height);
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

LS_MXVK_EXPORT int mxvk_model_load_ex(const char *path, const char *vertex_shader, const char *fragment_shader,
                                    const char *texture_manifest, const char *texture_base, int alpha_blending, int normalize) {
    return with_window([&](ModuleWindow &window) {
        required_string(path);
        required_string(vertex_shader);
        required_string(fragment_shader);
        const int id = new_handle();
        auto entry = window.models.try_emplace(id).first;
        entry->second.normalize = normalize != 0;
        auto &model = entry->second.model;
        try {
            model.setAlphaBlending(alpha_blending != 0);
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

LS_MXVK_EXPORT int mxvk_model_load(const char *path, const char *vertex_shader, const char *fragment_shader, const char *texture_manifest, const char *texture_base) {
    return mxvk_model_load_ex(path, vertex_shader, fragment_shader, texture_manifest, texture_base, 0, 0);
}

LS_MXVK_EXPORT int mxvk_model_params(int model, float p1, float p2, float p3, float p4) {
    return with_window([&](ModuleWindow &window) {
        const auto entry = window.models.find(model);
        if (entry == window.models.end())
            return 0;
        entry->second.transform.fx = glm::vec4(p1, p2, p3, p4);
        return 1;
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
        auto &mesh = entry->second;
        if (mesh.normalize) {
            transform = glm::scale(transform, glm::vec3(scale * mesh.model.modelRenderScale()));
            transform = glm::translate(transform, mesh.model.modelCenterOffset());
        } else {
            transform = glm::scale(transform, glm::vec3(scale));
        }
        mesh.transform.model = transform;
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
        if (entry == active_window->captures.end())
            return false;
        const auto *shaders = active_window->video_shaders.get();
        if (!shaders || shaders->sprite != sprite)
            return entry->second.readToSprite(image, flip_y != 0);

        cv::Mat rgba;
        if (!entry->second.readRgba(rgba, flip_y != 0))
            return false;
        const bool reset_history = image.getHistoryLayerCount() == 0 ||
                                   image.getWidth() != rgba.cols || image.getHeight() != rgba.rows;
        image.updateTexture(rgba.ptr(), rgba.cols, rgba.rows, static_cast<int>(rgba.step));
        if (reset_history) {
            image.enableHistoryTexture(rgba.cols, rgba.rows, VideoShaders::history_layers);
            for (uint32_t layer = 0; layer < VideoShaders::history_layers - 1; ++layer)
                image.updateHistoryTexture(rgba.ptr(), rgba.cols, rgba.rows, static_cast<int>(rgba.step));
        }
        image.updateHistoryTexture(rgba.ptr(), rgba.cols, rgba.rows, static_cast<int>(rgba.step));
        return true;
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

namespace {
    int begin_console_evaluation(int background) noexcept {
        return with_window([&](ModuleWindow &window) {
            if (!window.console || window.console_evaluation)
                return 0;
            window.console->setPrompt("stdin> ");
            window.console_evaluation.emplace();
            window.console_evaluation->background = background;
            window.console->setLineInputCallback([&window](const std::string &line) {
                auto &evaluation = *window.console_evaluation;
                auto &input = evaluation.input;
                if (evaluation.eof || evaluation.cancelled)
                    return;
                constexpr size_t input_limit = 64 * 1024;
                if (line.size() >= input_limit - input.size()) {
                    window.console->printLine("Console input buffer is full.");
                    return;
                }
                input.insert(input.end(), line.begin(), line.end());
                input.push_back('\n');
            });
            return 1;
        });
    }

    int poll_console_evaluation() noexcept {
        if (!active_window || !active_window->running || !active_window->console_evaluation)
            return 0;
        auto &window = *active_window;
        auto &evaluation = *window.console_evaluation;
        if (evaluation.cancelled)
            return 0;
        const auto now = SDL_GetTicks();
        if (now < evaluation.next_frame)
            return 1;
        evaluation.next_frame = now + 16;
        const auto extent = window.getRenderExtent();
        if (extent.width && extent.height && evaluation.background > 0) {
            const float elapsed = static_cast<float>(now - window.console_start) / 1000.0f;
            mxvk_console_background_draw(evaluation.background, elapsed, static_cast<int>(extent.width), static_cast<int>(extent.height));
        }
        return mxvk_present() > 0 && !evaluation.cancelled;
    }

    void flush_console_output() noexcept {
        checked([] {
            if (active_window && active_window->console_evaluation) {
                auto &window = *active_window;
                auto &output = window.console_evaluation->output;
                if (!output.empty()) {
                    window.console->printLine(output);
                    output.clear();
                }
            }
            return 0;
        });
    }

    int read_console_input() noexcept {
        flush_console_output();
        while (poll_console_evaluation()) {
            auto &evaluation = *active_window->console_evaluation;
            if (!evaluation.input.empty()) {
                const int byte = evaluation.input.front();
                evaluation.input.pop_front();
                return byte;
            }
            if (evaluation.eof)
                return -1;
            SDL_Delay(8);
        }
        return -2;
    }

    void write_console_output(const char *data, size_t length) noexcept {
        checked([&] {
            if (!active_window || !active_window->console_evaluation || length == 0)
                return 0;
            auto &window = *active_window;
            auto &output = window.console_evaluation->output;
            constexpr size_t line_limit = 4096;
            for (char byte : std::string_view(data, length)) {
                if (byte == '\n') {
                    window.console->printLine(output);
                    output.clear();
                } else {
                    output += byte;
                    if (output.size() == line_limit) {
                        window.console->printLine(output);
                        output.clear();
                    }
                }
            }
            return 0;
        });
    }

    void finish_console_evaluation() noexcept {
        flush_console_output();
        checked([] {
            if (active_window && active_window->console_evaluation) {
                auto &window = *active_window;
                window.console->setLineInputCallback({});
                window.console_evaluation.reset();
                window.console->setPrompt(window.console_prompt);
            }
            return 0;
        });
    }
}

LS_MXVK_EXPORT const mx::InteractiveConsole *mxvk_interpreter_console() {
    static constexpr mx::InteractiveConsole console{
        begin_console_evaluation, poll_console_evaluation, read_console_input,
        write_console_output, flush_console_output, finish_console_evaluation,
    };
    return &console;
}
