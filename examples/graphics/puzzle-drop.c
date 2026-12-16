
using cstd; 
using graphics;

// PuzzleDrop in ls-C. Load the cstd and graphics modules before running.
enum {
    PD_COLUMNS = 20, PD_ROWS = 22, PD_WILD = 10,
    PD_BOARD_X = 24, PD_BOARD_Y = 62, PD_CELL_W = 26, PD_CELL_H = 22,
    PD_BOARD_W = PD_COLUMNS * PD_CELL_W, PD_BOARD_H = PD_ROWS * PD_CELL_H,
    PD_SIDEBAR_X = PD_BOARD_X + PD_BOARD_W + 24,
    PD_SCORE_LIMIT = 10, PD_NAME_LIMIT = 16,
    PD_LEFT = 1073741904, PD_RIGHT = 1073741903, PD_DOWN = 1073741905
};

enum { PD_INTRO, PD_PLAY, PD_GAME_OVER, PD_SCORES };
enum { PD_FALLING, PD_CLEARING, PD_SETTLING };

struct pd_score {
    int lines;
    char name[PD_NAME_LIMIT + 1];
};

int pd_board[PD_ROWS][PD_COLUMNS];
int pd_piece[3];
int pd_x, pd_y, pd_orientation;
int pd_lines, pd_level = 1, pd_difficulty;
int pd_screen, pd_phase, pd_running = 1, pd_dirty = 1;
int pd_match_x[3], pd_match_y[3];
int pd_scan_dx[4] = {0, 1, 1, 1};
int pd_scan_dy[4] = {1, 0, 1, -1};
int pd_colors[3][3] = {{229, 88, 94}, {69, 199, 137}, {88, 154, 235}};
unsigned int pd_random_state = 1;
unsigned long long pd_action_at, pd_flash_at;
int pd_flash;

struct pd_score pd_scores[PD_SCORE_LIMIT];
int pd_score_count, pd_score_error;
char pd_player[PD_NAME_LIMIT + 1];
int pd_name_length;
char pd_score_path[] = "puzzle-drop.scores";

void pd_insert_score(int lines, const char *name) {
    int slot = 0;
    while (slot < pd_score_count && pd_scores[slot].lines >= lines)
        ++slot;
    if (slot == PD_SCORE_LIMIT)
        return;
    if (pd_score_count < PD_SCORE_LIMIT)
        ++pd_score_count;
    for (int i = pd_score_count - 1; i > slot; --i)
        pd_scores[i] = pd_scores[i - 1];
    pd_scores[slot].lines = lines;
    cstd_snprintf(pd_scores[slot].name, sizeof(pd_scores[slot].name), "%s", name);
}

void pd_load_scores(void) {
    pd_score_count = 0;
    unsigned long long file = cstd_fopen(pd_score_path, "r");
    if (!file)
        return;
    char record[64];
    while (cstd_fgets(record, sizeof(record), file)) {
        int lines;
        char name[PD_NAME_LIMIT + 1];
        if (cstd_sscanf(record, "%d %16[A-Za-z0-9 _-]", &lines, name) == 2 && lines >= 0)
            pd_insert_score(lines, name);
    }
    cstd_fclose(file);
}

void pd_submit_score(void) {
    const char *name = pd_player;
    if (!pd_name_length)
        name = "Anonymous";
    pd_insert_score(pd_lines, name);
    unsigned long long file = cstd_fopen(pd_score_path, "a");
    pd_score_error = 1;
    if (file) {
        int written = cstd_fprintf(file, "%d\t%s\n", pd_lines, name);
        pd_score_error = cstd_fclose(file) != 0 || written < 0;
    }
    pd_screen = PD_SCORES;
    pd_dirty = 1;
}

int pd_interval(void) {
    int interval = 1000 - 250 * pd_difficulty - 75 * (pd_level - 1);
    return interval < 100 ? 100 : interval;
}

int pd_in_bounds(int x, int y) {
    return x >= 0 && x < PD_COLUMNS && y >= 0 && y < PD_ROWS;
}

// Orientation 0 extends down. -1 and 1 extend left and right from block 0.
int pd_fits(int x, int y, int orientation) {
    for (int i = 0; i < 3; ++i) {
        int bx = x + i * orientation;
        int by = y + i * (orientation == 0);
        if (!pd_in_bounds(bx, by) || pd_board[by][bx])
            return 0;
    }
    return 1;
}

void pd_game_over(void) {
    pd_screen = PD_GAME_OVER;
    pd_name_length = 0;
    pd_player[0] = '\0';
    pd_dirty = 1;
}

void pd_spawn(unsigned long long now) {
    pd_x = PD_COLUMNS / 2;
    pd_y = pd_orientation = 0;
    if (!pd_fits(pd_x, pd_y, pd_orientation)) {
        pd_game_over();
        return;
    }
    for (int i = 0; i < 3; ++i) {
        pd_random_state = pd_random_state * 1664525U + 1013904223U;
        pd_piece[i] = (int)((pd_random_state >> 16) % 10U) + 1;
    }
    pd_phase = PD_FALLING;
    pd_action_at = now + (unsigned int)pd_interval();
    pd_dirty = 1;
}

void pd_start(unsigned int seed, unsigned long long now) {
    for (int y = 0; y < PD_ROWS; ++y)
        for (int x = 0; x < PD_COLUMNS; ++x)
            pd_board[y][x] = 0;
    pd_lines = 0;
    pd_level = 1;
    pd_random_state = seed;
    pd_screen = PD_PLAY;
    pd_spawn(now);
}

int pd_matches(int block, int expected) {
    return block == PD_WILD || block == expected;
}

int pd_sequence(int first, int middle, int last) {
    if (!first || !middle || !last)
        return 0;
    for (int one = 1; one <= 7; one += 3) {
        if (pd_matches(middle, one + 1)
            && ((pd_matches(first, one) && pd_matches(last, one + 2))
                || (pd_matches(first, one + 2) && pd_matches(last, one))))
            return 1;
    }
    return 0;
}

int pd_find_match(void) {
    for (int x = 0; x < PD_COLUMNS; ++x)
        for (int y = 0; y < PD_ROWS; ++y) {
            if (!pd_board[y][x])
                continue;
            for (int direction = 0; direction < 4; ++direction) {
                int dx = pd_scan_dx[direction];
                int dy = pd_scan_dy[direction];
                if (!pd_in_bounds(x + 2 * dx, y + 2 * dy))
                    continue;
                if (pd_sequence(pd_board[y][x], pd_board[y + dy][x + dx],
                                pd_board[y + 2 * dy][x + 2 * dx])) {
                    for (int i = 0; i < 3; ++i) {
                        pd_match_x[i] = x + i * dx;
                        pd_match_y[i] = y + i * dy;
                    }
                    return 1;
                }
            }
        }
    return 0;
}

// Sweep upward so a loose block falls at most one cell per animation step.
int pd_settle(void) {
    int moved = 0;
    for (int y = PD_ROWS - 2; y >= 0; --y)
        for (int x = 0; x < PD_COLUMNS; ++x)
            if (pd_board[y][x] && !pd_board[y + 1][x]) {
                pd_board[y + 1][x] = pd_board[y][x];
                pd_board[y][x] = 0;
                moved = 1;
            }
    return moved;
}

void pd_resolve(unsigned long long now) {
    if (pd_phase == PD_CLEARING) {
        for (int i = 0; i < 3; ++i)
            pd_board[pd_match_y[i]][pd_match_x[i]] = 0;
        pd_phase = PD_SETTLING;
    }
    if (pd_find_match()) {
        ++pd_lines;
        if (pd_lines % 6 == 0 && pd_level < 7)
            ++pd_level;
        pd_phase = PD_CLEARING;
        pd_action_at = now + 220ULL;
    } else if (pd_settle()) {
        pd_phase = PD_SETTLING;
        pd_action_at = now + 30ULL;
    } else {
        pd_spawn(now);
    }
    pd_dirty = 1;
}

void pd_drop(unsigned long long now) {
    if (pd_fits(pd_x, pd_y + 1, pd_orientation)) {
        ++pd_y;
        pd_action_at = now + (unsigned int)pd_interval();
    } else {
        for (int i = 0; i < 3; ++i)
            pd_board[pd_y + i * (pd_orientation == 0)][pd_x + i * pd_orientation] = pd_piece[i];
        if (pd_y == 0)
            pd_game_over();
        else
            pd_resolve(now);
    }
    pd_dirty = 1;
}

void pd_move(int dx) {
    if (pd_fits(pd_x + dx, pd_y, pd_orientation)) {
        pd_x += dx;
        pd_dirty = 1;
    }
}

void pd_rotate(int direction) {
    if (pd_orientation == -direction)
        return;
    int orientation = pd_orientation ? 0 : direction;
    if (pd_fits(pd_x, pd_y, orientation)) {
        pd_orientation = orientation;
        pd_dirty = 1;
    }
}

void pd_shift(int direction) {
    if (direction < 0) {
        int first = pd_piece[0];
        pd_piece[0] = pd_piece[1];
        pd_piece[1] = pd_piece[2];
        pd_piece[2] = first;
    } else {
        int last = pd_piece[2];
        pd_piece[2] = pd_piece[1];
        pd_piece[1] = pd_piece[0];
        pd_piece[0] = last;
    }
    pd_dirty = 1;
}

void pd_name_key(int key, int repeat) {
    if (key == '\r' && !repeat) {
        pd_submit_score();
    } else if (key == '\b' && pd_name_length) {
        pd_player[--pd_name_length] = '\0';
        pd_dirty = 1;
    } else if (pd_name_length < PD_NAME_LIMIT &&
               ((key >= 'a' && key <= 'z') || (key >= '0' && key <= '9') ||
                key == '-' || (key == ' ' && pd_name_length))) {
        pd_player[pd_name_length++] = key;
        pd_player[pd_name_length] = '\0';
        pd_dirty = 1;
    }
}

void pd_key(int key, int repeat, unsigned long long now) {
    if (key == 27) {
        pd_running = 0;
        return;
    }
    if (pd_screen == PD_GAME_OVER) {
        pd_name_key(key, repeat);
        return;
    }
    if (key == 'q' && !repeat) {
        pd_screen = PD_INTRO;
        pd_dirty = 1;
        return;
    }
    if ((key == 'n' || (key == '\r' && pd_screen != PD_PLAY)) && !repeat) {
        pd_start((unsigned int)(cstd_time() + now), now);
        return;
    }
    if (pd_screen == PD_INTRO) {
        if (key == 'h' && !repeat) {
            pd_screen = PD_SCORES;
            pd_dirty = 1;
        } else if (key >= '1' && key <= '3') {
            pd_difficulty = key - '1';
            pd_dirty = 1;
        }
        return;
    }
    if (pd_screen != PD_PLAY || pd_phase != PD_FALLING)
        return;
    switch (key) {
        case PD_LEFT: pd_move(-1); break;
        case PD_RIGHT: pd_move(1); break;
        case PD_DOWN: pd_drop(now); break;
        case 'a': pd_shift(-1); break;
        case 's': pd_shift(1); break;
        case 'z': if (!repeat) pd_rotate(-1); break;
        case 'x': if (!repeat) pd_rotate(1); break;
    }
}

void pd_update(unsigned long long now) {
    if (pd_screen != PD_PLAY)
        return;
    if (now >= pd_flash_at) {
        pd_flash = (pd_flash + 1) % 6;
        pd_flash_at = now + 90ULL;
        pd_dirty = 1;
    }
    if (now >= pd_action_at) {
        if (pd_phase == PD_FALLING)
            pd_drop(now);
        else
            pd_resolve(now);
    }
}

void pd_tile(int x, int y, int block, int highlight) {
    int color = (block - 1) / 3;
    char label[2] = {'0' + (block - 1) % 3 + 1, '\0'};
    if (block == PD_WILD) {
        color = pd_flash % 3;
        label[0] = '*';
    }
    gfx_color(pd_colors[color][0], pd_colors[color][1], pd_colors[color][2], 255);
    gfx_fill_rect(x + 1, y + 1, PD_CELL_W - 2, PD_CELL_H - 2);
    gfx_color(255, 255, 255, highlight ? 200 : 100);
    gfx_rect(x + 2, y + 2, PD_CELL_W - 4, PD_CELL_H - 4);
    if (highlight && pd_flash % 2)
        gfx_fill_rect(x + 2, y + 2, PD_CELL_W - 4, PD_CELL_H - 4);
    gfx_color(13, 22, 28, 255);
    gfx_text(x + 9, y + 7, label);
}

void pd_draw_board(void) {
    gfx_color(17, 25, 35, 255);
    gfx_fill_rect(PD_BOARD_X, PD_BOARD_Y, PD_BOARD_W, PD_BOARD_H);
    gfx_color(36, 49, 63, 255);
    for (int x = 0; x <= PD_COLUMNS; ++x)
        gfx_line(PD_BOARD_X + x * PD_CELL_W, PD_BOARD_Y,
                 PD_BOARD_X + x * PD_CELL_W, PD_BOARD_Y + PD_BOARD_H);
    for (int y = 0; y <= PD_ROWS; ++y)
        gfx_line(PD_BOARD_X, PD_BOARD_Y + y * PD_CELL_H,
                 PD_BOARD_X + PD_BOARD_W, PD_BOARD_Y + y * PD_CELL_H);
    for (int y = 0; y < PD_ROWS; ++y)
        for (int x = 0; x < PD_COLUMNS; ++x)
            if (pd_board[y][x])
                pd_tile(PD_BOARD_X + x * PD_CELL_W, PD_BOARD_Y + y * PD_CELL_H, pd_board[y][x], 0);
    if (pd_screen == PD_PLAY && pd_phase == PD_FALLING)
        for (int i = 0; i < 3; ++i)
            pd_tile(PD_BOARD_X + (pd_x + i * pd_orientation) * PD_CELL_W,
                    PD_BOARD_Y + (pd_y + i * (pd_orientation == 0)) * PD_CELL_H, pd_piece[i], 0);
    if (pd_screen == PD_PLAY && pd_phase == PD_CLEARING)
        for (int i = 0; i < 3; ++i) {
            int x = pd_match_x[i], y = pd_match_y[i];
            pd_tile(PD_BOARD_X + x * PD_CELL_W, PD_BOARD_Y + y * PD_CELL_H, pd_board[y][x], 1);
        }
}

void pd_draw_sidebar(void) {
    char status[32];
    const char *difficulty = "Easy";
    if (pd_difficulty == 1)
        difficulty = "Medium";
    if (pd_difficulty == 2)
        difficulty = "Hard";
    gfx_color(24, 34, 47, 255);
    gfx_fill_rect(PD_SIDEBAR_X, PD_BOARD_Y, 208, PD_BOARD_H);
    gfx_color(239, 244, 250, 255);
    cstd_snprintf(status, sizeof(status), "Lines %d    Level %d", pd_lines, pd_level);
    gfx_text(PD_SIDEBAR_X + 16, 82, status);
    cstd_snprintf(status, sizeof(status), "Difficulty %s", difficulty);
    gfx_text(PD_SIDEBAR_X + 16, 104, status);
    gfx_color(158, 178, 199, 255);
    gfx_text(PD_SIDEBAR_X + 16, 146, "MATCH A COLOR");
    for (int i = 0; i < 3; ++i)
        pd_tile(PD_SIDEBAR_X + 16 + i * PD_CELL_W, 168, 4 + i, 0);
    pd_tile(PD_SIDEBAR_X + 120, 168, PD_WILD, 0);
    gfx_color(158, 178, 199, 255);
    gfx_text(PD_SIDEBAR_X + 16, 204, "1-2-3 or 3-2-1");
    gfx_text(PD_SIDEBAR_X + 16, 224, "Across, down, diagonal");
    gfx_text(PD_SIDEBAR_X + 16, 244, "* is a wildcard");
    gfx_text(PD_SIDEBAR_X + 16, 302, "Left / Right   Move");
    gfx_text(PD_SIDEBAR_X + 16, 324, "Down          Drop");
    gfx_text(PD_SIDEBAR_X + 16, 346, "A / S         Shift");
    gfx_text(PD_SIDEBAR_X + 16, 368, "Z / X         Rotate");
    gfx_text(PD_SIDEBAR_X + 16, 456, "N     New game");
    gfx_text(PD_SIDEBAR_X + 16, 478, "Q     Title screen");
    gfx_text(PD_SIDEBAR_X + 16, 500, "Esc   Exit");
}

void pd_draw_overlay(void) {
    gfx_color(10, 16, 24, 250);
    gfx_fill_rect(90, 130, 388, 334);
    gfx_color(82, 110, 136, 255);
    gfx_rect(90, 130, 388, 334);
    gfx_color(239, 244, 250, 255);
    if (pd_screen == PD_INTRO) {
        gfx_text(114, 160, "PUZZLEDROP");
        gfx_text(114, 200, "Enter or N to start");
        gfx_text(114, 228, "1 Easy    2 Medium    3 Hard");
        gfx_text(114, 256, "H High scores");
    } else if (pd_screen == PD_GAME_OVER) {
        gfx_text(114, 160, "GAME OVER");
        gfx_text(114, 200, "Enter your name to record your score.");
        gfx_text(114, 252, "Enter saves the score.");
        gfx_color(30, 43, 58, 255);
        gfx_fill_rect(114, 222, 200, 22);
        gfx_color(239, 244, 250, 255);
        gfx_text(122, 229, pd_player);
        gfx_line(122 + 8 * pd_name_length, 238, 128 + 8 * pd_name_length, 238);
    } else {
        gfx_text(114, 154, "HIGH SCORES");
        gfx_text(114, 184, "RANK   PLAYER               LINES");
        if (!pd_score_count)
            gfx_text(114, 210, "No scores recorded yet");
        for (int i = 0; i < pd_score_count; ++i) {
            char row[48];
            cstd_snprintf(row, sizeof(row), "%2d     %-16s     %d", i + 1, pd_scores[i].name, pd_scores[i].lines);
            gfx_text(114, 207 + 18 * i, row);
        }
        if (pd_score_error)
            gfx_text(114, 399, "Could not save puzzle-drop.scores");
        gfx_text(114, 428, "N New game    Q Title screen");
    }
}

int pd_render(void) {
    gfx_color(10, 15, 22, 255);
    gfx_clear();
    gfx_color(239, 244, 250, 255);
    gfx_text(PD_BOARD_X, 28, "PUZZLEDROP");
    gfx_color(88, 154, 235, 255);
    gfx_line(PD_BOARD_X, 46, PD_SIDEBAR_X + 208, 46);
    pd_draw_board();
    pd_draw_sidebar();
    if (pd_screen != PD_PLAY)
        pd_draw_overlay();
    pd_dirty = 0;
    return gfx_present();
}

int pd_frame(void) {
    int event;
    while ((event = gfx_poll()) > 0) {
        if (event == 1)
            pd_running = 0;
        if (event == 2)
            pd_key(gfx_key(), gfx_key_repeat(), gfx_ticks());
        if (!pd_running)
            return 0;
    }
    if (event < 0)
        return 0;
    pd_update(gfx_ticks());
    return !pd_dirty || pd_render();
}

int main(void) {
    if (!gfx_open("PuzzleDrop", 800, 570))
        return 1;
    pd_load_scores();
    while (pd_frame())
        gfx_delay(8);
    gfx_close();
    return pd_running ? 1 : 0;
}
