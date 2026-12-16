using mxvk;

int main(void) {
    if (!mxvk_open("MXVK from ls-c", 640, 400))
        return 1;

    int result = 0;
    for (int frame = 0; frame < 240 && mxvk_running(); ++frame) {
        int phase = frame % 120;
        int red = phase < 60 ? 30 + phase * 3 : 30 + (120 - phase) * 3;
        if (!mxvk_clear_color(red, 50, 120, 255) || mxvk_present() < 0) {
            result = 2;
            break;
        }
    }

    mxvk_close();
    return result;
}
