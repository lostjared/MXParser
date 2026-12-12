# graphics module for ls-c

The `graphics` module provides one SDL3 window, a persistent 2D canvas, basic drawing and text, image textures, and keyboard and mouse input. Call it on the main thread. The CLI loads the declarations in [`graphics.ls-h`](examples/graphics/graphics.ls-h) with the module. Native C and C++ callers can use [`graphics.h`](examples/graphics/graphics.h).

## Build and run

With SDL3 3.2 or newer and libffi development files installed, run these commands from the repository root. PNG loading requires building against SDL 3.4 or newer. BMP works with SDL 3.2.

```sh
cmake -S . -B build/graphics -DWITH_NATIVE_MODULES=ON -DWITH_SDL3_DEMO=ON
cmake --build build/graphics --target ls-c ls-graphics
./build/graphics/ls-c --module graphics --run-program examples/graphics/demo.c
```

On Windows, use `ls-c.exe` from the selected build configuration directory. On every platform, keep the repository root as the working directory for the examples below so the relative image path resolves. Use `--module cstd,graphics` if your program also calls `cstd` functions.

## Window and drawing

The canvas starts opaque black with a white drawing color. Coordinates are in pixels from the top-left, with X to the right and Y down. Drawing functions accept finite floating-point coordinates. Rectangle dimensions must be nonnegative. Color channels must be integers from `0` to `255` and drawing uses alpha blending. The operations below return `1` on success and `0` on failure unless stated otherwise.

| Function | Behavior | Example |
| --- | --- | --- |
| `gfx_open(title, width, height)` | Opens a window and canvas with positive dimensions. A new open attempt with valid arguments releases the previous window, canvas, and images. | `gfx_open("Canvas", 640, 400)` |
| `gfx_close()` | Releases the window, canvas, and all loaded images, and resets input state. Safe to repeat. Returns `void`. | `gfx_close()` |
| `gfx_color(red, green, blue, alpha)` | Sets the color for clear, primitives, and text. | `gfx_color(70, 180, 240, 255)` |
| `gfx_clear()` | Replaces the entire canvas with the current color. | `gfx_clear()` after setting the background color |
| `gfx_point(x, y)` | Draws one point in the current color. | `gfx_point(20, 30)` |
| `gfx_line(x1, y1, x2, y2)` | Draws a line between two points in the current color. | `gfx_line(20, 30, 100, 30)` |
| `gfx_rect(x, y, width, height)` | Draws the outline of a rectangle with top-left corner `(x, y)`. | `gfx_rect(20, 40, 80, 40)` |
| `gfx_fill_rect(x, y, width, height)` | Fills a rectangle with top-left corner `(x, y)`. | `gfx_fill_rect(24, 44, 72, 32)` |
| `gfx_text(x, y, text)` | Draws a string at `(x, y)` in SDL's small built-in debug font using the current color. | `gfx_text(20, 90, "Score: 10")` |
| `gfx_present()` | Copies the canvas to the window. The canvas contents persist for later draws and presentations. Poll separately to process input. | `gfx_present()` after drawing |
| `gfx_message(title, message)` | Shows a modal information dialog associated with the open window. The call returns after the dialog is dismissed or fails. | `gfx_message("Game over", "Press OK to continue.")` |

## Images

Image IDs belong to the current window. Closing the window releases all of its images. An ID stays invalid after it has been freed or after reopening.

| Function | Behavior | Example |
| --- | --- | --- |
| `gfx_image_load(filename)` | Loads a BMP or PNG into a texture. Returns a positive image ID or `0` on failure. Relative paths resolve from the working directory. | `int image = gfx_image_load("examples/graphics/checker.bmp")` |
| `gfx_image_draw(image, x, y, width, height)` | Draws the image at `(x, y)`, scaling it to the requested size. Each zero dimension independently uses the corresponding source dimension. Returns `1` on success or `0` on failure. | `gfx_image_draw(image, 160, 40, 0, 64)` |
| `gfx_image_width(image)` | Returns the original width in pixels, or `0` for an invalid ID. | `int width = gfx_image_width(image)` |
| `gfx_image_height(image)` | Returns the original height in pixels, or `0` for an invalid ID. | `int height = gfx_image_height(image)` |
| `gfx_image_free(image)` | Releases the texture and invalidates the ID. Returns `1` on success or `0` for an invalid ID. Pixels already drawn remain on the canvas. | `gfx_image_free(image)` |

## Events and timing

Call `gfx_poll()` repeatedly each frame until it returns `0`, and read event data immediately after the corresponding event. Getters retain their last values until an event updates them. The mouse button getter is updated by button events and the coordinates are updated by motion and button events.

| Function | Behavior | Example |
| --- | --- | --- |
| `gfx_poll()` | Processes SDL events and returns one supported event code. Returns `0` when there is no supported event pending or `-1` when there is no open window. | `while ((event = gfx_poll()) > 0) { /* handle event */ }` |
| `gfx_running()` | Returns `1` if the window is open and no quit request has been processed, otherwise `0`. | `while (gfx_running()) { /* poll and draw */ }` |
| `gfx_key()` | Returns the SDL keycode from the last key-down or key-up event, initially `0`. Use character codes for letter keys and `27` for Escape. | `event == 2 && gfx_key() == 27` |
| `gfx_key_repeat()` | Returns `1` for an OS auto-repeat keyboard event, otherwise `0`. | `event == 2 && !gfx_key_repeat()` |
| `gfx_key_down(key)` | Reports whether the given SDL keycode is currently held after polling. Returns `1` if held, otherwise `0`. | `if (gfx_key_down('d')) x += 3;` |
| `gfx_mouse_x()` | Returns the last event's horizontal mouse position as an integer, initially `0`. | `int x = gfx_mouse_x()` |
| `gfx_mouse_y()` | Returns the last event's vertical mouse position as an integer, initially `0`. | `int y = gfx_mouse_y()` |
| `gfx_mouse_button()` | Returns the button from the last press or release, initially `0`. Left is `1`, middle is `2`, and right is `3`. | `event == 5 && gfx_mouse_button() == 1` |
| `gfx_delay(milliseconds)` | Sleeps for a nonnegative number of milliseconds. Returns `1`, or `0` for a negative argument. | `gfx_delay(16)` |
| `gfx_ticks()` | Returns SDL's monotonic elapsed milliseconds as `unsigned long long`. Subtract two readings to measure elapsed time. | `unsigned long long start = gfx_ticks()` |

| `gfx_poll()` code | Event |
| --- | --- |
| `-1` | No window is open |
| `0` | No supported event pending |
| `1` | Quit or window close request. `gfx_running()` becomes `0`. |
| `2` | Key down |
| `3` | Key up |
| `4` | Mouse motion |
| `5` | Mouse button down |
| `6` | Mouse button up |

## Example — draw on a persistent canvas

Save this as `canvas.c` and run `ls-c --module graphics --instructions 0 --run-program canvas.c` with the build's executable. The checker texture is drawn and freed once. Left clicks add marks to the canvas, and Escape or a close request exits. The five-second limit keeps the example runnable without input.

```c
int main(void) {
    if (!gfx_open("Click to draw", 320, 180))
        return 1;

    int image = gfx_image_load("examples/graphics/checker.bmp");
    int ok = image > 0 && gfx_color(22, 30, 44, 255) && gfx_clear()
        && gfx_image_draw(image, 16, 32, 64, 64);
    if (image > 0)
        gfx_image_free(image);

    ok = ok && gfx_color(255, 220, 100, 255)
        && gfx_text(16, 12, "Left click to draw. Esc exits.") && gfx_present();
    unsigned long long start = gfx_ticks();
    int done = 0;
    while (ok && !done && gfx_running() && gfx_ticks() - start < 5000) {
        int event;
        while ((event = gfx_poll()) > 0) {
            if (event == 1 || (event == 2 && gfx_key() == 27)) {
                done = 1;
                break;
            }
            if (event == 5 && gfx_mouse_button() == 1) {
                ok = gfx_fill_rect(gfx_mouse_x(), gfx_mouse_y(), 5, 5) && gfx_present();
                if (!ok)
                    break;
            }
        }
        if (event < 0)
            ok = 0;
        if (ok && !done)
            gfx_delay(16);
    }
    gfx_close();
    return ok ? 0 : 1;
}
```

The [graphics demo](examples/graphics/demo.c) uses held A/D keys to animate a rectangle. [Tetris](examples/graphics/tetris.md) and [Columns](examples/graphics/columns.md) show longer game loops.
