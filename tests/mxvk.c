int main(int argc, char **argv) {
    if (argc != 3)
        return 1;
    if (!mxvk_open_headless(80, 60))
        return 77;
    if (mxvk_console_attach(argv[1], 14, "test> ") || mxvk_console_visible() ||
        mxvk_console_print("test") || mxvk_console_read() != -1)
        return 13;
    if (!mxvk_headless() || mxvk_pixel(0, 0) != -1 || !mxvk_clear_color(0, 0, 255, 255))
        return 2;
    int sprite = mxvk_sprite_create(2, 2, "", "");
    if (!sprite || mxvk_sprite_width(sprite) != 2 || mxvk_sprite_height(sprite) != 2)
        return 3;
    if (mxvk_sprite_upload_hex(sprite, 2, 2, "0000") || !mxvk_sprite_fill(sprite, 255, 0, 0, 255) ||
        !mxvk_sprite_filter(sprite, 0) || !mxvk_sprite_draw(sprite, 0, 0, 20, 20))
        return 4;
    if (!mxvk_font(argv[1], 14) || mxvk_text_width("MXVK") <= 0 || mxvk_text_height("MXVK") <= 0 ||
        !mxvk_text("MXVK", 25, 25, 255, 255, 255, 255))
        return 5;
    if (mxvk_present() != 1 || mxvk_width() != 80 || mxvk_height() != 60)
        return 6;
    if (mxvk_pixel(5, 5) != 0xff0000ffLL || mxvk_pixel(79, 59) != 0x0000ffffLL)
        return 7;
    if (!mxvk_snapshot(argv[2]))
        return 8;
    if (!mxvk_sprite_upload_hex(sprite, 1, 1, "00ff00ff") || mxvk_sprite_width(sprite) != 1 ||
        !mxvk_sprite_draw(sprite, 0, 0, 20, 20) || mxvk_present() != 1 || mxvk_pixel(5, 5) != 0x00ff00ffLL)
        return 9;
    if (mxvk_present() != 1 || mxvk_pixel(5, 5) != 0x0000ffffLL)
        return 10;
    if (!mxvk_sprite_destroy(sprite) || mxvk_sprite_draw(sprite, 0, 0, 20, 20))
        return 11;
    mxvk_close();
    if (!mxvk_open_headless(40, 30) || !mxvk_render_size(32, 24) || mxvk_present() != 1 ||
        mxvk_width() != 32 || mxvk_height() != 24 || mxvk_sprite_width(sprite) != 0)
        return 12;
    mxvk_close();
    return mxvk_running() || mxvk_pixel(0, 0) != -1;
}
