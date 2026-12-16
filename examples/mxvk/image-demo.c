using cstd;
using mxvk;

int image_demo_find_asset(char *path, unsigned long capacity,
                          const char *source, int directory_length, const char *asset) {
    int length = cstd_snprintf(path, capacity, "%.*sdata/%s", directory_length, source, asset);
    if (length < 0 || (unsigned long)length >= capacity)
        return 0;

    unsigned long long file = cstd_fopen(path, "rb");
    if (!file)
        return 0;
    cstd_fclose(file);
    return 1;
}

int main(int argc, char **argv) {
    const char *source = argc > 0 ? argv[0] : "";
    int directory_length = 0;
    char image[4096];
    char vertex[4096];
    char fragment[4096];

    if (!image_demo_find_asset(image, sizeof(image), source, 0, "image.png")) {
        long long slash = cstd_strrchr_index(source, '/');
        long long backslash = cstd_strrchr_index(source, '\\');
        directory_length = (int)((slash > backslash ? slash : backslash) + 1);
        if (!directory_length ||
            !image_demo_find_asset(image, sizeof(image), source, directory_length, "image.png")) {
            cstd_puts("Could not open data/image.png in the working directory or beside image-demo.c.");
            return 2;
        }
    }

    if (!image_demo_find_asset(vertex, sizeof(vertex), source, directory_length, "image.vert.spv") ||
        !image_demo_find_asset(fragment, sizeof(fragment), source, directory_length, "image.frag.spv")) {
        cstd_puts("Missing image.vert.spv or image.frag.spv beside image.png. Compile the image shaders as shown in examples/mxvk/README.md.");
        return 2;
    }

    if (!mxvk_open("MXVK image shader", 1920, 1080))
        return 1;

    int sprite = mxvk_sprite_load(image, vertex, fragment);
    if (!sprite || !mxvk_clear_color(0, 0, 0, 255)) {
        mxvk_close();
        return 2;
    }

    int image_width = mxvk_sprite_width(sprite);
    int image_height = mxvk_sprite_height(sprite);
    unsigned long long start_ticks = mxvk_ticks();
    int result = 0;
    while (mxvk_running()) {
        int width = mxvk_width();
        int height = mxvk_height();
        int draw_width = width;
        int draw_height = width * image_height / image_width;
        if (draw_height > height) {
            draw_width = height * image_width / image_height;
            draw_height = height;
        }
        if (draw_width > 0 && draw_height > 0 &&
            (!mxvk_sprite_params(sprite, (float)(mxvk_ticks() - start_ticks) / 1000.0f, 0.0f, 0.0f, 0.0f) ||
             !mxvk_sprite_draw(sprite, (width - draw_width) / 2, (height - draw_height) / 2,
                               draw_width, draw_height))) {
            result = 3;
            break;
        }
        if (mxvk_present() < 0) {
            result = 3;
            break;
        }
    }

    mxvk_close();
    return result;
}
