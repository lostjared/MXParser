#pragma once
#include <cstddef>

namespace mx {
    struct InteractiveConsole {
        int (*begin)(int background);
        int (*poll)();
        int (*read)(); // A byte, -1 for EOF, or -2 for interruption.
        void (*write)(const char *, std::size_t);
        void (*flush)();
        void (*end)();
    };
}
