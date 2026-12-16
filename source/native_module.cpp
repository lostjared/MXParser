#include "native_module.hpp"
#include "MXParser/parser.hpp"
#include <fstream>
#include <sstream>

#ifdef MXPARSER_NATIVE_MODULES
#include "native_path.hpp"
#include <array>
#include <chrono>
#include <thread>
#include <cstring>
#include <exception>
#include <ffi.h>
#include <filesystem>
#include <set>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace mx {
    namespace {
        using S = ScalarKind;
        const Type &bare(const TypePtr &type) { return type->unqualified(); }
        bool input_string(const TypePtr &type) {
            const auto &t = bare(type);
            return t.kind == TypeKind::Pointer && bare(t.element).kind == TypeKind::Scalar && bare(t.element).scalar == S::Char && t.element->top_qualifiers().is_const;
        }
        ffi_type *abi_type(const TypePtr &type, bool result) {
            const auto &t = bare(type);
            if (!result && input_string(type))
                return &ffi_type_pointer;
            if (t.kind == TypeKind::Scalar) {
                switch (t.scalar) {
                case S::Void:
                    if (result)
                        return &ffi_type_void;
                    break;
                case S::Bool:
                    return &ffi_type_uint8;
                case S::Char:
                    return std::is_signed_v<char> ? &ffi_type_schar : &ffi_type_uchar;
                case S::SignedChar:
                    return &ffi_type_schar;
                case S::UnsignedChar:
                    return &ffi_type_uchar;
                case S::Short:
                    return &ffi_type_sshort;
                case S::UnsignedShort:
                    return &ffi_type_ushort;
                case S::Int:
                    return &ffi_type_sint;
                case S::UnsignedInt:
                    return &ffi_type_uint;
                case S::Long:
                    return &ffi_type_slong;
                case S::UnsignedLong:
                    return &ffi_type_ulong;
                case S::LongLong:
                    return &ffi_type_sint64;
                case S::UnsignedLongLong:
                    return &ffi_type_uint64;
                case S::Float:
                    return &ffi_type_float;
                case S::Double:
                    return &ffi_type_double;
                case S::LongDouble:
                    return &ffi_type_longdouble;
                }
            }
            throw std::runtime_error("unsupported module import type: " + type->to_string() + "; use numeric types, void results, or const char * input strings");
        }
        CstdOperation cstd_operation(const std::string &name, const TypePtr &signature, bool has_ellipsis) {
            using O = CstdOperation;
            if (!name.starts_with("cstd_") && name != "mxvk_console_eval")
                return O::None;
            const auto size = Type::scalar_type(S::UnsignedLong);
            const auto void_type = Type::scalar_type(S::Void);
            const auto pointer = Type::pointer(void_type);
            auto matches = [&](O operation, const TypePtr &result, std::vector<TypePtr> parameters) {
                return has_ellipsis == variadic(operation) && signature->equals(*Type::function(result, std::move(parameters)))
                    ? operation : O::None;
            };
            if (name == "cstd_malloc")
                return matches(O::Allocate, pointer, {size});
            if (name == "cstd_calloc")
                return matches(O::AllocateZeroed, pointer, {size, size});
            if (name == "cstd_free")
                return matches(O::Free, void_type, {pointer});
            const auto handle = Type::scalar_type(S::UnsignedLongLong);
            if (name == "cstd_fread")
                return matches(O::ReadBlock, size, {pointer, size, size, handle});
            if (name == "cstd_fwrite")
                return matches(O::WriteBlock, size, {Type::pointer(Type::qualified(void_type, {.is_const = true})), size, size, handle});
            const auto number = Type::scalar_type(S::Int);
            const auto character = Type::scalar_type(S::Char);
            const auto buffer = Type::pointer(character);
            const auto text = Type::pointer(Type::qualified(character, {.is_const = true}));
            if (name == "mxvk_console_eval")
                return matches(O::ConsoleEval, number, {text, number});
            if (name == "cstd_eval")
                return matches(O::Eval, buffer, {text});
            if (name == "cstd_getchar")
                return matches(O::GetChar, number, {});
            if (name == "cstd_fgetc")
                return matches(O::GetFileChar, number, {handle});
            if (name == "cstd_feof")
                return matches(O::FileEof, number, {handle});
            if (name == "cstd_ferror")
                return matches(O::FileError, number, {handle});
            if (name == "cstd_fputc")
                return matches(O::PutFileChar, number, {number, handle});
            if (name == "cstd_fputs")
                return matches(O::PutFileString, number, {text, handle});
            if (name == "cstd_flush_stdout")
                return matches(O::FlushOutput, number, {});
            if (name == "cstd_fflush")
                return matches(O::FlushFile, number, {handle});
            if (name == "cstd_putchar")
                return matches(O::PutChar, number, {number});
            if (name == "cstd_puts")
                return matches(O::PutString, number, {text});
            if (name == "cstd_readfile")
                return matches(O::ReadFile, buffer, {text});
            if (name == "cstd_writefile")
                return matches(O::WriteFile, number, {text, text, text});
            if (!has_ellipsis && name != "cstd_fgets")
                return O::None;
            if (name == "cstd_printf")
                return matches(O::Print, number, {text});
            if (name == "cstd_sprintf")
                return matches(O::PrintString, number, {buffer, text});
            if (name == "cstd_snprintf")
                return matches(O::PrintBounded, number, {buffer, size, text});
            if (name == "cstd_fprintf")
                return matches(O::PrintFile, number, {handle, text});
            if (name == "cstd_scanf")
                return matches(O::Scan, number, {text});
            if (name == "cstd_sscanf")
                return matches(O::ScanString, number, {text, text});
            if (name == "cstd_fscanf")
                return matches(O::ScanFile, number, {handle, text});
            if (name == "cstd_fgets")
                return matches(O::ReadLine, buffer, {buffer, number, handle});
            return O::None;
        }
        class Module {
          public:
            explicit Module(const std::string &path, NativeModuleDispatch dispatch)
                : dispatch(std::move(dispatch)) {
#ifdef _WIN32
                auto wide = native_path(path).wstring();
                handle = LoadLibraryW(wide.c_str());
                if (!handle)
                    throw std::runtime_error("cannot load module " + path + ": Windows error " + std::to_string(GetLastError()));
#else
                handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
                if (!handle)
                    throw std::runtime_error("cannot load module " + path + ": " + dlerror());
#endif
            }
            ~Module() {
#ifdef _WIN32
                FreeLibrary(handle);
#else
                dlclose(handle);
#endif
            }
            template <typename R, typename... Args>
            R invoke(std::string_view name, R (*function)(Args...), Args... args) {
                if (!dispatch)
                    return function(args...);
                if constexpr (std::is_void_v<R>) {
                    dispatch(name, [&] { function(args...); });
                } else {
                    R result{};
                    dispatch(name, [&] { result = function(args...); });
                    return result;
                }
            }
            NativeModuleDispatch dispatch;
            Module(const Module &) = delete;
            Module &operator=(const Module &) = delete;
            void (*symbol(const std::string &name, bool required = true))() {
#ifdef _WIN32
                auto address = GetProcAddress(handle, name.c_str());
                if (!address && required)
                    throw std::runtime_error("cannot find module symbol: " + name);
                return reinterpret_cast<void (*)()>(address);
#else
                dlerror();
                auto address = dlsym(handle, name.c_str());
                auto error = dlerror();
                if (required && (error || !address))
                    throw std::runtime_error("cannot find module symbol " + name + (error ? ": " + std::string(error) : ""));
                if (error)
                    return nullptr;
                return reinterpret_cast<void (*)()>(address);
#endif
            }

          private:
#ifdef _WIN32
            HMODULE handle;
#else
            void *handle;
#endif
        };
        CstdFileAccess bind_stream_access(const std::shared_ptr<Module> &module) {
            auto access = reinterpret_cast<CstdStreamAccess>(module->symbol("cstd_interpreter_stream"));
            return [module, access](unsigned long long handle, const std::function<int(CstdStream)> &operation) {
                struct Context {
                    const std::function<int(CstdStream)> &operation;
                    std::exception_ptr error;
                } context{operation, {}};
                auto status = access(handle, &context, [](void *opaque, CstdStream stream) {
                    auto &context = *static_cast<Context *>(opaque);
                    try {
                        return context.operation(stream);
                    } catch (...) {
                        context.error = std::current_exception();
                        return -1;
                    }
                });
                if (context.error)
                    std::rethrow_exception(context.error);
                return status;
            };
        }
        CstdPathAccess bind_path_access(const std::shared_ptr<Module> &module) {
            const auto open = reinterpret_cast<unsigned long long (*)(const char *, const char *)>(module->symbol("cstd_fopen"));
            const auto close = reinterpret_cast<int (*)(unsigned long long)>(module->symbol("cstd_fclose"));
            const auto with_stream = bind_stream_access(module);
            return [open, close, with_stream](const char *path, const char *mode, const std::function<int(CstdStream)> &operation) {
                const auto handle = open(path, mode);
                if (!handle)
                    return -1;
                int status;
                try {
                    status = with_stream(handle, operation);
                } catch (...) {
                    close(handle);
                    throw;
                }
                return close(handle) == 0 ? status : -1;
            };
        }
        struct Buffer {
            alignas(std::max_align_t) std::array<std::byte, sizeof(long double) + sizeof(ffi_arg)> data{};
            template <typename T> void put(T value) { std::memcpy(data.data(), &value, sizeof(value)); }
            template <typename T> T get() const {
                T value;
                std::memcpy(&value, data.data(), sizeof(value));
                return value;
            }
            template <typename T> ExecutionValue result() const {
                T value;
                if constexpr (std::is_integral_v<T> && sizeof(T) < sizeof(ffi_arg))
                    value = static_cast<T>(get<ffi_arg>());
                else
                    value = get<T>();
                if constexpr (std::is_floating_point_v<T>)
                    return static_cast<double>(value);
                else if constexpr (std::is_unsigned_v<T>)
                    return static_cast<uint64_t>(value);
                else
                    return static_cast<int64_t>(value);
            }
        };
        void argument(Buffer &buffer, const NativeObject &object, S kind) {
            switch (kind) {
            case S::Bool:
                buffer.put(object.as<bool>());
                break;
            case S::Char:
                buffer.put(object.as<char>());
                break;
            case S::SignedChar:
                buffer.put(object.as<signed char>());
                break;
            case S::UnsignedChar:
                buffer.put(object.as<unsigned char>());
                break;
            case S::Short:
                buffer.put(object.as<short>());
                break;
            case S::UnsignedShort:
                buffer.put(object.as<unsigned short>());
                break;
            case S::Int:
                buffer.put(object.as<int>());
                break;
            case S::UnsignedInt:
                buffer.put(object.as<unsigned int>());
                break;
            case S::Long:
                buffer.put(object.as<long>());
                break;
            case S::UnsignedLong:
                buffer.put(object.as<unsigned long>());
                break;
            case S::LongLong:
                buffer.put(object.as<long long>());
                break;
            case S::UnsignedLongLong:
                buffer.put(object.as<unsigned long long>());
                break;
            case S::Float:
                buffer.put(object.as<float>());
                break;
            case S::Double:
                buffer.put(object.as<double>());
                break;
            case S::LongDouble:
                buffer.put(object.as<long double>());
                break;
            case S::Void:
                throw std::runtime_error("void module argument");
            }
        }
        ExecutionValue result(const Buffer &buffer, S kind) {
            switch (kind) {
            case S::Void:
                return {};
            case S::Bool:
                return buffer.result<bool>();
            case S::Char:
                return buffer.result<char>();
            case S::SignedChar:
                return buffer.result<signed char>();
            case S::UnsignedChar:
                return buffer.result<unsigned char>();
            case S::Short:
                return buffer.result<short>();
            case S::UnsignedShort:
                return buffer.result<unsigned short>();
            case S::Int:
                return buffer.result<int>();
            case S::UnsignedInt:
                return buffer.result<unsigned int>();
            case S::Long:
                return buffer.result<long>();
            case S::UnsignedLong:
                return buffer.result<unsigned long>();
            case S::LongLong:
                return buffer.result<long long>();
            case S::UnsignedLongLong:
                return buffer.result<unsigned long long>();
            case S::Float:
                return buffer.result<float>();
            case S::Double:
                return buffer.result<double>();
            case S::LongDouble:
                return buffer.result<long double>();
            }
            throw std::runtime_error("invalid module result");
        }
        struct Function {
            std::shared_ptr<Module> module;
            TypePtr signature;
            void (*address)();
            std::string name;
            ffi_cif cif{};
            std::vector<ffi_type *> arguments;
            Function(std::shared_ptr<Module> module, TypePtr signature, const std::string &name) : module(std::move(module)), signature(std::move(signature)), address(this->module->symbol(name)), name(name) {
                for (const auto &type : this->signature->parameters)
                    arguments.push_back(abi_type(type, false));
                if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, static_cast<unsigned>(arguments.size()), abi_type(this->signature->element, true), arguments.data()) != FFI_OK)
                    throw std::runtime_error("cannot prepare module function: " + name);
            }
            ExecutionValue call(const std::vector<NativeObject> &objects) {
                if (objects.size() != signature->parameters.size())
                    throw std::runtime_error("module function argument count does not match imported signature");
                std::vector<Buffer> buffers(objects.size());
                std::vector<std::string> strings(objects.size());
                std::vector<void *> pointers(objects.size());
                for (size_t i = 0; i < objects.size(); ++i) {
                    if (!objects[i].type()->equals(*signature->parameters[i]))
                        throw std::runtime_error("module function prototype does not match imported signature");
                    if (input_string(signature->parameters[i])) {
                        strings[i] = objects[i].string();
                        buffers[i].put(strings[i].c_str());
                    } else
                        argument(buffers[i], objects[i], bare(signature->parameters[i]).scalar);
                    pointers[i] = buffers[i].data.data();
                }
                Buffer returned;
                const auto call = [&] { ffi_call(&cif, address, returned.data.data(), pointers.data()); };
                if (module->dispatch)
                    module->dispatch(name, call);
                else
                    call();
                return result(returned, bare(signature->element).scalar);
            }
        };
    } // namespace
    NativeModuleImports load_native_module(const std::string &module_path, const std::string &declarations_path, NativeModuleDispatch dispatch) {
        std::ifstream file(native_path(declarations_path));
        if (!file)
            throw std::runtime_error("cannot open import declarations: " + declarations_path);
        Scanner scanner(file);
        std::string source;
        enum class DeclarationKind { Typedef, Function, VariadicFunction };
        std::vector<DeclarationKind> declarations;
        bool declaration = false;
        bool close_variadic = false;
        for (const auto &token : scanner.lex()) {
            mx::TOKEN_TYPE kind = token.get_type();
	    if (kind == TOKEN_TYPE::TOKEN_NULL)
                break;
            if (kind == TOKEN_TYPE::TOKEN_ERROR)
                throw ParserException("invalid import token", SourceLocation::from_token(token));
            auto word = token.get_token();
            if (!declaration) {
                if (word == "typedef") {
                    source += "typedef ";
                    declarations.push_back(DeclarationKind::Typedef);
                } else if (word == "__import__")
                    declarations.push_back(DeclarationKind::Function);
                else
                    throw ParserException("expected __import__ before a function prototype or a typedef declaration", SourceLocation::from_token(token));
                declaration = true;
            } else {
                if (word == "__import__" || word == "{" || word == "}")
                    throw ParserException("expected an imported function prototype or typedef ending in ;", SourceLocation::from_token(token));
                if (close_variadic && word != ")")
                    throw ParserException("expected ) after ... in an import declaration", SourceLocation::from_token(token));
                close_variadic = false;
                if (word == "...") {
                    if (declarations.back() != DeclarationKind::Function || !source.ends_with(", "))
                        throw ParserException("expected , ... after fixed import parameters", SourceLocation::from_token(token));
                    source.resize(source.size() - 2);
                    declarations.back() = DeclarationKind::VariadicFunction;
                    close_variadic = true;
                    continue;
                }
                source += word + " ";
                if (word == ";") {
                    source += '\n';
                    declaration = false;
                }
            }
        }
        if (declaration || declarations.empty())
            throw std::runtime_error("import file must contain __import__ function prototypes ending in ;");
        std::istringstream stream(source);
        Parser parser(stream);
        auto program = parser.parse_program();
        if (program->declarations.size() != declarations.size())
            throw std::runtime_error("use one function prototype per __import__ declaration and one declaration per typedef statement");
        std::set<std::string> names;
        for (size_t i = 0; i < declarations.size(); ++i) {
            const auto &node = program->declarations[i];
            if (declarations[i] == DeclarationKind::Typedef) {
                auto alias = dynamic_cast<DeclarationNode *>(node.get());
                if (!alias || !alias->is_typedef)
                    throw std::runtime_error("expected a typedef declaration");
                continue;
            }
            auto function = dynamic_cast<FunctionNode *>(node.get());
            if (!function || function->body || !function->storage.empty())
                throw std::runtime_error("__import__ requires a function prototype without storage specifiers");
            if (!names.insert(function->name.get_token()).second)
                throw std::runtime_error("duplicate module import: " + function->name.get_token());
            if (!function->type->has_prototype)
                function->type = Type::function(function->type->element, {});
        }
        if (names.empty())
            throw std::runtime_error("import file must contain __import__ function prototypes ending in ;");
        SemanticAnalyzer analyzer;
        analyzer.validate(*program);
        auto module = std::make_shared<Module>(module_path, std::move(dispatch));
        NativeModuleImports imports;
        imports.declarations = program->to_string();
        const bool standard_streams = module->symbol("cstd_interpreter_standard_streams", false) != nullptr;
        if (standard_streams) {
            const std::pair<const char *, unsigned long long> handles[] = {
                {"stdin", cstd_stdin_handle}, {"stdout", cstd_stdout_handle}, {"stderr", cstd_stderr_handle},
            };
            for (const auto &[stream_name, handle] : handles)
                imports.declarations += std::string("const unsigned long long ") + stream_name + " = " + std::to_string(handle) + "ULL;\n";
        }
        for (size_t i = 0; i < declarations.size(); ++i) {
            if (declarations[i] == DeclarationKind::Typedef)
                continue;
            auto &function = dynamic_cast<FunctionNode &>(*program->declarations[i]);
            auto name = function.name.get_token();
            auto signature = analyzer.symbols().lookup(name)->type;
            const bool variadic = declarations[i] == DeclarationKind::VariadicFunction;
            if (name == "cstd_dir_path" && !variadic) {
                const auto number = Type::scalar_type(S::Int);
                const auto handle = Type::scalar_type(S::UnsignedLongLong);
                const auto buffer = Type::pointer(Type::scalar_type(S::Char));
                if (signature->equals(*Type::function(number, {handle, number, buffer, number}))) {
                    const auto path = reinterpret_cast<int (*)(unsigned long long, int, char *, int)>(module->symbol(name));
                    imports.functions.push_back({name, signature, [module, path](const std::vector<NativeObject> &args) -> ExecutionValue {
                        const auto directory = args[0].as<unsigned long long>();
                        const int entry = args[1].as<int>();
                        const int capacity = args[3].as<int>();
                        if (capacity < 0)
                            return int64_t(-1);
                        const int length = path(directory, entry, nullptr, 0);
                        if (length < 0 || length >= capacity)
                            return int64_t(length);
                        std::vector<char> bytes(static_cast<std::size_t>(length) + 1);
                        const int written = path(directory, entry, bytes.data(), length + 1);
                        if (written == length) {
                            const auto &destination = args[2];
                            destination.at(length);
                            for (std::size_t i = 0; i < bytes.size(); ++i)
                                destination.at(i).set(int64_t(bytes[i]));
                        }
                        return int64_t(written);
                    }, CstdOperation::None, {}, {}, {}});
                    continue;
                }
            }
            const auto operation = cstd_operation(name, signature, variadic);
            if (operation == CstdOperation::ConsoleEval) {
                auto entry = reinterpret_cast<const InteractiveConsole *(*)()>(module->symbol("mxvk_interpreter_console"));
                const auto *console = entry();
                if (!console || !console->begin || !console->poll || !console->read || !console->write || !console->flush || !console->end)
                    throw std::runtime_error("module does not provide an interactive console: " + name);
                const auto read_pending = reinterpret_cast<int (*)()>(module->symbol("mxvk_interpreter_console_read_pending", false));
                auto bound = std::make_shared<BoundInteractiveConsole>();
                bound->begin = [module, console, read_pending](int background) {
                    if (module->dispatch && !read_pending)
                        throw std::runtime_error("MXVK console dispatch requires an updated MXVK module");
                    return module->invoke("console_begin", console->begin, background);
                };
                bound->poll = [module, console] { return module->invoke("console_poll", console->poll); };
                bound->read = [module, console, read_pending] {
                    if (!module->dispatch)
                        return console->read();
                    // Input waits on the script thread while each poll renders on the video thread.
                    for (;;) {
                        const int byte = module->invoke("console_read", read_pending);
                        if (byte != console_input_pending)
                            return byte;
                        std::this_thread::sleep_for(std::chrono::milliseconds(8));
                    }
                };
                bound->write = [module, console](const char *data, std::size_t size) {
                    module->invoke("console_write", console->write, data, size);
                };
                bound->flush = [module, console] { module->invoke("console_flush", console->flush); };
                bound->end = [module, console] { module->invoke("console_end", console->end); };
                imports.functions.push_back({name, signature, {}, operation, {}, {}, std::move(bound)});
                continue;
            }
            if (operation != CstdOperation::None && !plain_output(operation) && !interactive_stdio(operation)) {
                const bool block = operation == CstdOperation::ReadBlock || operation == CstdOperation::WriteBlock;
                const bool uses_stream = operation == CstdOperation::PrintFile || operation == CstdOperation::ScanFile ||
                                  operation == CstdOperation::ReadLine || block;
                const bool path = operation == CstdOperation::ReadFile || operation == CstdOperation::WriteFile;
                if (block && !standard_streams)
                    throw std::runtime_error("module does not support cstd block I/O: " + name);
                if (operation == CstdOperation::Eval)
                    module->symbol("cstd_interpreter_eval");
                else if (!uses_stream && !path)
                    module->symbol(operation >= CstdOperation::Print ? "cstd_interpreter_stream" : "cstd_interpreter_memory");
                imports.functions.push_back({name, signature, {}, operation, uses_stream ? bind_stream_access(module) : CstdFileAccess{},
                                             path ? bind_path_access(module) : CstdPathAccess{}, {}});
                continue;
            }
            if (variadic)
                throw std::runtime_error("unsupported variadic module import: " + name);
            auto bound = std::make_shared<Function>(module, signature, name);
            imports.functions.push_back({name, signature, [bound](const auto &arguments) { return bound->call(arguments); },
                                         standard_streams ? operation : CstdOperation::None, {}, {}, {}});
        }
        return imports;
    }
} // namespace mx
#else
namespace mx {
    NativeModuleImports load_native_module(const std::string &, const std::string &, NativeModuleDispatch) { throw std::runtime_error("native modules are disabled; rebuild with WITH_NATIVE_MODULES=ON and libffi"); }
} // namespace mx
#endif
