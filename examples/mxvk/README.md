# MXVK graphics module for ls-c

An LS-C program opens one MXVK window, sets its clear color, and advances the
event and render loop one frame at a time. The demo animates the clear color for
240 frames. Escape or the window close button ends it early.

With MXVK checked out at `../MXVK`, configure from the MXParser root:

```sh
cmake -S . -B build/mxvk-demo -DWITH_MXVK_DEMO=ON
cmake --build build/mxvk-demo --target run-mxvk -j
```

Set `-DMXVK_SOURCE_DIR=/path/to/MXVK` to use a different checkout. The build
requires the MXVK development dependencies (SDL3, SDL3_ttf, Vulkan 1.4, `glslc`,
GLM, libpng, and zlib). Running the demo requires a graphical session and a
working Vulkan driver.

The Linux build places `libls-mxvk.so` and `mxvk.ls-h` beside `ls-c`. Load the
module by name to run any program using the imports:

```sh
./build/mxvk-demo/ls-c --module mxvk --print-result examples/mxvk/demo.c
```

| Function | Behavior |
| --- | --- |
| `mxvk_open(title, width, height)` | Opens the window with vsync. Returns `1` on success or `0` on failure. |
| `mxvk_clear_color(r, g, b, a)` | Sets the color for subsequent frames. Each channel is an integer from 0 to 255. Returns `1` on success or `0` on failure. |
| `mxvk_present()` | Processes window events and renders one frame when the window is ready. Returns `1` while running, `0` on a close request, or `-1` on error. |
| `mxvk_running()` | Returns `1` while the open window is running, otherwise `0`. |
| `mxvk_close()` | Releases the window and renderer. Safe to call again after cleanup. |

Call these functions on the main thread. After `mxvk_present()` reports a
close request or an error, call `mxvk_close()` before opening another window.
