#pragma once
#include <cstddef>

namespace mx {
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
