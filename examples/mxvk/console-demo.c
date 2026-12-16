using cstd;
using mxvk;

int console_demo_font_size(const char *text) {
    text += cstd_strspn(text, " \t");
    unsigned long long digits = cstd_strspn(text, "0123456789");
    if (!digits || text[digits + cstd_strspn(text + digits, " \t")])
        return 0;

    long long size = cstd_strtoll(text, 10);
    return size >= 1 && size <= 128 ? (int)size : 0;
}

void console_demo_submit(const char *line, char *source, unsigned long capacity, int background) {
    const char *text = line + cstd_strspn(line, " \t\r\n");
    int continuing = source[0] != '\0';
    if (continuing && cstd_strncmp(text, ":cancel", 7) == 0 &&
        !text[7 + cstd_strspn(text + 7, " \t\r\n")]) {
        source[0] = '\0';
        mxvk_console_wait_for_source(source, 0, 1);
        return;
    }

    unsigned long used = (unsigned long)cstd_strlen(source);
    int written = cstd_snprintf(source + used, capacity - used, "%s\n", line);
    if (written < 0 || (unsigned long)written >= capacity - used) {
        source[0] = '\0';
        mxvk_console_wait_for_source(source, 0, 1);
        mxvk_console_print("Console source is too long.");
        return;
    }

    int status = mxvk_console_wait_for_source(source, continuing, !text[0]);
    if (status > 0)
        return;
    if (status < 0 || !mxvk_console_eval(source, background))
        mxvk_console_print("Could not start console evaluation.");
    source[0] = '\0';
}

int console_demo_command(char *line, char *pending, unsigned long capacity, int background) {
    if (pending[0]) {
        console_demo_submit(line, pending, capacity, background);
        return 1;
    }

    char *command = line + cstd_strspn(line, " \t");
    unsigned long long length = cstd_strcspn(command, " \t");
    char *arguments = command + length;
    arguments += cstd_strspn(arguments, " \t");

    if (length == 0)
        return 1;
    if (length == 4 && cstd_strncmp(command, "help", length) == 0) {
        mxvk_console_print("help, clear, echo <text>, about, font-size <points>, quit, exit");
        mxvk_console_print("Enter ls-C code directly or use eval <source>.");
        mxvk_console_print("At the ... prompt, submit a blank line after the code is complete. Use :cancel or Ctrl+C to discard it.");
        mxvk_console_print("Enter submits input. Ctrl+C interrupts a running script. Ctrl+D sends EOF.");
        mxvk_console_print("Left-click and drag to select text. Right-click to copy the selection.");
        mxvk_console_print("Ctrl+V or Shift+Insert pastes clipboard text at the cursor.");
    } else if (length == 4 && cstd_strncmp(command, "echo", length) == 0) {
        mxvk_console_print(arguments);
    } else if (length == 5 && cstd_strncmp(command, "about", length) == 0) {
        mxvk_console_print("console_demo: MXVK Vulkan console sample.\n(C) 2026 LostSideDead Software");
    } else if (length == 9 && cstd_strncmp(command, "font-size", length) == 0) {
        int size = console_demo_font_size(arguments);
        if (!size) {
            mxvk_console_print("Usage: font-size <points from 1 to 128>");
        } else if (mxvk_console_set_font_size(size)) {
            char message[64];
            cstd_snprintf(message, sizeof(message), "Console font size set to %d pt.", size);
            mxvk_console_print(message);
        } else {
            mxvk_console_print("Could not change the console font size.");
        }
    } else if (length == 4 &&
               (cstd_strncmp(command, "quit", length) == 0 || cstd_strncmp(command, "exit", length) == 0)) {
        return 0;
    } else {
        const char *source = length == 4 && cstd_strncmp(command, "eval", length) == 0 ? arguments : line;
        console_demo_submit(source, pending, capacity, background);
    }
    return 1;
}

int console_demo_read(char *line, unsigned long capacity) {
    unsigned long length = 0;
    int byte = mxvk_console_read();
    if (byte < 0)
        return byte == -2 ? -2 : 0;
    while (byte > 0) {
        if (length < capacity - 1)
            line[length] = (char)byte;
        ++length;
        byte = mxvk_console_read();
    }
    if (length >= capacity)
        return -1;
    line[length] = '\0';
    return 1;
}

int console_demo_asset(char *path, unsigned long capacity, const char *root, const char *name) {
    int length = cstd_snprintf(path, capacity, "%s/data/%s", root, name);
    if (length < 0 || (unsigned long)length >= capacity)
        return 0;

    unsigned long long file = cstd_fopen(path, "rb");
    if (!file)
        return 0;
    cstd_fclose(file);
    return 1;
}

int console_demo_assets(const char *root, char *image, char *vertex, char *fragment,
                        char *font, unsigned long capacity) {
    return (!image || console_demo_asset(image, capacity, root, "background.png")) &&
           (!vertex || (console_demo_asset(vertex, capacity, root, "sprite.vert.spv") &&
                        console_demo_asset(fragment, capacity, root, "background_pulse.frag.spv"))) &&
           console_demo_asset(font, capacity, root, "font.ttf");
}

int main(int argc, char **argv) {
    const char *root = 0;
    const char *image_path = 0;
    const char *shader_directory = 0;
    int width = 1280;
    int height = 720;
    int fullscreen = 0;
    int vsync = 0;
    int font_size = 20;
    for (int i = 1; i < argc; ++i) {
        const char *option = argv[i];
        if (cstd_strcmp(option, "-h") == 0 || cstd_strcmp(option, "--help") == 0) {
            cstd_puts("console-demo.c [-p PATH] [-r WIDTHxHEIGHT] [-f] [--enable-vsync] [--font-size POINTS] [--image PNG] [--shaders DIRECTORY]");
            cstd_puts("With --shaders, press Shift+Up for the next shader or Shift+Down for the previous shader.");
            return 0;
        }
        if ((cstd_strcmp(option, "-p") == 0 || cstd_strcmp(option, "--path") == 0) && i + 1 < argc)
            root = argv[++i];
        else if (cstd_strcmp(option, "--image") == 0 && i + 1 < argc && argv[i + 1][0])
            image_path = argv[++i];
        else if (cstd_strcmp(option, "--shaders") == 0 && i + 1 < argc && argv[i + 1][0])
            shader_directory = argv[++i];
        else if ((cstd_strcmp(option, "-r") == 0 || cstd_strcmp(option, "--resolution") == 0) && i + 1 < argc) {
            char extra;
            if (cstd_sscanf(argv[++i], "%dx%d%c", &width, &height, &extra) != 2 || width <= 0 || height <= 0) {
                cstd_puts("Expected a positive WIDTHxHEIGHT for --resolution.");
                return 2;
            }
        } else if (cstd_strcmp(option, "--font-size") == 0) {
            if (i + 1 == argc || !(font_size = console_demo_font_size(argv[++i]))) {
                cstd_puts("Expected a font size from 1 to 128 for --font-size.");
                return 2;
            }
        } else if (cstd_strcmp(option, "-f") == 0 || cstd_strcmp(option, "--fullscreen") == 0)
            fullscreen = 1;
        else if (cstd_strcmp(option, "--enable-vsync") == 0)
            vsync = 1;
        else {
            cstd_printf("Unknown or incomplete option: %s\n", option);
            return 2;
        }
    }

    char image[4096], vertex[4096], fragment[4096], font[4096];
    char *default_image = image_path ? 0 : image;
    char *default_vertex = shader_directory ? 0 : vertex;
    if (root) {
        if (!console_demo_assets(root, default_image, default_vertex, fragment, font, sizeof(image))) {
            cstd_printf("Could not open all console assets under %s/data.\n", root);
            return 2;
        }
    } else if (!console_demo_assets("console-demo", default_image, default_vertex, fragment, font, sizeof(image))) {
        const char *source = argc > 0 ? argv[0] : "";
        long long slash = cstd_strrchr_index(source, '/');
        long long backslash = cstd_strrchr_index(source, '\\');
        int directory_length = (int)((slash > backslash ? slash : backslash) + 1);
        char source_root[4096];
        int length = cstd_snprintf(source_root, sizeof(source_root), "%.*sconsole-demo", directory_length, source);
        if (!directory_length || length < 0 || (unsigned long)length >= sizeof(source_root) ||
            !console_demo_assets(source_root, default_image, default_vertex, fragment, font, sizeof(image))) {
            cstd_puts("Could not open all assets in console-demo/data in the working directory or beside console-demo.c. Pass --path to use another asset root.");
            return 2;
        }
    }

    if (!mxvk_open_window("MXVK Console Demo", width, height, fullscreen, vsync))
        return 1;
    if (!image_path)
        image_path = image;
    int background = shader_directory ? mxvk_console_background_load(image_path, shader_directory)
                                      : mxvk_sprite_load(image_path, vertex, fragment);
    if (!background) {
        cstd_puts("Could not load the console background.");
        mxvk_close();
        return 2;
    }
    if (!mxvk_font(font, 20) || !mxvk_console_attach(font, font_size, "mxvk> ")) {
        mxvk_close();
        return 2;
    }
    mxvk_console_print("Press F3 to open or close the console.");
    if (shader_directory)
        mxvk_console_print("Press Shift+Up or Shift+Down to change the background shader.");
    mxvk_console_print("Type help for commands, or enter ls-C code.");

    unsigned long long start = mxvk_ticks();
    int result = 0;
    char line[4096];
    char pending[65536];
    pending[0] = '\0';
    while (mxvk_running()) {
        width = mxvk_width();
        height = mxvk_height();
        float elapsed = (float)(mxvk_ticks() - start) / 1000.0f;
        if (width > 0 && height > 0 &&
            !mxvk_console_background_draw(background, elapsed, width, height)) {
            result = 3;
            break;
        }
        if (!mxvk_console_visible()) {
            mxvk_text("MXVK Console Demo", 14, 12, 255, 255, 255, 255);
            mxvk_text("Press F3 to toggle the console. Press Escape to quit when it is hidden.",
                      14, 38, 180, 180, 220, 255);
            if (shader_directory)
                mxvk_text("Press Shift+Up or Shift+Down to change the background shader.",
                          14, 64, 180, 180, 220, 255);
        }
        int presented = mxvk_present();
        if (presented <= 0) {
            result = presented < 0 ? 3 : 0;
            break;
        }
        int read;
        while (mxvk_running() && (read = console_demo_read(line, sizeof(line))) != 0) {
            if (read == -2) {
                pending[0] = '\0';
            } else if (read < 0) {
                pending[0] = '\0';
                mxvk_console_wait_for_source(pending, 0, 1);
                mxvk_console_print("Console command is too long.");
            } else if (!console_demo_command(line, pending, sizeof(pending), background)) {
                mxvk_close();
                return 0;
            }
        }
    }
    mxvk_close();
    return result;
}
