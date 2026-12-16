# MXVK graphics module for ls-c

An ls-c program can open one MXVK window or a surface-free Vulkan renderer. It
can draw sprites, text, and 3D models, use SPIR-V shaders, and capture rendered
frames. The window demo animates the clear color for 240 frames. Escape or the
window close button ends it early.

With MXVK checked out at `../MXVK`, configure from the MXParser root:

```sh
cmake -S . -B build/mxvk-demo -DWITH_MXVK_DEMO=ON
cmake --build build/mxvk-demo --target run-mxvk -j
```

Set `-DMXVK_SOURCE_DIR=/path/to/MXVK` to use a different checkout. The build
requires the MXVK development dependencies (SDL3, SDL3_ttf, Vulkan 1.4, `glslc`,
GLM, libpng, and zlib). Running the demo requires a graphical session and a
working Vulkan driver.

Run the image example with `cmake --build build/mxvk-demo --target run-mxvk-image`.
It compiles `shaders/image.vert` and `shaders/image.frag` to SPIR-V and copies
them alongside `data/image.png` into the build's `data` directory. The example
fits the PNG inside the window and samples it in the fragment shader.
`image.frag` can use `sprite.time` for elapsed seconds since the render loop
started. The demo updates it with `mxvk_ticks()` and `mxvk_sprite_params()`
before each draw. Press Escape or click the window's close button to exit.

To run the example directly from the repository root, compile both shaders
before launching it. Rerun the corresponding `glslc` command after editing a
shader, then restart the demo to see the change.

```sh
glslc examples/mxvk/shaders/image.vert -o examples/mxvk/data/image.vert.spv
glslc examples/mxvk/shaders/image.frag -o examples/mxvk/data/image.frag.spv
ls-c -m cstd,mxvk --instructions 0 -r examples/mxvk/image-demo.c
```

`--instructions 0` lets the demo render indefinitely by disabling the interpreter's instruction limit.

The demo looks for `data/image.png` in the working directory and then next to
`image-demo.c`. Both SPIR-V files must be in the same `data` directory as the
image.

## In-window console

Run [console-demo.c](console-demo.c) with the MXVK console demo's animated
background and font.

```sh
cmake --build build/mxvk-demo --target run-mxvk-console
```

Press F3 to toggle the console. Escape hides it when open and exits when
hidden. The console supports `help`, `clear`, `echo`, `about`, `quit`, and
`exit`. Other lines are evaluated as ls-C. Use `eval <source>` to explicitly
submit a script, including one that starts with a command name. For example,
enter `int count = 0;` and then `++count`, or change the window title with
`mxvk_window_title("Scripted title");`.

Left-click and drag across console output or the current prompt to highlight
text. Right-click to copy the selection to the clipboard and clear the highlight.
Press Ctrl+V or Shift+Insert to paste at the cursor. The console keeps pasted
line breaks in the input and waits for Enter before submitting.

Like the terminal REPL, the console shows a `...` prompt when a brace,
parenthesis, bracket, or block comment is still open. Once the code is complete,
submit a blank line to run it. Press Ctrl+C or enter `:cancel` to discard
unfinished input.

The translucent console leaves a narrow margin around the window. Scripts can
read from it with `cstd_scanf`, `cstd_getchar`, `cstd_fscanf(stdin, ...)`, or
`cstd_fgets(..., stdin)`.
Enter submits a line at the `stdin>` prompt. Ctrl+D sends EOF and Ctrl+C
interrupts the script. The window keeps updating during interpreted loops and
while waiting for console input. Try entering this script, then type a number
and press Enter:

```c
{ int n; cstd_printf("Number? "); if (cstd_scanf("%d", &n) == 1) cstd_printf("You entered %d\n", n); }
```

The CMake target compiles the original demo shaders and stages them with the
PNG and font under `console-demo/data` in the build directory. The demo checks
for `console-demo/data` in the working directory, then beside `console-demo.c`.
To use the bundled assets from the repository root, run:

```sh
ls-c -m cstd,mxvk -r examples/mxvk/console-demo.c --instructions 0
```

Pass `-p PATH` after `--` to use another asset root containing a `data`
directory. The demo also accepts `-r WIDTHxHEIGHT`, `-f` for fullscreen, and
`--enable-vsync`.

Pass `--image PNG` to replace the bundled `background.png`. Pass
`--shaders DIRECTORY` to load a shader pack in the same format as the video
demo. Press **Shift+Up** for the next shader or **Shift+Down** for the previous
one with the console open or closed. The list wraps in filename order, and the
window title shows the selected shader.

```sh
ls-c -m cstd,mxvk -r examples/mxvk/console-demo.c --instructions 0 -- --image "images/my background.png" --shaders shaders
```

The console starts at 20 pt. Set the starting size with `--font-size POINTS`
after `--`, or press F3 and enter `font-size POINTS` to resize the open console.
Both accept whole numbers from 1 to 128. For example:

```sh
ls-c -m cstd,mxvk -r examples/mxvk/console-demo.c --instructions 0 -- --font-size 28
```

## Circuit Stack

Circuit Stack is a single-player falling-block game with a 12-by-18 board,
three- to five-cell pieces, and a rotatable Vulkan playfield. It uses the MXVK
Tetris example's block textures and background. Consecutive
line clears build a scoring chain. The best score is saved beside
`circuit-stack.c` when that directory is writable.

Build and play with `cmake --build build/mxvk-demo --target run-mxvk-circuit-stack`.
In MasterX, open mXTerm from the install directory and enter
`run("examples/mxvk/circuit-stack.c");`.

Press **Enter** to start, **Left/Right** to move, **Down** to drop faster,
**Up/X** or **Z** to rotate, **Space** to hard drop, and **C** to hold.
Use **A/D** to orbit sideways, **W/S** to orbit vertically, and **Q/E** to roll.
All three axes allow full turns. Use **Page Up/Page Down** to zoom and **V** to
reset the view. **P** pauses, **R** restarts, and **Escape** quits.

## Darkside prism

Run the [ls-C port](darkside.c) of MXVK's Python Darkside example with:

```sh
cmake --build build/mxvk-demo --target run-mxvk-darkside
```

The target compiles the original Darkside shaders from the MXVK checkout and
stages them with the meshes and font in `darkside/data` beside ls-c. The example
draws a spinning translucent prism, its split rainbow beam, and a shifting
gradient applied as a post-processing pass.

Drag with the left mouse button to orbit, scroll to zoom, and press Escape to
quit. To pass options, build `ls-c`, `cstd`, and `ls-mxvk-darkside-assets`, then
run from the directory containing the executable:

```sh
./ls-c -m cstd,mxvk --instructions 0 -r /path/to/MXParser/examples/mxvk/darkside.c -- -r 1280x720 --enable-vsync
```

Use `-p` or `--path` to select an asset root containing the `data` directory,
`-i` or `--input` (or a positional path) to load a different OBJ or MXMOD,
and `-f` or `--fullscreen` to start fullscreen.

In the MasterX mXTerm, change to the installed `examples/mxvk` directory
and enter `run("darkside.c");`. The script loads `cstd` and `mxvk` and looks
for `darkside/data` beside its source, then in the process working directory.
The standalone `ls-c` runner also reads the script's module directives.

CUDA interop defaults to `-DWITH_CUDA=AUTO` and uses the CUDA toolkit and
OpenCV when both are found. Use `-DCV=ON` for OpenCV camera and video input.
Audio and recording default to `-DWITH_MIXER=AUTO` and
`-DWITH_MXWRITE=AUTO`, which look for SDL3_mixer and FFmpeg development
packages. The latter uses pkg-config for MXVK's FFmpeg discovery. An existing
build can switch cached `OFF` settings back to `AUTO`. On Windows, the
runtime DLLs for enabled dependencies must be available to ls-c.

The Linux build places `libls-mxvk.so` and `mxvk.ls-h` beside `ls-c`. Load the
module by name to run any program using the imports:

```sh
./build/mxvk-demo/ls-c --module mxvk --print-result examples/mxvk/demo.c
```

## Play a video file or camera

Build with `-DCV=ON` for OpenCV capture. The demo uses the same animated image
shaders for file and camera frames, including frames saved to an output file.
It looks for `image.vert.spv` and `image.frag.spv` together in the working
directory's `data` folder, then in `data` beside `video-demo.c`. Run from the
CMake build directory to use the compiled shaders there, or run the two
`glslc` commands above to place them beside the demo. Pass the source after `--`.

```sh
ls-c -m cstd,mxvk --instructions 0 -r examples/mxvk/video-demo.c -- "clips/my video.mp4"
ls-c -m cstd,mxvk --instructions 0 -r examples/mxvk/video-demo.c -- 0
```

Pass `--shaders` and a directory after the video source to browse Vulkan
fragment shaders. **Up** selects the next shader and **Down** selects the
previous one. The list wraps in filename order and the current filename is
shown in the window title. The selected shader also applies to recorded frames.

```powershell
ls-c -m cstd,mxvk --instructions 0 -r examples/mxvk/video-demo.c -- "clips/my video.mp4" --shaders "C:\Users\lostj\mxvk-install\shaders\vulkan\vk_shaders"
```

The demo loads `.frag.spv` files from the directory or its `.acmxvk-build`
subdirectory. It compiles a `.frag` on first selection if there is no compiled
file. For on-demand compilation, put the Vulkan SDK's `glslc` on `PATH`. The
demo uses the directory's `sprite.vert.spv` or `sprite.vert` if present, with
MXVK's sprite vertex shader as the default. The effects receive the video
texture, frame history, time, resolution, and mouse state. Audio-reactive
effects receive silent audio inputs.

A source made entirely of digits selects a zero-based camera index. Use a path
such as `./0` for a numeric filename. File playback uses the reported frame
rate, with a 30 fps fallback. The demo plays video without audio and exits at
the end of a file, on Escape, or when the window closes.

## Write sprite frames with MXWrite

Build with `-DWITH_MXWRITE=ON` to require FFmpeg-backed output. Add an output
path to the playback demo to save the rendered video sprite while it plays.
The optional arguments are FPS, FFmpeg encoder name, and one quoted string of
encoder options.

```sh
ls-c -m cstd,mxvk --instructions 0 -r examples/mxvk/video-demo.c -- \
    input.mp4 output.mp4 29.97 libx264 "-preset fast -crf 20"
```

If omitted, the output FPS comes from the source and MXWrite selects the
encoder. Output FPS sets the timing of the written frames. The demo submits
each rendered frame once, so changing the output FPS changes playback speed
in the saved file. The demo uses the window's canvas size for recording and
fits the sprite inside it.

To record your own sprite animation, queue each sprite draw as usual.
Start with `mxvk_record_start_options(path, fps, codec, encoder_options, 1)`
and call `mxvk_record_present()` for each frame you want written. Use
`mxvk_present()` for preview frames and call `mxvk_record_stop()` to finalize
the file. Each encoded frame contains the rendered canvas, including sprite
shaders and any other scene content you draw. Headless renderers can use the
same API, without OpenCV, to encode generated sprite frames.

## API

The full signatures are in [mxvk.ls-h](mxvk.ls-h). Call the API from the
main thread. Open a renderer before creating resources, queue drawing for each
frame, and call `mxvk_present()` to process events and render. It returns
`1` while running, `0` after a close request, or `-1` on error.
`mxvk_close()` releases the renderer and its resources and is safe to repeat.
Sprite, model, and capture functions return positive handles on creation and
`0` on failure. A destroyed handle stays invalid after reopening.

| Feature | Functions and behavior |
| --- | --- |
| Renderer | `mxvk_open` opens a resizable vsynced window. `mxvk_open_window` accepts fullscreen and vsync flags. `mxvk_open_headless` renders without a display. Set the clear color with 0–255 RGBA channels. `mxvk_width` and `mxvk_height` report the render extent after targets have been created. `mxvk_render_size` changes the headless extent or requests a fixed render extent for windowed post-processing. |
| Input | After presenting, `mxvk_key` and `mxvk_mouse_button` return and consume the most recent press. `mxvk_key_down` queries SDL keycode state. `mxvk_mouse_x` and `mxvk_mouse_y` report the pointer position. Gamepad buttons and axes use SDL3's mapped indices and axis values. |
| 2D sprites | Load PNGs with `mxvk_sprite_load` or allocate a texture with `mxvk_sprite_create`. Pass empty shader paths for the built-in pipeline. Draw into a rectangle or with scale and rotation in radians. Fill a texture with one color or upload an RGBA8 image as eight hex digits per pixel in row order, with no prefix or separators. |
| Sprite texture layers | `mxvk_sprite_load_layers(sprite, directory, filenames, fragment_shader)` loads a newline-separated list of 1 to 256 equally sized PNGs in layer order as RGBA8 and then applies the optional fragment shader. Create the sprite with the default shader first. The call replaces the history texture at set 0, binding 2 (`sampler2DArray`) and returns 1 on success or 0 on failure. |
| Text | Choose a TTF font with `mxvk_font` or set the bundled font size with `mxvk_font_default`. Measure UTF-8 text with `mxvk_text_width` and `mxvk_text_height`, and queue it with `mxvk_text`. The preview text API draws a window overlay excluded from frame readback. Builds and installs include a font alongside the default SPIR-V shaders in the executable's `data` directory. |
| 3D | Set a Y-up perspective camera with `mxvk_camera`, using degrees for its field of view. Billboard sprites use `mxvk_sprite3d_*` and accept empty shader paths for the default shaders. `mxvk_model_load` accepts MXVK mesh formats such as OBJ and MXMOD plus two compatible SPIR-V model shaders and optional texture paths. `mxvk_model_draw` submits one transform per model per frame, with rotations in radians. |
| Shaders | Set per-draw shader parameters with `mxvk_sprite_params` or attach a full-frame fragment shader with `mxvk_post_shader`. `mxvk_post_params`, `mxvk_post_time`, and `mxvk_post_clear` control that effect. Use SPIR-V shaders that match MXVK's sprite, model, or post-processing interface as appropriate. |
| Readback | `mxvk_snapshot` saves a rendered frame as PNG. With readback enabled, `mxvk_pixel` returns the latest available pixel as `0xRRGGBBAA` or `-1` if unavailable or out of bounds. Readback is enabled by default in headless mode. Windowed readback may lag the current frame. |
| Capture | With `mxvk_has_capture()` true, open a video file or camera, then use `mxvk_capture_read` to upload its next frame into a sprite. A return of `0` means that no frame was read. `mxvk_capture_get` accepts OpenCV `CAP_PROP_*` IDs. MXVK selects the CUDA path when the device and image support it. `mxvk_has_cuda()` reports build support. |
| Audio | With `mxvk_has_audio()` true, use `mxvk_audio_load` and `mxvk_audio_play` with a matching music flag. IDs and playback results are nonnegative on success. A loop count of `0` plays once, and `-1` loops. |
| Recording | With `mxvk_has_recording()` true, `mxvk_record_start` records every presented frame. `mxvk_record_start_options` also accepts FFmpeg-style encoder options and a manual flag. Pass an empty codec for automatic selection. In manual mode `mxvk_record_present` selects frames for encoding and has the same return values as `mxvk_present`. Keep the render size fixed until `mxvk_record_stop` finalizes the file. Closing the renderer also finalizes an active recording. |

## Render a PNG without opening a window

```c
int main(void) {
    if (!mxvk_open_headless(320, 180))
        return 1;
    mxvk_clear_color(24, 32, 64, 255);
    int sprite = mxvk_sprite_create(1, 1, "", "");
    int ok = sprite && mxvk_sprite_fill(sprite, 255, 130, 40, 255)
        && mxvk_sprite_draw(sprite, 40, 40, 120, 80)
        && mxvk_present() == 1 && mxvk_snapshot("frame.png");
    mxvk_close();
    return ok ? 0 : 1;
}
```

Save the example as `frame.c` and run `ls-c --module mxvk --print-result frame.c`.
