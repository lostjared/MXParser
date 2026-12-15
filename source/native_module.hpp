#pragma once
#include "MXParser/interpreter.hpp"
#include "../modules/cstd/stream.hpp"
#include "interactive_console.hpp"

namespace mx {
    enum class CstdOperation {
        None, Allocate, AllocateZeroed, Free, Print, PrintString, PrintBounded, PrintFile, Scan, ScanString, ScanFile,
        ReadLine, ReadBlock, WriteBlock, ReadFile, WriteFile, PutChar, PutString, Eval, ConsoleEval,
        GetChar, GetFileChar, FileEof, FileError, PutFileChar, PutFileString, FlushOutput, FlushFile
    };
    inline bool variadic(CstdOperation operation) {
        return operation >= CstdOperation::Print && operation <= CstdOperation::ScanFile;
    }
    inline bool plain_output(CstdOperation operation) {
        return operation == CstdOperation::PutChar || operation == CstdOperation::PutString;
    }
    inline bool interactive_stdio(CstdOperation operation) { return operation >= CstdOperation::GetChar; }
    using CstdFileAccess = std::function<int(unsigned long long, const std::function<int(CstdStream)> &)>;
    using CstdPathAccess = std::function<int(const char *, const char *, const std::function<int(CstdStream)> &)>;

    struct BoundInteractiveConsole {
        std::function<int(int)> begin;
        std::function<int()> poll;
        std::function<int()> read;
        std::function<void(const char *, std::size_t)> write;
        std::function<void()> flush;
        std::function<void()> end;
    };

    struct NativeImport {
        std::string name;
        TypePtr signature;
        NativeCallback callback;
        CstdOperation operation = CstdOperation::None;
        CstdFileAccess file_access;
        CstdPathAccess path_access;
        std::shared_ptr<const BoundInteractiveConsole> console;
    };
    struct NativeModuleImports {
        std::string declarations;
        std::vector<NativeImport> functions;
    };
    NativeModuleImports load_native_module(const std::string &module_path, const std::string &declarations_path, NativeModuleDispatch dispatch);
} // namespace mx
