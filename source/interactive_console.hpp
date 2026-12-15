#pragma once
#include <cstddef>

namespace mx {
    inline constexpr int console_input_pending = -3;

    struct InteractiveConsole {
        int (*begin)(int background);
        int (*poll)();
        int (*read)(); // A byte, -1 for EOF, or -2 for interruption.
        void (*write)(const char *, std::size_t);
        void (*flush)();
        void (*end)();
    };
}
