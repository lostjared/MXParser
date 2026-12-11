#pragma once
#include <cstddef>

namespace mx {
    inline constexpr auto cstd_stdin_handle = ~0ULL;
    inline constexpr auto cstd_stdout_handle = cstd_stdin_handle - 1;
    inline constexpr auto cstd_stderr_handle = cstd_stdout_handle - 1;

    struct CstdStream {
        void *context;
        int (*get)(void *);
        void (*unget)(void *, int);
        int (*error)(void *);
        std::size_t (*write)(void *, const char *, std::size_t);
    };
    using CstdStreamOperation = int (*)(void *, CstdStream);
    using CstdStreamAccess = int (*)(unsigned long long, void *, CstdStreamOperation);
}
