using cstd;
using mxvk;

struct DarksideOptions {
    const char *asset_root;
    const char *model;
    int width;
    int height;
    int fullscreen;
    int vsync;
};

void darkside_usage(void) {
    cstd_puts("Usage: darkside.c [MODEL | -i MODEL] [-p ASSET_ROOT] [-r WIDTHxHEIGHT] [-f] [--enable-vsync]");
}

int darkside_options(struct DarksideOptions *options, int argc, char **argv) {
    const char *positional_model = "";
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (!cstd_strcmp(arg, "-h") || !cstd_strcmp(arg, "--help"))
            return 0;
        if (!cstd_strcmp(arg, "-f") || !cstd_strcmp(arg, "--fullscreen")) {
            options->fullscreen = 1;
        } else if (!cstd_strcmp(arg, "--enable-vsync")) {
            options->vsync = 1;
        } else if (!cstd_strcmp(arg, "-p") || !cstd_strcmp(arg, "--path")) {
            if (++i == argc || !argv[i][0])
                return -1;
            options->asset_root = argv[i];
        } else if (!cstd_strcmp(arg, "-i") || !cstd_strcmp(arg, "--input")) {
            if (++i == argc || !argv[i][0])
                return -1;
            options->model = argv[i];
        } else if (!cstd_strcmp(arg, "-r") || !cstd_strcmp(arg, "--resolution")) {
            long long width;
            long long height;
            char extra;
            if (++i == argc || cstd_sscanf(argv[i], "%10lld%*1[xX]%10lld%c", &width, &height, &extra) != 2 ||
                width <= 0 || height <= 0 || width > 2147483647LL || height > 2147483647LL)
                return -1;
            options->width = (int)width;
            options->height = (int)height;
        } else {
            if (!arg[0] || arg[0] == '-' || positional_model[0])
                return -1;
            positional_model = arg;
        }
    }
    if (!options->model[0])
        options->model = positional_model;
    return 1;
}

int darkside_asset(char *path, unsigned long capacity, const char *root, const char *name) {
    int length = cstd_snprintf(path, capacity, "%s/data/%s", root, name);
    if (length < 0 || (unsigned long)length >= capacity) {
        cstd_printf("Darkside asset path is too long: %s/data/%s\n", root, name);
        return 0;
    }
    unsigned long long file = cstd_fopen(path, "rb");
    if (!file) {
        cstd_printf("Could not open %s. Build ls-mxvk-darkside-assets or pass --path.\n", path);
        return 0;
    }
    cstd_fclose(file);
    return 1;
}

float darkside_clamp(float value, float low, float high) {
    return value < low ? low : (value > high ? high : value);
}

int darkside_loop(int beam, int prism) {
    const char *title = "ls-C Prism";
    int title_width = mxvk_text_width(title);
    const float radians_per_degree = 0.01745329252f;
    float yaw_degrees = 0.0f;
    float pitch_degrees = 0.0f;
    float distance = 5.35f;
    float last_x = 0.0f;
    float last_y = 0.0f;
    int dragging = 0;
    unsigned long long start = mxvk_ticks();

    while (mxvk_running()) {
        float x = mxvk_mouse_x();
        float y = mxvk_mouse_y();
        int held = mxvk_mouse_button_down(1);
        if (dragging && held) {
            yaw_degrees += (x - last_x) * 0.35f;
            pitch_degrees = darkside_clamp(pitch_degrees + (y - last_y) * 0.35f, -55.0f, 55.0f);
        }
        last_x = x;
        last_y = y;
        dragging = held;
        distance = darkside_clamp(distance - 0.35f * mxvk_mouse_wheel_y(), 2.0f, 10.0f);

        float elapsed = (float)(mxvk_ticks() - start) / 1000.0f;
        float spin = elapsed * 0.55f;
        float yaw = yaw_degrees * radians_per_degree;
        float pitch = pitch_degrees * radians_per_degree;
        float horizontal = distance * (float)cstd_cos(pitch);
        float eye_x = horizontal * (float)cstd_sin(yaw);
        float eye_y = 0.35f + distance * (float)cstd_sin(pitch);
        float eye_z = horizontal * (float)cstd_cos(yaw);
        int title_x = (mxvk_width() - title_width) / 2;
        if (!mxvk_camera(eye_x, eye_y, eye_z, 0.0f, 0.35f, 0.0f, 48.0f, 0.1f, 100.0f) ||
            !mxvk_model_params(beam, elapsed, spin, 1.0f, 1.0f) ||
            !mxvk_model_draw(beam, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f) ||
            !mxvk_model_params(prism, elapsed, 0.0f, 0.0f, 0.42f) ||
            !mxvk_model_draw(prism, 0.0f, 0.0f, 0.0f, 0.0f, spin, 0.0f, 1.18f) ||
            !mxvk_text(title, title_x > 0 ? title_x : 0, 24, 255, 255, 255, 255) ||
            mxvk_present() < 0)
            return 3;
    }
    return 0;
}

int darkside_default_root(char *root, unsigned long capacity, const char *argv0) {
    char font[4096];
    unsigned long long local_font = cstd_fopen("data/font.ttf", "rb");
    if (local_font) {
        cstd_fclose(local_font);
        if (capacity < 2)
            return 0;
        root[0] = '.';
        root[1] = '\0';
        return 1;
    }
    long long slash = cstd_strrchr_index(argv0, '/');
    long long backslash = cstd_strrchr_index(argv0, '\\');
    long long directory_length = 1 + (slash > backslash ? slash : backslash);
    if ((unsigned long long)directory_length >= capacity)
        return 0;

    int length = directory_length > 0
        ? cstd_snprintf(root, capacity, "%.*s", (int)directory_length, argv0)
        : cstd_snprintf(root, capacity, ".");
    if (length < 0 || (unsigned long)length >= capacity)
        return 0;
    if (directory_length > 0) {
        length = cstd_snprintf(font, sizeof(font), "%s/data/font.ttf", root);
        if (length >= 0 && (unsigned long)length < sizeof(font)) {
            unsigned long long file = cstd_fopen(font, "rb");
            if (file) {
                cstd_fclose(file);
                return 1;
            }
        }
    }
    // Source checkouts and older SDKs keep Darkside assets in darkside/data.
    length = cstd_snprintf(root, capacity, "%.*sdarkside", (int)directory_length, argv0);
    if (length < 0 || (unsigned long)length >= capacity)
        return 0;
    length = cstd_snprintf(font, sizeof(font), "%s/data/font.ttf", root);
    if (length >= 0 && (unsigned long)length < sizeof(font)) {
        unsigned long long file = cstd_fopen(font, "rb");
        if (file) {
            cstd_fclose(file);
            return 1;
        }
    }
    // The standalone CMake target stages assets in its own working directory.
    length = cstd_snprintf(root, capacity, "darkside");
    return length >= 0 && (unsigned long)length < capacity;
}

int main(int argc, char **argv) {
    struct DarksideOptions options;
    options.asset_root = "";
    options.model = "";
    options.width = 1280;
    options.height = 720;
    options.fullscreen = 0;
    options.vsync = 0;
    int parsed = darkside_options(&options, argc, argv);
    if (parsed <= 0) {
        darkside_usage();
        return parsed < 0 ? 2 : 0;
    }

    char default_root[4096];
    const char *root = options.asset_root;
    if (!root[0]) {
        if (!darkside_default_root(default_root, sizeof(default_root), argc > 0 ? argv[0] : "")) {
            cstd_puts("Darkside script path is too long to locate its assets.");
            return 2;
        }
        root = default_root;
    }

    char font[4096], beam_obj[4096], prism_obj[4096];
    char beam_vert[4096], beam_frag[4096], prism_vert[4096], prism_frag[4096], gradient[4096];
    if (!darkside_asset(font, sizeof(font), root, "font.ttf") ||
        !darkside_asset(beam_obj, sizeof(beam_obj), root, "beam.obj") ||
        !darkside_asset(beam_vert, sizeof(beam_vert), root, "beam3d.vert.spv") ||
        !darkside_asset(beam_frag, sizeof(beam_frag), root, "beam3d.frag.spv") ||
        !darkside_asset(prism_vert, sizeof(prism_vert), root, "dark.vert.spv") ||
        !darkside_asset(prism_frag, sizeof(prism_frag), root, "dark.frag.spv") ||
        !darkside_asset(gradient, sizeof(gradient), root, "gradient_mix.frag.spv"))
        return 2;
    if (!options.model[0]) {
        if (!darkside_asset(prism_obj, sizeof(prism_obj), root, "pyramid.obj"))
            return 2;
        options.model = prism_obj;
    }

    if (!mxvk_open_window("MXVK Dark Crystal Pyramid", options.width, options.height, options.fullscreen, options.vsync))
        return 1;

    int result = 2;
    if (mxvk_clear_color(0, 0, 0, 255) && mxvk_font(font, 48)) {
        // Models render in load order so the translucent prism blends over the beam.
        int beam = mxvk_model_load_ex(beam_obj, beam_vert, beam_frag, "", "", 1, 0);
        int prism = beam ? mxvk_model_load_ex(options.model, prism_vert, prism_frag, "", "", 1, 1) : 0;
        if (prism && mxvk_post_shader(gradient) && mxvk_post_time(1))
            result = darkside_loop(beam, prism);
    }
    mxvk_close();
    return result;
}
