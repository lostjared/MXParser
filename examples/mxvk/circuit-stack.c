using cstd;
using mxvk;

enum {
    CS_WIDTH = 12, CS_HEIGHT = 18, CS_KINDS = 8, CS_PATH = 4096,
    CS_TITLE = 0, CS_PLAYING, CS_PAUSED, CS_OVER,
    CS_LEFT = 0x40000050, CS_RIGHT = 0x4000004f,
    CS_UP = 0x40000052, CS_DOWN = 0x40000051,
    CS_PAGE_UP = 0x4000004b, CS_PAGE_DOWN = 0x4000004e
};

unsigned int cs_shapes[CS_KINDS][4];
unsigned int cs_seeds[CS_KINDS] = {0x0007, 0x0013, 0x0033, 0x0027,
                                 0x0063, 0x0113, 0x0272, 0x0331};
int cs_background, cs_previews[CS_KINDS];
int cs_board[CS_HEIGHT][CS_WIDTH];
int cs_bag[CS_KINDS], cs_bag_position;
unsigned int cs_random;
int cs_kind, cs_angle, cs_x, cs_y, cs_next, cs_hold, cs_used_hold;
int cs_mode, cs_dirty, cs_lines, cs_combo;
long long cs_score, cs_best;
unsigned long long cs_fall_at, cs_move_at;
int cs_direction;
const float cs_default_yaw = 0.22f, cs_default_pitch = 0.13f;
float cs_yaw = 0.22f, cs_pitch = 0.13f, cs_roll = 0.0f, cs_zoom = 1.0f;
char cs_score_path[CS_PATH];

int cs_has(unsigned int shape, int x, int y) {
    return (shape >> (y * 4 + x)) & 1U;
}

void cs_init_shapes(void) {
    for (int kind = 0; kind < CS_KINDS; ++kind) {
        cs_shapes[kind][0] = cs_seeds[kind];
        for (int turn = 1; turn < 4; ++turn) {
            unsigned int previous = cs_shapes[kind][turn - 1];
            int left = 4, top = 4;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    if (cs_has(previous, x, y)) {
                        if (3 - y < left)
                            left = 3 - y;
                        if (x < top)
                            top = x;
                    }
            unsigned int rotated = 0;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    if (cs_has(previous, x, y))
                        rotated |= 1U << ((x - top) * 4 + 3 - y - left);
            cs_shapes[kind][turn] = rotated;
        }
    }
}

int cs_take(void) {
    if (cs_bag_position == CS_KINDS) {
        for (int i = 0; i < CS_KINDS; ++i)
            cs_bag[i] = i;
        for (int i = CS_KINDS - 1; i > 0; --i) {
            cs_random = cs_random * 1664525U + 1013904223U;
            int pick = cs_random % (unsigned int)(i + 1);
            int saved = cs_bag[pick];
            cs_bag[pick] = cs_bag[i];
            cs_bag[i] = saved;
        }
        cs_bag_position = 0;
    }
    return cs_bag[cs_bag_position++];
}

int cs_fits(int kind, int angle, int at_x, int at_y) {
    unsigned int shape = cs_shapes[kind][angle];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            if (cs_has(shape, x, y)) {
                int col = at_x + x, row = at_y + y;
                if (col < 0 || col >= CS_WIDTH || row >= CS_HEIGHT ||
                    (row >= 0 && cs_board[row][col]))
                    return 0;
            }
    return 1;
}

int cs_level(void) { return 1 + cs_lines / 6; }

unsigned int cs_interval(void) {
    int interval = 750 - (cs_level() - 1) * 54;
    return interval > 95 ? interval : 95;
}

void cs_save_best(void) {
    if (cs_score <= cs_best)
        return;
    cs_best = cs_score;
    if (cs_score_path[0]) {
        char record[48];
        cstd_snprintf(record, sizeof(record), "%lld\n", cs_best);
        cstd_writefile(cs_score_path, "w", record);
    }
}

void cs_spawn(int kind, unsigned long long now) {
    cs_kind = kind;
    cs_angle = 0;
    cs_x = CS_WIDTH / 2 - 2;
    cs_y = 0;
    cs_fall_at = now + cs_interval();
    cs_dirty = 1;
    if (!cs_fits(cs_kind, cs_angle, cs_x, cs_y)) {
        cs_mode = CS_OVER;
        cs_save_best();
    }
}

void cs_reset(unsigned long long now) {
    for (int row = 0; row < CS_HEIGHT; ++row)
        for (int col = 0; col < CS_WIDTH; ++col)
            cs_board[row][col] = 0;
    cs_random = (unsigned int)now;
    cs_bag_position = CS_KINDS;
    cs_score = 0;
    cs_lines = 0;
    cs_combo = 0;
    cs_hold = -1;
    cs_used_hold = 0;
    cs_direction = 0;
    cs_mode = CS_PLAYING;
    int first = cs_take();
    cs_next = cs_take();
    cs_spawn(first, now);
}

int cs_clear_rows(void) {
    int cleared = 0;
    int write = CS_HEIGHT - 1;
    for (int row = CS_HEIGHT - 1; row >= 0; --row) {
        int full = 1;
        for (int col = 0; col < CS_WIDTH; ++col)
            if (!cs_board[row][col])
                full = 0;
        if (full) {
            ++cleared;
        } else {
            if (write != row)
                for (int col = 0; col < CS_WIDTH; ++col)
                    cs_board[write][col] = cs_board[row][col];
            --write;
        }
    }
    for (int row = write; row >= 0; --row)
        for (int col = 0; col < CS_WIDTH; ++col)
            cs_board[row][col] = 0;
    return cleared;
}

void cs_lock(unsigned long long now) {
    unsigned int shape = cs_shapes[cs_kind][cs_angle];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            if (cs_has(shape, x, y))
                cs_board[cs_y + y][cs_x + x] = cs_kind + 1;
    int cleared = cs_clear_rows();
    if (cleared) {
        ++cs_combo;
        cs_score += (120 * cleared * cleared + 35 * (cs_combo - 1)) * (long long)cs_level();
        cs_lines += cleared;
    } else {
        cs_combo = 0;
    }
    int next = cs_next;
    cs_next = cs_take();
    cs_used_hold = 0;
    cs_spawn(next, now);
}

int cs_landing(void) {
    int y = cs_y;
    while (cs_fits(cs_kind, cs_angle, cs_x, y + 1))
        ++y;
    return y;
}

void cs_turn(int direction) {
    int next = (cs_angle + direction + 4) % 4;
    int kicks[5] = {0, -1, 1, -2, 2};
    for (int up = 0; up <= 1 && up <= cs_y; ++up)
        for (int i = 0; i < 5; ++i)
            if (cs_fits(cs_kind, next, cs_x + kicks[i], cs_y - up)) {
                cs_x += kicks[i];
                cs_y -= up;
                cs_angle = next;
                cs_dirty = 1;
                return;
            }
}

void cs_store(unsigned long long now) {
    if (cs_used_hold)
        return;
    int next = cs_hold;
    cs_hold = cs_kind;
    if (next < 0) {
        next = cs_next;
        cs_next = cs_take();
    }
    cs_used_hold = 1;
    cs_spawn(next, now);
}

void cs_step(int key, unsigned long long now) {
    if (key == 'r' || ((cs_mode == CS_TITLE || cs_mode == CS_OVER) && key == 13)) {
        cs_save_best();
        cs_reset(now);
        return;
    }
    if (key == 'p' && (cs_mode == CS_PLAYING || cs_mode == CS_PAUSED)) {
        cs_mode = cs_mode == CS_PLAYING ? CS_PAUSED : CS_PLAYING;
        cs_fall_at = now + cs_interval();
        return;
    }
    if (cs_mode != CS_PLAYING)
        return;
    if (key == CS_UP || key == 'x')
        cs_turn(1);
    else if (key == 'z')
        cs_turn(-1);
    else if (key == 'c')
        cs_store(now);
    else if (key == ' ') {
        int landing = cs_landing();
        cs_score += 2 * (landing - cs_y);
        cs_y = landing;
        cs_lock(now);
        return;
    }
    if (cs_mode != CS_PLAYING)
        return;

    int direction = (mxvk_key_down(CS_RIGHT) != 0) - (mxvk_key_down(CS_LEFT) != 0);
    if (direction && (direction != cs_direction || now >= cs_move_at)) {
        if (cs_fits(cs_kind, cs_angle, cs_x + direction, cs_y)) {
            cs_x += direction;
            cs_dirty = 1;
        }
        cs_move_at = now + (direction == cs_direction ? 66 : 170);
    }
    cs_direction = direction;
    int soft = mxvk_key_down(CS_DOWN);
    if (key == CS_DOWN && cs_fall_at > now)
        cs_fall_at = now;
    if (soft && cs_fall_at > now + 35)
        cs_fall_at = now + 35;
    if (now >= cs_fall_at) {
        if (cs_fits(cs_kind, cs_angle, cs_x, cs_y + 1)) {
            ++cs_y;
            cs_score += soft != 0;
            cs_dirty = 1;
            cs_fall_at = now + (soft ? 35 : cs_interval());
        } else {
            cs_lock(now);
        }
    }
}

void cs_hex(char *pixel, int offset, int channel) {
    const char *digits = "0123456789abcdef";
    pixel[offset] = digits[channel / 16];
    pixel[offset + 1] = digits[channel % 16];
}

int cs_upload(int scene) {
    char pixels[CS_WIDTH * CS_HEIGHT * 8 + 1];
    int show_piece = cs_mode == CS_PLAYING || cs_mode == CS_PAUSED;
    int landing = show_piece ? cs_landing() : -1;
    unsigned int shape = cs_shapes[cs_kind][cs_angle];
    for (int row = 0; row < CS_HEIGHT; ++row)
        for (int col = 0; col < CS_WIDTH; ++col) {
            // Alpha holds the one-based piece kind and a high bit for solid blocks.
            int state = cs_board[row][col];
            if (state)
                state += 128;
            int x = col - cs_x;
            int y = row - landing;
            if (show_piece && state == 0 && x >= 0 && x < 4 && y >= 0 && y < 4 && cs_has(shape, x, y))
                state = cs_kind + 1;
            y = row - cs_y;
            if (show_piece && x >= 0 && x < 4 && y >= 0 && y < 4 && cs_has(shape, x, y))
                state = cs_kind + 129;
            char *pixel = pixels + 8 * (row * CS_WIDTH + col);
            for (int channel = 0; channel < 6; ++channel)
                pixel[channel] = '0';
            cs_hex(pixel, 6, state);
        }
    pixels[sizeof(pixels) - 1] = 0;
    cs_dirty = 0;
    return mxvk_sprite_upload_hex(scene, CS_WIDTH, CS_HEIGHT, pixels);
}

void cs_preview(int kind, int x, int y) {
    if (kind < 0)
        return;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            if (cs_has(cs_shapes[kind][0], col, row))
                mxvk_sprite_draw(cs_previews[kind], x + col * 15, y + row * 15, 14, 14);
}

void cs_hud(int width, int height) {
    int x = width * 3 / 4;
    if (x > width - 268)
        x = width - 268;
    if (x < 12)
        x = 12;
    int y = height / 9;
    int gap = height / 32;
    char line[80];
    mxvk_text("CIRCUIT STACK", x, y, 141, 232, 250, 255);
    y += gap * 2;
    cstd_snprintf(line, sizeof(line), "Score %lld", cs_score);
    mxvk_text(line, x, y, 242, 247, 253, 255);
    cstd_snprintf(line, sizeof(line), "Best  %lld", cs_score > cs_best ? cs_score : cs_best);
    mxvk_text(line, x, y + gap, 169, 198, 214, 255);
    cstd_snprintf(line, sizeof(line), "Lines %d   Level %d", cs_lines, cs_level());
    mxvk_text(line, x, y + gap * 2, 169, 198, 214, 255);
    y += gap * 4;
    if (cs_mode != CS_TITLE) {
        mxvk_text("NEXT", x, y, 141, 232, 250, 255);
        mxvk_text("HOLD", x + width / 10, y, 141, 232, 250, 255);
        cs_preview(cs_next, x, y + gap);
        cs_preview(cs_hold, x + width / 10, y + gap);
    }
    y += gap * 6;
    if (cs_mode == CS_TITLE)
        mxvk_text("ENTER to start", x, y, 250, 208, 109, 255);
    else if (cs_mode == CS_PAUSED)
        mxvk_text("PAUSED   P to resume", x, y, 250, 208, 109, 255);
    else if (cs_mode == CS_OVER)
        mxvk_text("STACK FULL   Enter", x, y, 250, 208, 109, 255);
    else if (cs_combo > 1) {
        cstd_snprintf(line, sizeof(line), "Chain x%d", cs_combo);
        mxvk_text(line, x, y, 250, 208, 109, 255);
    }
    y = height - gap * 10;
    mxvk_text("Arrows   Move / rotate", x, y, 169, 198, 214, 255);
    mxvk_text("Space    Hard drop", x, y + gap, 169, 198, 214, 255);
    mxvk_text("C        Hold", x, y + gap * 2, 169, 198, 214, 255);
    mxvk_text("WASD     Orbit", x, y + gap * 3, 169, 198, 214, 255);
    mxvk_text("Q / E    Roll", x, y + gap * 4, 169, 198, 214, 255);
    mxvk_text("PgUp/Dn  Zoom", x, y + gap * 5, 169, 198, 214, 255);
    mxvk_text("V        Reset view", x, y + gap * 6, 169, 198, 214, 255);
    mxvk_text("P Pause   R Reset", x, y + gap * 7, 169, 198, 214, 255);
    mxvk_text("Esc      Quit", x, y + gap * 8, 169, 198, 214, 255);
}

float cs_wrap_angle(float angle) {
    if (angle > 3.14159265f)
        return angle - 6.28318531f;
    if (angle < -3.14159265f)
        return angle + 6.28318531f;
    return angle;
}

void cs_view(int key, float delta) {
    if (key == 'v') {
        cs_yaw = cs_default_yaw;
        cs_pitch = cs_default_pitch;
        cs_roll = 0.0f;
        cs_zoom = 1.0f;
        return;
    }
    cs_yaw = cs_wrap_angle(cs_yaw + 2.0f * delta * ((mxvk_key_down('d') != 0) - (mxvk_key_down('a') != 0)));
    cs_pitch = cs_wrap_angle(cs_pitch + 1.6f * delta * ((mxvk_key_down('w') != 0) - (mxvk_key_down('s') != 0)));
    cs_roll = cs_wrap_angle(cs_roll + 1.75f * delta * ((mxvk_key_down('e') != 0) - (mxvk_key_down('q') != 0)));
    cs_zoom += 0.65f * delta * ((mxvk_key_down(CS_PAGE_UP) != 0) - (mxvk_key_down(CS_PAGE_DOWN) != 0));
    cs_zoom = (float)cstd_fmax(0.65f, cstd_fmin(1.55f, cs_zoom));
}

int cs_asset(char *path, const char *source, const char *name) {
    long long slash = cstd_strrchr_index(source, '/');
    long long backslash = cstd_strrchr_index(source, '\\');
    long long stem = 1 + (slash > backslash ? slash : backslash);
    if (stem >= CS_PATH)
        return 0;
    int length = cstd_snprintf(path, CS_PATH, "%.*s%s", (int)stem, source, name);
    return length >= 0 && length < CS_PATH;
}

int cs_file(const char *path) {
    unsigned long long file = cstd_fopen(path, "rb");
    if (!file)
        return 0;
    cstd_fclose(file);
    return 1;
}

int cs_create_scene(const char *shader) {
    const char *block_files[CS_KINDS] = {
        "block_ltblue.png", "block_green.png", "block_yellow.png", "block_purple.png",
        "block_red.png", "block_orange.png", "block_dblue.png", "block_gray.png"
    };
    char directory[CS_PATH], path[CS_PATH], layers[256];
    if (!cs_asset(directory, shader, "") || !cs_asset(path, shader, "psychedelic_background.png"))
        return 0;
    cs_background = mxvk_sprite_load(path, "", "");
    int scene = mxvk_sprite_create(CS_WIDTH, CS_HEIGHT, "", "");
    if (!cs_background || !scene)
        return 0;
    int written = 0;
    for (int kind = 0; kind < CS_KINDS; ++kind) {
        if (!cs_asset(path, shader, block_files[kind]))
            return 0;
        cs_previews[kind] = mxvk_sprite_load(path, "", "");
        if (!cs_previews[kind])
            return 0;
        int remaining = sizeof(layers) - written;
        int length = cstd_snprintf(layers + written, remaining, "%s\n", block_files[kind]);
        if (length < 0 || length >= remaining)
            return 0;
        written += length;
    }
    return mxvk_sprite_load_layers(scene, directory, layers, shader) ? scene : 0;
}

int main(int argc, char **argv) {
    const char *source = argc > 0 ? argv[0] : "";
    char shader[CS_PATH];
    if (!cs_asset(shader, source, "circuit-stack/field.frag.spv") || !cs_file(shader)) {
        if (!cs_file("circuit-stack/field.frag.spv")) {
            cstd_puts("Could not find Circuit Stack's field shader. Build ls-mxvk-circuit-stack-assets.");
            return 1;
        }
        cstd_snprintf(shader, sizeof(shader), "circuit-stack/field.frag.spv");
    }
    if (cs_asset(cs_score_path, source, "circuit-stack.score")) {
        unsigned long long file = cstd_fopen(cs_score_path, "r");
        if (file) {
            if (cstd_fscanf(file, "%lld", &cs_best) != 1 || cs_best < 0)
                cs_best = 0;
            cstd_fclose(file);
        }
    } else {
        cs_score_path[0] = 0;
    }
    if (!mxvk_open("Circuit Stack", 1280, 720))
        return 2;
    int scene = cs_create_scene(shader);
    if (!scene || !mxvk_font_default(20)) {
        cstd_puts("Could not load Circuit Stack's Vulkan assets.");
        mxvk_close();
        return 2;
    }
    cs_init_shapes();
    cs_mode = CS_TITLE;
    cs_dirty = 1;
    int result = 0;
    unsigned long long previous = mxvk_ticks();
    while (mxvk_running()) {
        unsigned long long now = mxvk_ticks();
        float delta = (float)(now - previous) * 0.001f;
        previous = now;
        if (delta > 0.05f)
            delta = 0.05f;
        int key = mxvk_key();
        if (key == 27)
            break;
        cs_view(key, delta);
        cs_step(key, now);
        int width = mxvk_width(), height = mxvk_height();
        if ((cs_dirty && !cs_upload(scene)) || !mxvk_sprite_params(scene, cs_yaw, cs_pitch, cs_roll, cs_zoom) ||
            !mxvk_sprite_draw(cs_background, 0, 0, width, height) ||
            !mxvk_sprite_draw(scene, 0, 0, width, height)) {
            result = 3;
            break;
        }
        cs_hud(width, height);
        if (mxvk_present() < 0) {
            result = 3;
            break;
        }
    }
    cs_save_best();
    mxvk_close();
    return result;
}
