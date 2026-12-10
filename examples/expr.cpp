#include "repl.hpp"
#include <MXParser/argx.hpp>
#include <MXParser/ast.hpp>
#include <MXParser/interpreter.hpp>
#include <MXParser/parser.hpp>
#include <MXParser/semantic.hpp>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#ifndef LS_C_INSTALLED_CSTD_LIBDIR
#define LS_C_INSTALLED_CSTD_LIBDIR "../lib"
#endif
#ifndef LS_C_INSTALLED_CSTD_IMPORTS
#define LS_C_INSTALLED_CSTD_IMPORTS "../share/ls-c/cstd.ls-h"
#endif

namespace {
    namespace fs = std::filesystem;

    std::string utf8_path(const fs::path &path) {
        auto text = path.u8string();
        return {text.begin(), text.end()};
    }

    fs::path executable_path(const char *command) {
        std::error_code error;
#ifdef _WIN32
        std::wstring path(32768, L'\0');
        auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length > 0 && length < path.size()) {
            path.resize(length);
            return fs::canonical(path, error);
        }
#else
#ifdef __linux__
        auto executable = fs::canonical("/proc/self/exe", error);
        if (!error)
            return executable;
#endif
        if (!fs::path(command).has_parent_path()) {
            if (const char *path = std::getenv("PATH")) {
                std::string_view remaining(path);
                for (;;) {
                    auto separator = remaining.find(':');
                    auto candidate = fs::path(remaining.substr(0, separator)) / command;
                    if (fs::is_regular_file(candidate, error) && access(candidate.c_str(), X_OK) == 0)
                        return fs::canonical(candidate, error);
                    if (separator == std::string_view::npos)
                        break;
                    remaining.remove_prefix(separator + 1);
                }
            }
        }
#endif
        return fs::canonical(command, error);
    }

    std::string find_cstd_library(const char *command) {
#if defined(_WIN32)
        constexpr const char *names[] = {"cstd.dll", "libcstd.dll"};
#elif defined(__APPLE__)
        constexpr const char *names[] = {"libcstd.dylib"};
#else
        constexpr const char *names[] = {"libcstd.so"};
#endif
        const auto executable = executable_path(command);
        if (!executable.empty()) {
            const auto directory = executable.parent_path();
            std::error_code error;
            for (const auto &location : {directory, directory / LS_C_INSTALLED_CSTD_LIBDIR}) {
                for (auto name : names) {
                    auto candidate = location / name;
                    if (fs::is_regular_file(candidate, error))
                        return utf8_path(candidate.lexically_normal());
                }
            }
        }
        throw std::runtime_error("Could not find the cstd shared library; specify its path with --module");
    }

    std::string find_cstd_imports(const std::string &module_path) {
        const fs::path library(std::u8string(module_path.begin(), module_path.end()));
        const auto filename = library.filename();
        if (filename != "libcstd.so" && filename != "libcstd.dylib" && filename != "cstd.dll" && filename != "libcstd.dll")
            throw std::runtime_error("Specify --imports for this module");

        std::error_code error;
        auto resolved_library = fs::weakly_canonical(library, error);
        const auto directory = (error ? library : resolved_library).parent_path();
        for (const auto &candidate : {directory / "cstd.ls-h", directory / LS_C_INSTALLED_CSTD_IMPORTS, fs::path("modules/cstd/cstd.ls-h")})
            if (fs::is_regular_file(candidate, error))
                return utf8_path(candidate.lexically_normal());
        throw std::runtime_error("Could not find cstd.ls-h; specify its path with --imports");
    }

    void load_eval_arguments(mx::Interpreter &interpreter, const std::vector<std::string> &arguments) {
        std::string declarations = "const int argc = " + std::to_string(arguments.size()) + "; const char *const argv[] = {";
        for (const auto &argument : arguments) {
            declarations += '"';
            // Encode each byte as a fixed-width escape so arguments remain string data.
            for (unsigned char byte : argument) {
                declarations += '\\';
                declarations += static_cast<char>('0' + (byte >> 6));
                declarations += static_cast<char>('0' + ((byte >> 3) & 7));
                declarations += static_cast<char>('0' + (byte & 7));
            }
            declarations += "\", ";
        }
        declarations += "0};";
        interpreter.submit(declarations);
    }
} // namespace

int main(int argc, char **argv) {
    arg::Argz<std::string> arguments(argc, argv);
    auto add_flag = [&](char code, const std::string &name, const std::string &description) { arguments.addFlag(code, description).addFlag(code, name, description); };
    auto add_value = [&](char code, const std::string &name, const std::string &description) { arguments.addFlagValue(code, description).addFlagValue(code, name, description); };
    add_flag('h', "help", "Show usage and options");
    add_flag('s', "syntax", "Print expression syntax");
    add_flag('S', "syntax-program", "Print translation-unit syntax");
    add_flag('c', "check-program", "Validate a translation unit");
    add_flag('r', "run-program", "Execute main and print program output");
    add_flag('p', "print-result", "Execute main and also print its result");
    add_flag('i', "repl", "Start the REPL, optionally preloading a file");
    add_value('e', "eval", "Evaluate a source string and print its expression value");
    add_value('f', "file", "Input filename");
    add_value('m', "module", "Native shared-library path or cstd");
    add_value('H', "imports", "Native import header (.ls-h), optional for cstd");
    add_value('n', "instructions", "Instruction budget; 0 disables it");

    auto usage = [&](std::ostream &output) {
        output << "Usage: " << argv[0] << " [mode] [-f filename | filename] [--module library [--imports header.ls-h]]\n"
               << "       " << argv[0] << " -e 'source' [--module library [--imports header.ls-h]] [--instructions count] [-- [args...]]\n"
               << "Without arguments, starts the REPL. File modes require a filename.\n"
               << "Select one mode; --repl accepts an optional preload filename.\n"
               << "In -e mode, arguments after -- are available as argc and argv[0], argv[1], ...\n";
        arguments.help(output);
    };
    char mode = 0;
    std::string input_filename;
    std::string inline_source;
    std::vector<std::string> eval_arguments;
    std::string module_path, imports_path;
    bool has_filename = false;
    bool has_instructions = false;
    mx::ExecutionLimits limits;
    bool help = false;
    try {
        arg::Argument<std::string> argument;
        int code;
        while ((code = arguments.proc(argument)) != -1) {
            if (code == 'h') {
                help = true;
            } else if (code == '-' && mode == 'e' && arguments.options_ended()) {
                eval_arguments.push_back(argument.arg_value);
            } else if (code == '-' || code == 'f') {
                if (has_filename)
                    throw std::runtime_error("Specify only one input filename");
                input_filename = argument.arg_value;
                has_filename = true;
                if (input_filename.empty())
                    throw std::runtime_error("Input filename must not be empty");
            } else if (code == 'n') {
                if (has_instructions)
                    throw std::runtime_error("Specify only one instruction budget");
                const auto &text = argument.arg_value;
                auto result = std::from_chars(text.data(), text.data() + text.size(), limits.instructions);
                if (text.empty() || result.ec != std::errc{} || result.ptr != text.data() + text.size())
                    throw std::runtime_error("Instruction budget must be a nonnegative integer");
                has_instructions = true;
            } else if (code == 'm' || code == 'H') {
                auto &path = code == 'm' ? module_path : imports_path;
                if (!path.empty())
                    throw std::runtime_error("Specify only one native module and import header");
                path = argument.arg_value;
                if (path.empty())
                    throw std::runtime_error("Native module and import header paths must not be empty");
            } else {
                if (mode != 0 && mode != code)
                    throw std::runtime_error("Select only one mode");
                if (code == 'e') {
                    if (mode == 'e')
                        throw std::runtime_error("Specify only one source string");
                    inline_source = argument.arg_value;
                }
                mode = static_cast<char>(code);
            }
        }
        if (help) {
            usage(std::cout);
            return EXIT_SUCCESS;
        }
        if (mode == 'e' && has_filename)
            throw std::runtime_error("--eval cannot be combined with an input filename");
        if (mode != 0 && mode != 'i' && mode != 'e' && !has_filename)
            throw std::runtime_error("This mode requires an input filename");
        if (module_path.empty() && !imports_path.empty())
            throw std::runtime_error("--imports requires --module");
        if ((!module_path.empty() || has_instructions) && mode != 'i' && mode != 'r' && mode != 'p' && mode != 'e' && !(mode == 0 && !has_filename))
            throw std::runtime_error("Native imports and instruction budgets require --repl, --run-program, --print-result, or --eval");
        if (module_path == "cstd")
            module_path = find_cstd_library(argv[0]);
        if (!module_path.empty() && imports_path.empty())
            imports_path = find_cstd_imports(module_path);
    } catch (const arg::ArgException<std::string> &error) {
        std::cerr << error.text() << '\n';
        usage(std::cerr);
        return EXIT_FAILURE;
    } catch (const std::runtime_error &error) {
        std::cerr << "Argument error: " << error.what() << '\n';
        usage(std::cerr);
        return EXIT_FAILURE;
    }

    if (mode == 'i' || (mode == 0 && !has_filename))
        return mx::run_repl(has_filename ? input_filename.c_str() : nullptr, module_path.empty() ? nullptr : module_path.c_str(), imports_path.empty() ? nullptr : imports_path.c_str(), limits);

    bool syntax_only = mode == 's';
    bool syntax_program = mode == 'S';
    bool print_result = mode == 'p';
    bool run_program = mode == 'r' || print_result;
    bool check_program = mode == 'c';

    try {
        if (mode == 'e') {
            mx::Interpreter interpreter(limits);
            if (!module_path.empty())
                interpreter.import_module(module_path, imports_path);
            if (arguments.options_ended())
                load_eval_arguments(interpreter, eval_arguments);
            if (auto result = interpreter.submit(inline_source))
                std::cout << *result << '\n';
            return EXIT_SUCCESS;
        }

        std::ifstream file(input_filename);
        if (!file.is_open()) {
            std::cerr << "Error could not open file: " << input_filename << '\n';
            return EXIT_FAILURE;
        }
        mx::Parser parser(file);
        if (run_program) {
            auto program = parser.parse_program();
            mx::Interpreter interpreter(limits);
            if (!module_path.empty())
                interpreter.import_module(module_path, imports_path);
            interpreter.load(*program);
            auto result = interpreter.call();
            if (print_result) {
                std::visit(
                    [](auto value) {
                        using T = decltype(value);
                        if constexpr (!std::is_same_v<T, std::monostate>)
                            std::cout << "Result: " << value << '\n';
                    },
                    result);
            }
        } else if (check_program) {
            auto program = parser.parse_program();
            mx::SemanticAnalyzer analyzer;
            analyzer.validate(*program);
            std::cout << "Semantic validation passed\n";
        } else if (syntax_program) {
            std::cout << parser.parse_program()->to_string();
        } else if (syntax_only) {
            for (const auto &expression : parser.parse_expressions()) {
                std::cout << expression->to_string() << ";\n";
            }
        } else if (!parser.parse()) {
            std::cerr << "Error: Parsing failed.\n";
            return EXIT_FAILURE;
        }
    } catch (const mx::SemanticException &e) {
        std::cerr << "Semantic error: " << e.what() << '\n';
        return EXIT_FAILURE;
    } catch (mx::ParserException &e) {
        std::cerr << "Exception: " << e.what() << std::endl;
        return EXIT_FAILURE;
    } catch (const std::runtime_error &e) {
        std::cerr << "Execution error: " << e.what() << '\n';
        return EXIT_FAILURE;
    } catch (mx::ParserEOF &e) {
        std::cerr << "Exception: Unexpected EOF.\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
