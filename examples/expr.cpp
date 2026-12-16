#include "repl.hpp"
#include "../source/native_path.hpp"
#include <MXParser/argx.hpp>
#include <MXParser/ast.hpp>
#include <MXParser/interpreter.hpp>
#include <MXParser/parser.hpp>
#include <MXParser/semantic.hpp>
#include <MXLex/scanner.hpp>
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#ifndef LS_C_INSTALLED_MODULE_LIBDIR
#define LS_C_INSTALLED_MODULE_LIBDIR "../lib"
#endif
#ifndef LS_C_INSTALLED_MODULE_IMPORTDIR
#define LS_C_INSTALLED_MODULE_IMPORTDIR "../share/ls-c"
#endif

namespace {
    namespace fs = std::filesystem;
    using mx::native_path;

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
        return fs::canonical(native_path(command), error);
    }

    std::vector<std::string> split_paths(std::string_view paths, bool allow_empty = false) {
        std::error_code error;
        if (fs::is_regular_file(native_path(paths), error))
            return {std::string(paths)};
        std::vector<std::string> result;
        for (;;) {
            const auto comma = paths.find(',');
            auto item = paths.substr(0, comma);
            const auto first = item.find_first_not_of(" \t\r\n");
            if (first != std::string_view::npos)
                item = item.substr(first, item.find_last_not_of(" \t\r\n") - first + 1);
            else
                item = {};
            if (item.empty() && !allow_empty)
                throw std::runtime_error("Native module names and paths must not be empty");
            result.emplace_back(item);
            if (comma == std::string_view::npos)
                return result;
            paths.remove_prefix(comma + 1);
        }
    }

    fs::path find_module_library(const std::string &name, const fs::path &executable) {
        const auto path = native_path(name);
        std::error_code error;
        if (path.has_parent_path() || (path.has_extension() && fs::is_regular_file(path, error)))
            return fs::absolute(path);

#if defined(_WIN32)
        constexpr const char *extension = ".dll";
#elif defined(__APPLE__)
        constexpr const char *extension = ".dylib";
#else
        constexpr const char *extension = ".so";
#endif
        std::vector<fs::path> filenames;
        if (path.has_extension())
            filenames.push_back(path);
        else {
            auto add_name = [&](const std::string &base) {
                auto filename = base + extension;
#ifdef _WIN32
                filenames.push_back(native_path(filename));
                filenames.push_back(native_path("lib" + filename));
#else
                filenames.push_back(native_path("lib" + filename));
                filenames.push_back(native_path(filename));
#endif
            };
            add_name(name);
            if (!name.starts_with("ls-"))
                add_name("ls-" + name);
        }
        std::vector<fs::path> locations;
        if (!executable.empty()) {
            const auto directory = executable.parent_path();
            locations = {directory, directory / LS_C_INSTALLED_MODULE_LIBDIR};
        }
        locations.push_back(fs::current_path());
        for (const auto &location : locations)
            for (const auto &filename : filenames) {
                const auto candidate = location / filename;
                if (fs::is_regular_file(candidate, error))
                    return candidate;
            }
        if (fs::is_regular_file(path, error))
            return fs::absolute(path);
        // An explicit filename may also be found by the system's shared-library loader.
        if (path.has_extension())
            return path;
        throw std::runtime_error("Could not find the shared library for module '" + name + "'; specify its path with --module");
    }

    std::vector<fs::path> module_headers(const fs::path &library) {
        const auto filename = utf8_path(library.filename());
        const auto version = filename.find(".so.");
        const auto stem = version == std::string::npos ? utf8_path(library.stem()) : filename.substr(0, version);
        std::string_view name(stem);
        if (name.starts_with("lib"))
            name.remove_prefix(3);
        std::vector<fs::path> headers{native_path(std::string(name) + ".ls-h")};
        if (name.starts_with("ls-"))
            headers.push_back(native_path(std::string(name.substr(3)) + ".ls-h"));
        if (name != stem)
            headers.push_back(native_path(stem + ".ls-h"));
        return headers;
    }

    std::string find_module_imports(const fs::path &library) {
        std::error_code error;
        std::vector<fs::path> libraries{library};
        const auto resolved = fs::canonical(library, error);
        if (!error && resolved != library)
            libraries.push_back(resolved);
        for (bool installed : {false, true})
            for (const auto &candidate : libraries) {
                const auto directory = installed ? candidate.parent_path() / LS_C_INSTALLED_MODULE_IMPORTDIR : candidate.parent_path();
                for (const auto &header : module_headers(candidate))
                    if (fs::is_regular_file(directory / header, error))
                        return utf8_path(directory / header);
            }
        if (module_headers(library).front() == "cstd.ls-h" && fs::is_regular_file("modules/cstd/cstd.ls-h", error))
            return "modules/cstd/cstd.ls-h";
        throw std::runtime_error("Could not find an import header for '" + utf8_path(library) + "'; specify its path with --imports");
    }

    void append_stdin_arguments(std::vector<std::string> &arguments) {
#ifdef _WIN32
        if (_setmode(_fileno(stdin), _O_BINARY) == -1)
            throw std::runtime_error("Could not set stdin to binary mode for --args0");
#endif
        std::string argument;
        while (std::getline(std::cin, argument, '\0')) {
            if (std::cin.eof())
                throw std::runtime_error("Unterminated argument on stdin; --args0 requires a NUL after each argument");
            arguments.push_back(std::move(argument));
        }
        if (std::cin.bad() || !std::cin.eof())
            throw std::runtime_error("Could not read arguments from stdin");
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

    std::string read_helpers(const std::vector<std::string> &filenames) {
        std::string source;
        for (const auto &filename : filenames) {
            std::ifstream file(native_path(filename), std::ios::binary);
            if (!file)
                throw std::runtime_error("Could not open helper file: " + filename);
            try {
                source.append(std::istreambuf_iterator<char>(file), {});
            } catch (const std::ios_base::failure &) {
                throw std::runtime_error("Could not read helper file: " + filename);
            }
            source += '\n';
        }
        return source;
    }

    void read_source_modules(std::string &source, const char *command,
                             std::vector<mx::ModulePaths> &modules) {
        if (source.find("using") == std::string::npos)
            return;
        std::istringstream input(source);
        mx::Scanner scanner(input);
        auto tokens = scanner.lex();
        auto offset = [&](const mx::Token &token) {
            std::size_t start = 0;
            for (std::size_t line = 1; line < token.get_line(); ++line)
                start = source.find('\n', start) + 1;
            return start + token.get_column() - 1;
        };
        for (auto token = tokens.begin(); token != tokens.end() &&
             (*token).get_type() == mx::TOKEN_TYPE::IDENTIFIER && (*token).get_token() == "using"; ++token) {
            const auto start = offset(*token);
            if (++token == tokens.end() || (*token).get_type() != mx::TOKEN_TYPE::IDENTIFIER)
                throw std::runtime_error("Expected a module name after using");
            const auto name = (*token).get_token();
            if (++token == tokens.end() || (*token).get_char_type() != mx::CHAR_TYPE::CHAR_SEMICOLON)
                throw std::runtime_error("Expected ';' after using " + name);
            const auto header = native_path(name + ".ls-h");
            if (std::ranges::none_of(modules, [&](const auto &module) {
                    const auto headers = module_headers(native_path(module.library));
                    return std::ranges::find(headers, header) != headers.end();
                })) {
                const auto library = find_module_library(name, executable_path(command));
                modules.push_back({utf8_path(library), find_module_imports(library)});
            }
            // Preserve source locations after consuming the directive.
            const auto end = offset(*token) + 1;
            for (auto i = start; i < end; ++i)
                if (source[i] != '\r' && source[i] != '\n')
                    source[i] = ' ';
        }
    }
} // namespace

#ifdef _WIN32
static int run(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
    arg::Argz<std::string> arguments(argc, argv);
    auto add_flag = [&](char code, const std::string &name, const std::string &description) { arguments.addFlag(code, description).addFlag(code, name, description); };
    auto add_value = [&](char code, const std::string &name, const std::string &description) { arguments.addFlagValue(code, description).addFlagValue(code, name, description); };
    arguments.addFlag('?', "help", "Show usage and options");
    arguments.addFlag('h', "Load helper source files (with no filenames, show help)");
    arguments.addFlagValue('h', "helpers", "Load one or more helper source files");
    add_flag('s', "syntax", "Print expression syntax");
    add_flag('S', "syntax-program", "Print translation-unit syntax");
    add_flag('c', "check-program", "Validate a translation unit");
    add_flag('r', "run-program", "Execute main and print program output");
    add_flag('p', "print-result", "Execute main and also print its result");
    add_flag('i', "repl", "Start the REPL, optionally preloading a file");
    add_value('e', "eval", "Evaluate a source string and print its expression value");
    add_value('f', "file", "Input filename");
    add_value('m', "module", "Comma-separated native module names or shared-library paths");
    add_value('H', "imports", "Optional comma-separated import headers (.ls-h), in module order");
    add_value('n', "instructions", "Instruction budget; 0 disables it");
    arguments.addFlag('0', "args0", "Append NUL-terminated arguments from stdin in -r, -p, or -e mode");

    auto usage = [&](std::ostream &output) {
        output << "Usage: " << argv[0] << " [mode] [-f filename | filename] [--module name[,name...] [--imports header.ls-h[,header.ls-h...]]]\n"
               << "       " << argv[0] << " [-m modules] (-r | -p) [-f] filename [-h helper.c ...] [--args0] [-- [args...]]\n"
               << "       " << argv[0] << " -e 'source' [-m modules] [-h helper.c ...] [--instructions count] [--args0] [-- [args...]]\n"
               << "Without arguments, starts the REPL. File modes require a filename.\n"
               << "Select one mode; --repl accepts an optional preload filename.\n"
               << "In -e mode, arguments after -- start at argv[0].\n"
               << "In -r and -p modes, main(int argc, char **argv) gets the filename at argv[0]\n"
               << "and arguments after -- starting at argv[1].\n";
        arguments.help(output);
    };
    char mode = 0;
    std::string input_filename;
    std::string inline_source;
    std::vector<std::string> helper_filenames;
    std::vector<std::string> program_arguments;
    std::string module_option, imports_option;
    std::vector<mx::ModulePaths> modules;
    bool has_filename = false;
    bool has_instructions = false;
    bool args_from_stdin = false;
    mx::ExecutionLimits limits;
    bool help = false;
    bool reading_helpers = false;
    try {
        arg::Argument<std::string> argument;
        int code;
        while ((code = arguments.proc(argument)) != -1) {
            if (reading_helpers && code == '-' && !arguments.options_ended()) {
                helper_filenames.push_back(argument.arg_value);
                continue;
            }
            reading_helpers = false;
            if (code == '?') {
                help = true;
            } else if (code == 'h') {
                if (argument.arg_name == "helpers") {
                    helper_filenames.push_back(argument.arg_value);
                    reading_helpers = true;
                } else {
                    // Argz counts arguments after argv[0].
                    const auto next = arguments.count() + 1;
                    if (next < static_cast<size_t>(argc)) {
                        const std::string_view token(argv[next]);
                        reading_helpers = token.size() < 2 || token.front() != '-';
                    }
                    help = help || !reading_helpers;
                }
            } else if (code == '0') {
                args_from_stdin = true;
            } else if (code == '-' && arguments.options_ended() && (mode == 'e' || (has_filename && (mode == 'r' || mode == 'p')))) {
                program_arguments.push_back(argument.arg_value);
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
                auto &option = code == 'm' ? module_option : imports_option;
                if (!option.empty())
                    throw std::runtime_error("Specify each module or import option once, with a comma-separated list");
                option = argument.arg_value;
                if (option.empty())
                    throw std::runtime_error("Native module and import lists must not be empty");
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
        if (!helper_filenames.empty() && mode != 'e' && mode != 'r' && mode != 'p')
            throw std::runtime_error("--helpers requires --run-program, --print-result, or --eval");
        for (const auto &filename : helper_filenames)
            if (filename.empty())
                throw std::runtime_error("Helper filename must not be empty");
        if (args_from_stdin && mode != 'r' && mode != 'p' && mode != 'e')
            throw std::runtime_error("--args0 requires --run-program, --print-result, or --eval");
        if (module_option.empty() && !imports_option.empty())
            throw std::runtime_error("--imports requires --module");
        if ((!module_option.empty() || has_instructions) && mode != 'i' && mode != 'r' && mode != 'p' && mode != 'e' && !(mode == 0 && !has_filename))
            throw std::runtime_error("Native imports and instruction budgets require --repl, --run-program, --print-result, or --eval");
        if (!module_option.empty()) {
            const auto names = split_paths(module_option);
            auto headers = imports_option.empty() ? std::vector<std::string>(names.size()) : split_paths(imports_option, true);
            if (headers.size() != names.size())
                throw std::runtime_error("--imports requires one entry per module");
            const auto executable = executable_path(argv[0]);
            for (size_t i = 0; i < names.size(); ++i) {
                const auto library = find_module_library(names[i], executable);
                if (headers[i].empty())
                    headers[i] = find_module_imports(library);
                modules.push_back({utf8_path(library), std::move(headers[i])});
            }
        }
    } catch (const arg::ArgException<std::string> &error) {
        std::cerr << error.text() << '\n';
        usage(std::cerr);
        return EXIT_FAILURE;
    } catch (const std::runtime_error &error) {
        std::cerr << "Argument error: " << error.what() << '\n';
        usage(std::cerr);
        return EXIT_FAILURE;
    }

    bool syntax_only = mode == 's';
    bool syntax_program = mode == 'S';
    bool print_result = mode == 'p';
    bool run_program = mode == 'r' || print_result;
    bool check_program = mode == 'c';

    try {
        if (mode == 'i' || (mode == 0 && !has_filename)) {
            std::string preload;
            if (has_filename) {
                std::ifstream input(native_path(input_filename), std::ios::binary);
                if (!input)
                    throw std::runtime_error("Cannot open file: " + input_filename);
                preload.assign(std::istreambuf_iterator<char>(input), {});
                read_source_modules(preload, argv[0], modules);
            }
            return mx::run_repl(preload, modules, limits);
        }

        if (args_from_stdin)
            append_stdin_arguments(program_arguments);
        if (mode == 'e') {
            mx::Interpreter interpreter(limits);
            for (const auto &module : modules)
                interpreter.import_module(module.library, module.imports);
            if (!helper_filenames.empty()) {
                std::istringstream source(read_helpers(helper_filenames));
                interpreter.load(source);
            }
            if (arguments.options_ended() || args_from_stdin)
                load_eval_arguments(interpreter, program_arguments);
            if (auto result = interpreter.submit(inline_source))
                std::cout << *result << '\n';
            return EXIT_SUCCESS;
        }

        std::ifstream file(native_path(input_filename), std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Error could not open file: " << input_filename << '\n';
            return EXIT_FAILURE;
        }
        if (run_program) {
            std::string source{std::istreambuf_iterator<char>(file), {}};
            read_source_modules(source, argv[0], modules);
            mx::Interpreter interpreter(limits);
            for (const auto &module : modules)
                interpreter.import_module(module.library, module.imports);
            if (!helper_filenames.empty())
                source.insert(0, read_helpers(helper_filenames));
            std::istringstream input(std::move(source));
            interpreter.load(input);
            program_arguments.insert(program_arguments.begin(), input_filename);
            auto result = interpreter.call_main(program_arguments);
            if (print_result) {
                std::visit(
                    [](auto value) {
                        using T = decltype(value);
                        if constexpr (!std::is_same_v<T, std::monostate>)
                            std::cout << "Result: " << value << std::endl;
                    },
                    result);
            }
            return EXIT_SUCCESS;
        }

        mx::Parser parser(file);
        if (check_program) {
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
    } catch (const mx::ParserEOF &) {
        std::cerr << "Exception: Unexpected EOF.\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
    std::vector<std::string> utf8;
    utf8.reserve(argc);
    std::vector<char *> arguments;
    arguments.reserve(static_cast<size_t>(argc) + 1);
    for (int i = 0; i < argc; ++i) {
        utf8.push_back(utf8_path(argv[i]));
        arguments.push_back(utf8.back().data());
    }
    arguments.push_back(nullptr);
    return run(argc, arguments.data());
}
#endif
