#pragma once
#include <MXParser/interpreter.hpp>
#include <vector>

namespace mx {
    struct ModulePaths {
        std::string library;
        std::string imports;
    };
    int run_repl(const std::string &preload, const std::vector<ModulePaths> &modules, ExecutionLimits limits);
}
