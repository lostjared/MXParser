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
               const char *encoder_options) {
    int sprite = mxvk_sprite_create(1, 1, "", "");
    if (!sprite || !mxvk_clear_color(0, 0, 0, 255) || !mxvk_capture_read(capture, sprite, 0)) {
        cstd_puts("Could not read the first video frame.");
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
    double deadline = (double)mxvk_ticks();
    while (mxvk_running()) {
        if (!draw_video_frame(sprite)) {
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
    if (argc < 2 || argc > 6 || !argv[1][0] || (argc > 2 && !argv[2][0])) {
        cstd_puts("Usage: video-demo.c -- <video-file|camera-index> [output-file [fps [codec [encoder-options]]]]");
        return 2;
    }
    if (!mxvk_has_capture()) {
        cstd_puts("Enable OpenCV capture by building MXVK with -DCV=ON.");
        return 1;
    }
    if (argc > 2 && !mxvk_has_recording()) {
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
    const char *output = argc > 2 ? argv[2] : "";
    if (!camera && cstd_strcmp(input, output) == 0) {
        cstd_puts("Choose a different path for the output file.");
        return 2;
    }
    double fps = 0.0;
    if (argc > 3) {
        fps = cstd_strtod(argv[3]);
        if (cstd_regex_match(argv[3], "^[0-9]*[.]?[0-9]+$") != 1 || !(fps >= 0.001 && fps <= 1000.0)) {
            cstd_puts("FPS must be a decimal number between 0.001 and 1000.");
            return 2;
        }
    }
    const char *codec = argc > 4 ? argv[4] : "";
    const char *encoder_options = argc > 5 ? argv[5] : "";

    if (!mxvk_open_window("MXVK Video", 960, 540, 0, 0))
        return 1;

    int capture = camera ? mxvk_capture_camera((int)device) : mxvk_capture_file(input);
    int result = 1;
    if (capture) {
        result = play_video(capture, camera, output, fps, codec, encoder_options);
        mxvk_capture_close(capture);
    } else {
        cstd_puts("Could not open the video file or camera.");
    }
    mxvk_close();
    return result;
}
