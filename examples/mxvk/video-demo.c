using cstd;
using mxvk;

int video_demo_find_shader(char *path, unsigned long capacity,
                           const char *source, int directory_length, const char *stage) {
    int length = cstd_snprintf(path, capacity, "%.*sdata/image.%s.spv", directory_length, source, stage);
    if (length < 0 || (unsigned long)length >= capacity)
        return 0;

    unsigned long long file = cstd_fopen(path, "rb");
    if (!file)
        return 0;
    cstd_fclose(file);
    return 1;
}

int draw_video_frame(int sprite) {
    int width = mxvk_width();
    int height = mxvk_height();
    int source_width = mxvk_sprite_width(sprite);
    int source_height = mxvk_sprite_height(sprite);
    if (width <= 0 || height <= 0)
        return 1;

    double scale = (double)width / source_width;
    if ((double)height / source_height < scale)
        scale = (double)height / source_height;
    int draw_width = (int)(source_width * scale);
    int draw_height = (int)(source_height * scale);
    return mxvk_sprite_draw(sprite, (width - draw_width) / 2, (height - draw_height) / 2,
                            draw_width > 0 ? draw_width : 1, draw_height > 0 ? draw_height : 1);
}

int play_video(int capture, int camera, const char *output, double output_fps, const char *codec,
               const char *encoder_options, const char *shader_directory, const char *vertex, const char *fragment) {
    int shader_pack = shader_directory[0] != 0;
    int sprite = shader_pack ? mxvk_video_sprite_create(shader_directory) : mxvk_sprite_create(1, 1, vertex, fragment);
    if (!sprite) {
        cstd_puts("Could not create the video sprite.");
        return 1;
    }
    if (!mxvk_clear_color(0, 0, 0, 255) || !mxvk_capture_read(capture, sprite, 0)) {
        cstd_puts("Could not read the first video frame.");
        return 1;
    }
    if (shader_pack && !mxvk_video_shader_step(sprite, 1)) {
        cstd_puts("Could not load a fragment shader from the shader directory.");
        return 1;
    }

    // 5 is OpenCV's CAP_PROP_FPS.
    double source_fps = mxvk_capture_get(capture, 5);
    if (!(source_fps >= 1.0 && source_fps <= 1000.0))
        source_fps = 30.0;

    int recording = output[0] != 0;
    if (recording) {
        double fps = output_fps > 0.0 ? output_fps : source_fps;
        // Keep the rendered canvas the same size for the duration of the recording.
        mxvk_window_resizable(0);
        if (!mxvk_record_start_options(output, (float)fps, codec, encoder_options, 1)) {
            cstd_puts("Could not open the video output.");
            return 1;
        }
    }

    int result = 0;
    double frame_ms = 1000.0 / source_fps;
    unsigned long long start_ticks = mxvk_ticks();
    double deadline = (double)start_ticks;
    unsigned int frame = 0;
    float last_elapsed = 0.0f;
    while (mxvk_running()) {
        float elapsed = (float)(mxvk_ticks() - start_ticks) / 1000.0f;
        int params;
        if (shader_pack) {
            // SDL3 keycodes for Up and Down.
            int key = mxvk_key();
            if ((key == 0x40000052 || key == 0x40000051) &&
                !mxvk_video_shader_step(sprite, key == 0x40000052 ? 1 : -1)) {
                result = 1;
                break;
            }
            float delta = frame ? elapsed - last_elapsed : (float)(1.0 / source_fps);
            params = mxvk_video_shader_frame(sprite, elapsed, delta, (float)source_fps, frame);
        } else {
            params = mxvk_sprite_params(sprite, elapsed, 0.0f, 0.0f, 0.0f);
        }
        last_elapsed = elapsed;
        ++frame;
        if (!params || !draw_video_frame(sprite)) {
            result = 1;
            break;
        }
        int status = recording ? mxvk_record_present() : mxvk_present();
        if (status <= 0) {
            result = status < 0;
            break;
        }
        if (!camera) {
            deadline += frame_ms;
            double now = (double)mxvk_ticks();
            if (deadline > now)
                mxvk_delay((unsigned int)(deadline - now));
            else if (now - deadline > frame_ms)
                deadline = now;
        }
        if (!mxvk_capture_read(capture, sprite, 0)) {
            if (camera) {
                cstd_puts("Could not read the next camera frame.");
                result = 1;
            }
            break;
        }
    }

    if (recording && !mxvk_record_stop()) {
        cstd_puts("Could not finish the video output.");
        result = 1;
    }
    return result;
}

int main(int argc, char **argv) {
    const char *shader_directory = "";
    int output_arg = 2;
    if (argc > 2 && cstd_strcmp(argv[2], "--shaders") == 0) {
        if (argc > 3)
            shader_directory = argv[3];
        output_arg = 4;
    }
    if (argc < 2 || !argv[1][0] || (output_arg == 4 && !shader_directory[0]) ||
        argc > output_arg + 4 || (argc > output_arg && !argv[output_arg][0])) {
        cstd_puts("Usage: video-demo.c -- <video-file|camera-index> [--shaders directory] [output-file [fps [codec [encoder-options]]]]");
        return 2;
    }
    if (!mxvk_has_capture()) {
        cstd_puts("Enable OpenCV capture by building MXVK with -DCV=ON.");
        return 1;
    }
    if (argc > output_arg && !mxvk_has_recording()) {
        cstd_puts("Enable MXWrite by building MXVK with -DWITH_MXWRITE=ON.");
        return 1;
    }

    const char *input = argv[1];
    int camera = cstd_strspn(input, "0123456789") == cstd_strlen(input);
    long long device = camera ? cstd_strtoll(input, 10) : 0;
    if (device > 2147483647LL) {
        cstd_puts("Camera index is out of range.");
        return 2;
    }
    const char *output = argc > output_arg ? argv[output_arg] : "";
    if (!camera && cstd_strcmp(input, output) == 0) {
        cstd_puts("Choose a different path for the output file.");
        return 2;
    }
    double fps = 0.0;
    if (argc > output_arg + 1) {
        const char *fps_arg = argv[output_arg + 1];
        fps = cstd_strtod(fps_arg);
        if (cstd_regex_match(fps_arg, "^[0-9]*[.]?[0-9]+$") != 1 || !(fps >= 0.001 && fps <= 1000.0)) {
            cstd_puts("FPS must be a decimal number between 0.001 and 1000.");
            return 2;
        }
    }
    const char *codec = argc > output_arg + 2 ? argv[output_arg + 2] : "";
    const char *encoder_options = argc > output_arg + 3 ? argv[output_arg + 3] : "";

    char vertex[4096];
    char fragment[4096];
    const char *source = argv[0];
    if (!shader_directory[0] &&
        (!video_demo_find_shader(vertex, sizeof(vertex), source, 0, "vert") ||
         !video_demo_find_shader(fragment, sizeof(fragment), source, 0, "frag"))) {
        long long slash = cstd_strrchr_index(source, '/');
        long long backslash = cstd_strrchr_index(source, '\\');
        int directory_length = (int)((slash > backslash ? slash : backslash) + 1);
        if (!directory_length ||
            !video_demo_find_shader(vertex, sizeof(vertex), source, directory_length, "vert") ||
            !video_demo_find_shader(fragment, sizeof(fragment), source, directory_length, "frag")) {
            cstd_puts("Missing image.vert.spv or image.frag.spv in data/. Compile the image shaders as shown in examples/mxvk/README.md.");
            return 2;
        }
    }

    if (!mxvk_open_window("MXVK Video", 960, 540, 0, 0))
        return 1;

    int capture = camera ? mxvk_capture_camera((int)device) : mxvk_capture_file(input);
    int result = 1;
    if (capture) {
        result = play_video(capture, camera, output, fps, codec, encoder_options, shader_directory, vertex, fragment);
        mxvk_capture_close(capture);
    } else {
        cstd_puts("Could not open the video file or camera.");
    }
    mxvk_close();
    return result;
}
