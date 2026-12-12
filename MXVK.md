# MXVK module for ls-c

The `mxvk` module opens one Vulkan renderer, either in an SDL3 window or in headless mode. It draws 2D sprites, text, 3D billboards, and models. It also supports custom shaders, PNG snapshots, and optional video capture, recording, and audio. This reference covers the ls-c module exports declared in [`mxvk.ls-h`](examples/mxvk/mxvk.ls-h).

## Build and run

With the MXVK checkout at `../MXVK`, run these commands from the MXParser root. Use `-DMXVK_SOURCE_DIR=/path/to/MXVK` to select another checkout. The build needs libffi and MXVK's development dependencies, including SDL3, SDL3_ttf, Vulkan 1.4, `glslc`, GLM, libpng, and zlib. A working Vulkan driver is required in both modes.

```sh
cmake -S . -B build/mxvk-demo -DWITH_NATIVE_MODULES=ON -DWITH_MXVK_DEMO=ON
cmake --build build/mxvk-demo --target ls-c
cmake --build build/mxvk-demo --target run-mxvk-image
```

Use the resulting `ls-c` executable with `--module mxvk --run-program your-program.c`. On Windows, use `ls-c.exe` from the selected build configuration directory and make the required dependency DLLs available to it. The build copies bundled SPIR-V shaders and `default.ttf` to `data` beside the executable. The image target also stages the demo assets and launches the [image demo](examples/mxvk/image-demo.c). Use `--module cstd,mxvk` if your program calls `cstd` functions, and `--instructions 0` for an indefinite render loop.

## Renderer, window, and frame loop

Call the API on the main thread. Open the renderer before creating resources. Queue draws for each frame and present once. Clear color and resource settings persist across frames. Color channels are integers from `0` to `255`, and 2D coordinates use pixels from the top-left. Unless specified otherwise, status functions return `1` on success and `0` on failure, and boolean arguments use `0` for off and nonzero for on. Sprites, models, and captures return positive handles on creation or `0` on failure. Destroyed handles stay invalid across renderer reopenings.

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_open(title, width, height)` | Opens a resizable window with vsync and positive dimensions. | `mxvk_open("Sprites", 640, 480)` |
| `mxvk_open_window(title, width, height, fullscreen, vsync)` | Opens a resizable window with explicit fullscreen and vsync flags. A zero vsync flag requests the low-latency presentation mode. | `mxvk_open_window("Preview", 640, 480, 0, 1)` |
| `mxvk_open_headless(width, height)` | Opens a surface-free renderer with positive dimensions and readback enabled. All three open functions require the previous renderer to be closed first. | `mxvk_open_headless(320, 180)` |
| `mxvk_close()` | Releases the renderer and its resources and finalizes an active recording. Safe to repeat. Returns `void`. | `mxvk_close()` |
| `mxvk_running()` | Returns `1` while the renderer is open and running, otherwise `0`. | `while (mxvk_running()) { /* queue and present */ }` |
| `mxvk_clear_color(red, green, blue, alpha)` | Sets the background color used to clear subsequent frames. | `mxvk_clear_color(24, 32, 64, 255)` |
| `mxvk_present()` | Processes events and renders the queued frame. Returns `1` while running, `0` after a quit request, close request, or Escape, and `-1` on a rendering error or if no renderer is open. | `int status = mxvk_present()` |
| `mxvk_headless()` | Returns `1` if an open renderer is headless, otherwise `0`. | `if (mxvk_headless()) mxvk_readback(1);` |
| `mxvk_width()` | Returns the current render width in pixels, or `0` if unavailable. Query after render targets are initialized. | `int width = mxvk_width()` |
| `mxvk_height()` | Returns the current render height in pixels, or `0` if unavailable. Query after render targets are initialized. | `int height = mxvk_height()` |
| `mxvk_render_size(width, height)` | Changes the headless extent or sets a fixed render extent for windowed post-processing. Pass two positive dimensions, or `(0, 0)` in windowed mode to clear the override. | `mxvk_render_size(320, 180)` |
| `mxvk_window_title(title)` | Sets the window title to a nonempty string. Returns `0` in headless mode. | `mxvk_window_title("Frame preview")` |
| `mxvk_window_resizable(enabled)` | Toggles user resizing of the window. Returns `0` in headless mode. | `mxvk_window_resizable(0)` |
| `mxvk_window_fullscreen(enabled)` | Enters or leaves fullscreen. Returns `0` in headless mode. | `mxvk_window_fullscreen(1)` |
| `mxvk_cursor(visible)` | Shows or hides the mouse cursor. Returns `0` in headless mode. | `mxvk_cursor(0)` |

## Input and timing

In windowed mode, present first to process events, then read input for the next frame. The keyboard and mouse press getters each hold one pending value. Multiple presses before a read leave only the last press.

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_key()` | Returns and consumes the latest key-down SDL keycode, or `0` when none is pending. | `if (mxvk_key() == 'p') paused = !paused;` |
| `mxvk_key_down(key)` | Returns `1` while the SDL keycode is held, otherwise `0`. | `if (mxvk_key_down('d')) x += 4;` |
| `mxvk_mouse_button()` | Returns and consumes the latest mouse button press, or `0` when none is pending. Left is `1`, middle is `2`, and right is `3`. | `if (mxvk_mouse_button() == 1) x = mxvk_mouse_x();` |
| `mxvk_mouse_button_down(button)` | Returns `1` while the given button (`1` through `5`) is held and the window has mouse focus, otherwise `0`. | `if (mxvk_mouse_button_down(1)) x = mxvk_mouse_x();` |
| `mxvk_mouse_wheel_y()` | Returns and consumes the accumulated vertical scroll as a `float`. Positive values indicate scrolling up. Returns `0` when there is no pending scroll. | `distance -= mxvk_mouse_wheel_y();` |
| `mxvk_mouse_x()` | Returns the current window-relative horizontal pointer position as a `float`. Returns `0` without a window. | `float pointer_x = mxvk_mouse_x()` |
| `mxvk_mouse_y()` | Returns the current window-relative vertical pointer position as a `float`. Returns `0` without a window. | `float pointer_y = mxvk_mouse_y()` |
| `mxvk_ticks()` | Returns SDL's monotonic elapsed milliseconds as `unsigned long long`. | `float seconds = (mxvk_ticks() - start) / 1000.0f` |
| `mxvk_delay(milliseconds)` | Sleeps for the given unsigned number of milliseconds. Returns `void`. | `mxvk_delay(16)` |
| `mxvk_gamepads()` | Returns the count of mapped SDL gamepads in windowed mode, or `0` without a running window. | `if (mxvk_gamepads() > 0) mxvk_gamepad_open(0);` |
| `mxvk_gamepad_open(index)` | Opens one gamepad from the current zero-based device list. Requires a window. | `mxvk_gamepad_open(0)` |
| `mxvk_gamepad_button(button)` | Returns `1` if the mapped SDL gamepad button is pressed, otherwise `0`. | `int south_pressed = mxvk_gamepad_button(0)` |
| `mxvk_gamepad_axis(axis)` | Returns the raw signed SDL axis value. Sticks use `-32768` through `32767`, and triggers use `0` through `32767`. Returns `0` for invalid axes or no controller. | `int left_x = mxvk_gamepad_axis(0)` |
| `mxvk_gamepad_close()` | Releases the opened controller. Returns `void`. | `mxvk_gamepad_close()` |

## Readback and text

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_snapshot(path)` | Saves a rendered frame as a PNG. Present at least once first. It uses the latest available readback when present, so a windowed snapshot can lag. | `mxvk_snapshot("frame.png")` |
| `mxvk_readback(enabled)` | Toggles frame readback for pixel queries. Headless starts enabled. An active recording controls readback and this function returns `0` until it ends. | `mxvk_readback(1)` before presenting |
| `mxvk_pixel(x, y)` | Returns a `long long` containing the latest available pixel in `0xRRGGBBAA` order, or `-1` when out of bounds or unavailable. Windowed results may lag the last submission. | `long long pixel = mxvk_pixel(25, 25)` |
| `mxvk_font(path, size)` | Loads a TTF font at a positive size for scene text. Configure it before drawing or measuring text. If a preview font is already configured, this also updates it. | `mxvk_font("data/default.ttf", 16)` |
| `mxvk_preview_font(path, size)` | Sets a separate TTF font for the window overlay. Call it after `mxvk_font` to give the overlay its own size or font. | `mxvk_preview_font("data/default.ttf", 12)` |
| `mxvk_text(text, x, y, red, green, blue, alpha)` | Queues UTF-8 text at pixel coordinates for the next scene frame. Scene text is included in readback and recording. | `mxvk_text("Scene label", 12, 12, 255, 255, 255, 255)` |
| `mxvk_preview_text(text, x, y, red, green, blue, alpha)` | Queues a window-only text overlay excluded from frame readback and recording. Returns `0` in headless mode. | `mxvk_preview_text("REC", 8, 8, 255, 64, 64, 255)` |
| `mxvk_text_width(text)` | Returns the pixel width measured using the scene font, or `0` if measurement is unavailable. | `int label_width = mxvk_text_width("Scene label")` |
| `mxvk_text_height(text)` | Returns the pixel height measured using the scene font, or `0` if measurement is unavailable. | `int label_height = mxvk_text_height("Scene label")` |

The font paths above assume the working directory contains the staged `data` directory. Use a path to the staged font or another TTF when running from elsewhere.

## 2D sprites and post-processing

Pass empty shader paths for the built-in sprite shaders. Custom paths point to compatible SPIR-V binaries. [`image.vert`](examples/mxvk/shaders/image.vert) and [`image.frag`](examples/mxvk/shaders/image.frag) show the sprite geometry and parameter layout used by the image demo. Update sprite pixels before queuing draws that sample them. Each frame that should show a sprite needs its own draw calls.

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_sprite_load(path, vertex_shader, fragment_shader)` | Loads a PNG into a 2D sprite. | `int sprite = mxvk_sprite_load("examples/mxvk/data/image.png", "", "")` |
| `mxvk_sprite_create(width, height, vertex_shader, fragment_shader)` | Allocates a 2D texture with positive dimensions. Populate it with a fill, pixel upload, or capture frame. | `int sprite = mxvk_sprite_create(2, 1, "", "")` |
| `mxvk_sprite_destroy(sprite)` | Releases a 2D sprite. Destroying a video shader sprite also releases its shader browser state. | `mxvk_sprite_destroy(sprite)` |
| `mxvk_sprite_width(sprite)` | Returns the current texture width in pixels, or `0` for an invalid handle. | `int source_width = mxvk_sprite_width(sprite)` |
| `mxvk_sprite_height(sprite)` | Returns the current texture height in pixels, or `0` for an invalid handle. | `int source_height = mxvk_sprite_height(sprite)` |
| `mxvk_sprite_draw(sprite, x, y, width, height)` | Queues a draw into a pixel rectangle with a top-left position and positive dimensions. | `mxvk_sprite_draw(sprite, 40, 20, 120, 60)` |
| `mxvk_sprite_rotate(sprite, x, y, scale_x, scale_y, radians)` | Queues a draw with independent scale factors and a rotation value. Each scaled dimension must be at least one pixel. The wrapper forwards the angle unchanged to the vertex shader despite the `radians` parameter name. The bundled `sprite.vert` converts the value from degrees. Custom shaders define their own interpretation. | `mxvk_sprite_rotate(sprite, 40, 20, 2.0f, 2.0f, 45.0f)` with the bundled shader |
| `mxvk_sprite_fill(sprite, red, green, blue, alpha)` | Replaces all pixels with one RGBA color. | `mxvk_sprite_fill(sprite, 255, 128, 40, 255)` |
| `mxvk_sprite_upload_hex(sprite, width, height, rgba)` | Replaces the texture and updates its dimensions. Supply exactly eight hex digits per pixel in row order, with no prefix, spaces, or separators. Each pixel is `RRGGBBAA`. | `mxvk_sprite_upload_hex(sprite, 2, 1, "ff0000ff00ff00ff")` for opaque red and green |
| `mxvk_sprite_filter(sprite, linear)` | Selects nearest-neighbor (`0`) or linear (`1`) texture sampling. | `mxvk_sprite_filter(sprite, 0)` |
| `mxvk_sprite_params(sprite, p1, p2, p3, p4)` | Sets four float parameters captured by subsequent draw calls. Their meaning comes from the shader. The image demo uses `p1` for elapsed seconds. | `mxvk_sprite_params(sprite, elapsed, 0.0f, 0.0f, 0.0f)` |
| `mxvk_sprite_effects(sprite, enabled)` | Sets the `effectsOn` value consumed by compatible shaders. Its visual behavior depends on the shader. | `mxvk_sprite_effects(sprite, 1)` |
| `mxvk_post_shader(fragment_shader)` | Attaches a full-frame post-processing effect from a compatible fragment SPIR-V file. | `mxvk_post_shader("invert.frag.spv")` |
| `mxvk_post_params(p1, p2, p3, p4)` | Sets the four shader parameters for the post-processing effect. | `mxvk_post_params(0.0f, 0.5f, 0.0f, 0.0f)` |
| `mxvk_post_time(enabled)` | Toggles automatic elapsed seconds in the effect's first parameter and resets the time origin when called. | `mxvk_post_time(1)` |
| `mxvk_post_clear()` | Detaches post-processing from subsequent frames. | `mxvk_post_clear()` |

## 3D camera, billboards, and models

Set a camera before submitting 3D draws. The bundled billboard shader uses radians for rotation. Model rotations are also in radians.

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_camera(x, y, z, target_x, target_y, target_z, fov, near_clip, far_clip)` | Sets a right-handed Y-up perspective camera. The viewing direction must be nonzero and cannot be parallel to Y. The vertical field of view is in degrees, strictly between `0` and `180`. The near plane must be positive and the far plane must be farther away. | `mxvk_camera(0, 0, 3, 0, 0, 0, 60, 0.1f, 100.0f)` |
| `mxvk_sprite3d_load(path, vertex_shader, fragment_shader)` | Loads a PNG as a camera-facing billboard. Pass empty shader paths for the built-in 3D sprite shaders. | `int billboard = mxvk_sprite3d_load("examples/mxvk/data/image.png", "", "")` |
| `mxvk_sprite3d_draw(sprite, x, y, z, width, height, radians, red, green, blue, alpha)` | Queues a billboard centered at a world-space position, with positive world-space dimensions, rotation, and RGBA tint. | `mxvk_sprite3d_draw(billboard, 0, 0, 0, 1.0f, 1.0f, 0.25f, 255, 255, 255, 255)` |
| `mxvk_sprite3d_depth(sprite, test, write)` | Toggles depth testing and depth writes independently for the billboard. | `mxvk_sprite3d_depth(billboard, 1, 0)` |
| `mxvk_sprite3d_destroy(sprite)` | Releases the billboard and invalidates its handle. | `mxvk_sprite3d_destroy(billboard)` |
| `mxvk_model_load(path, vertex_shader, fragment_shader, texture_manifest, texture_base)` | Loads an MXVK-compatible mesh such as OBJ or MXMOD. Both model-compatible SPIR-V shader paths are required. Use empty strings for the optional texture manifest and texture base directory. | `int model = mxvk_model_load("ship.obj", "viewer.vert.spv", "viewer.frag.spv", "", "")` |
| `mxvk_model_load_ex(path, vertex_shader, fragment_shader, texture_manifest, texture_base, alpha_blending, normalize)` | Loads a model with optional alpha blending and normalization. Blended models depth-test with depth writes disabled. Models render in load order. Normalization centers the mesh and fits its largest dimension to 2.5 units before the draw transform. | `int prism = mxvk_model_load_ex("pyramid.obj", "dark.vert.spv", "dark.frag.spv", "", "", 1, 1)` |
| `mxvk_model_params(model, p1, p2, p3, p4)` | Sets the four persistent values in the model shader's uniform vector `fx`. The next present uses the latest values. | `mxvk_model_params(prism, elapsed, 0.0f, 0.0f, 0.42f)` |
| `mxvk_model_draw(model, x, y, z, rotate_x, rotate_y, rotate_z, scale)` | Queues a model at a world-space position with rotation about each axis and positive uniform scale. The last transform submitted for that model before a present is the one rendered. | `mxvk_model_draw(model, 0, 0, 0, 0.0f, 0.5f, 0.0f, 1.0f)` |
| `mxvk_model_destroy(model)` | Releases the model and invalidates its handle. | `mxvk_model_destroy(model)` |

## Optional build features

These queries return `1` if the module was compiled with the feature and `0` otherwise. They can be called before opening a renderer. The build flags and dependency detection are described in the [MXVK example README](examples/mxvk/README.md).

| Function | Build support | Example |
| --- | --- | --- |
| `mxvk_has_cuda()` | CUDA interop. The actual capture or upload path still depends on the device and image. | `int cuda_build = mxvk_has_cuda()` |
| `mxvk_has_capture()` | OpenCV video and camera input. Enable with `-DCV=ON`. | `if (!mxvk_has_capture()) return 1;` |
| `mxvk_has_audio()` | SDL3_mixer audio playback. Controlled by `WITH_MIXER`. | `if (!mxvk_has_audio()) return 1;` |
| `mxvk_has_recording()` | FFmpeg-backed MXWrite output. Controlled by `WITH_MXWRITE`. | `if (!mxvk_has_recording()) return 1;` |

## Capture and video shader packs

Open a renderer before opening the capture, then read frames into a 2D sprite. The first read can resize a placeholder texture to the source dimensions. A failed read returns `0`, including end of file. A shader pack sprite also maintains eight layers of frame history and supplies silent audio inputs to shaders that consume audio data.

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_capture_file(path)` | Opens an OpenCV-backed video file and returns a capture handle. | `int capture = mxvk_capture_file("input.mp4")` |
| `mxvk_capture_camera(device)` | Opens a camera using a zero-based OpenCV device index. | `int capture = mxvk_capture_camera(0)` |
| `mxvk_capture_read(capture, sprite, flip_y)` | Reads the next frame and uploads it to the sprite. A nonzero `flip_y` flips the frame vertically. | `while (mxvk_capture_read(capture, sprite, 0)) { /* draw and present */ }` |
| `mxvk_capture_get(capture, property)` | Returns an OpenCV `CAP_PROP_*` value as a `double`. The wrapper returns `-1.0` for an invalid handle, a negative property ID, or an unavailable capture API. OpenCV may return `0` for unsupported properties. | `double fps = mxvk_capture_get(capture, 5)` for `CAP_PROP_FPS` |
| `mxvk_capture_close(capture)` | Closes the capture and invalidates its handle. | `mxvk_capture_close(capture)` |
| `mxvk_video_sprite_create(directory)` | Creates the renderer's single shader pack sprite and discovers `.frag` and `.frag.spv` files in the directory and its `.acmxvk-build` subdirectory if present. Uses an available `sprite.vert.spv` or compiles `sprite.vert`, with the bundled vertex shader as the fallback. Source compilation requires `glslc` on `PATH`. | `int sprite = mxvk_video_sprite_create("shaders/vulkan/vk_shaders")` |
| `mxvk_video_shader_step(sprite, direction)` | Selects a fragment shader on the pack sprite. Negative selects the previous shader, and zero or positive selects the next. The filename order wraps and unusable effects are skipped. Returns `1` if a usable selection is active, including when it stays on the same shader. | `mxvk_video_shader_step(sprite, -1)` |
| `mxvk_video_shader_frame(sprite, elapsed, delta, fps, frame)` | Updates shader inputs for a frame. Pass elapsed time and frame delta in seconds, source FPS, and an unsigned frame index. The module supplies resolution, mouse state, and history metadata. Call before drawing. | `mxvk_video_shader_frame(sprite, elapsed, delta, 30.0f, frame)` |

The [video demo](examples/mxvk/video-demo.c) reads a file or camera, fits the image to the render canvas, and optionally records with the selected effect. From the directory containing the executable and its staged `data` directory, run the following command with the paths adjusted for your build and input. For shader browsing, pass `--shaders path/to/shaders` after the input.

```sh
./ls-c --module cstd,mxvk --instructions 0 --run-program ../../examples/mxvk/video-demo.c -- /path/to/input.mp4
```

## Recording and audio

Keep the render extent fixed while recording. The FPS argument determines playback timing in the output file. The program decides when to present. The writer encodes the rendered canvas, including scene text and shaders. In automatic mode ordinary presents are selected for recording. In manual mode `mxvk_record_present()` selects a frame and `mxvk_present()` can display preview-only frames.

| Function | Behavior | Example |
| --- | --- | --- |
| `mxvk_record_start(path, fps, codec)` | Starts automatic recording to a file at a positive FPS. An empty codec string lets MXWrite select the encoder. | `mxvk_record_start("output.mp4", 30.0f, "")` |
| `mxvk_record_start_options(path, fps, codec, encoder_options, manual)` | Starts recording with an optional string of FFmpeg-style encoder options. Set `manual` to `1` to select individual frames. | `mxvk_record_start_options("output.mp4", 30.0f, "libx264", "-preset fast -crf 20", 1)` |
| `mxvk_record_present()` | Presents a frame selected for manual recording. Returns the same status as `mxvk_present()`, or `-1` when manual recording is inactive. | `if (mxvk_record_present() != 1) break;` |
| `mxvk_record_stop()` | Flushes pending frames and finalizes the recording. Returns `0` if there is no active recording or the recording failed. | `int written = mxvk_record_stop()` |
| `mxvk_audio_load(path, music)` | Loads a music track with a nonzero music flag, or a WAV sound effect with `0`. Returns a nonnegative ID or `-1` on failure. | `int sound = mxvk_audio_load("click.wav", 0)` |
| `mxvk_audio_play(id, music, loops)` | Plays a loaded item with the same music flag. Use `0` for one play, `-1` for indefinite looping, or a positive count for additional repeats. Returns a nonnegative result or `-1` on failure. | `if (sound >= 0) mxvk_audio_play(sound, 0, 0);` |
| `mxvk_audio_playing(id, music)` | Returns `1` while the given track or sound effect is playing, otherwise `0`. Use the ID from loading and the matching music flag. | `int playing = mxvk_audio_playing(sound, 0)` |
| `mxvk_audio_stop_music()` | Stops music playback. Returns `1` if the mixer exists, otherwise `0`. | `mxvk_audio_stop_music()` |

For a headless animation, start recording after opening the renderer, queue your draws inside a frame loop, then present and stop the recording before closing. For example, this function records 60 frames after the caller has opened the renderer and created a filled sprite.

```c
int record_sprite(int sprite) {
    if (!mxvk_has_recording() || !mxvk_record_start("sprite.mp4", 30.0f, ""))
        return 0;

    int ok = 1;
    for (int frame = 0; frame < 60 && ok; ++frame) {
        ok = mxvk_sprite_draw(sprite, 20 + frame * 2, 40, 64, 64)
            && mxvk_present() == 1;
    }
    return mxvk_record_stop() && ok;
}
```

## Example — render a PNG headlessly

Save this as `frame.c` and run `ls-c --module mxvk --run-program frame.c` with the build's executable. The program enlarges a two-pixel texture with nearest-neighbor filtering, checks a red pixel, and writes `frame.png` in the working directory.

```c
int main(void) {
    if (!mxvk_open_headless(320, 180))
        return 1;

    int sprite = mxvk_sprite_create(2, 1, "", "");
    int ok = sprite > 0 && mxvk_clear_color(24, 32, 64, 255)
        && mxvk_sprite_upload_hex(sprite, 2, 1, "ff0000ff00ff00ff")
        && mxvk_sprite_filter(sprite, 0)
        && mxvk_sprite_draw(sprite, 40, 40, 120, 80)
        && mxvk_present() == 1
        && mxvk_pixel(50, 50) == 0xff0000ffLL
        && mxvk_snapshot("frame.png");

    if (sprite > 0)
        mxvk_sprite_destroy(sprite);
    mxvk_close();
    return ok ? 0 : 1;
}
```

The [window demo](examples/mxvk/demo.c) shows a bounded windowed loop. The [image demo](examples/mxvk/image-demo.c) loads custom shaders and updates a time parameter as it draws each frame.
