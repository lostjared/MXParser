#pragma once
#include "MXParser/interpreter.hpp"
#include "../modules/cstd/stream.hpp"

namespace mx {
    enum class CstdOperation {
        None, Allocate, AllocateZeroed, Free, Print, PrintString, PrintBounded, PrintFile, Scan, ScanString, ScanFile,
        ReadLine, ReadBlock, WriteBlock, ReadFile, WriteFile
    };
    inline bool variadic(CstdOperation operation) {
        return operation >= CstdOperation::Print && operation <= CstdOperation::ScanFile;
    }
    using CstdFileAccess = std::function<int(unsigned long long, const std::function<int(CstdStream)> &)>;
    using CstdPathAccess = std::function<int(const char *, const char *, const std::function<int(CstdStream)> &)>;

    struct NativeImport {
        std::string name;
        TypePtr signature;
        NativeCallback callback;
        CstdOperation operation = CstdOperation::None;
        CstdFileAccess file_access;
        CstdPathAccess path_access;
    };
    struct NativeModuleImports {
        std::string declarations;
        std::vector<NativeImport> functions;
    };
    NativeModuleImports load_native_module(const std::string &module_path, const std::string &declarations_path);
} // namespace mx
