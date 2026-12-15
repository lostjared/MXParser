#include "MXParser/interpreter.hpp"
#include "MXParser/parser.hpp"
#include "arithmetic.hpp"
#include "cstd_scan.hpp"
#include "native_module.hpp"
#include <algorithm>
#include <bit>
#include <bitset>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <new>
#include <set>
#include <span>
#include <sstream>
#include <unordered_map>

namespace mx {
    namespace {
        using K = TypeKind;
        using S = ScalarKind;
        bool builtin_print(const std::string &name) { return name == "lsprintf" || name == "printf"; }
        TypePtr bare(TypePtr type) {
            while (type->kind == K::Qualified || (type->kind == K::Named && type->element))
                type = type->element;
            return type;
        }
        bool floating(TypePtr type) {
            auto t = bare(type);
            return t->kind == K::Scalar && (t->scalar == S::Float || t->scalar == S::Double || t->scalar == S::LongDouble);
        }
        bool unsigned_type(TypePtr type) {
            auto s = bare(type)->scalar;
            return s == S::Bool || s == S::UnsignedChar || s == S::UnsignedShort || s == S::UnsignedInt || s == S::UnsignedLong || s == S::UnsignedLongLong;
        }
        bool aggregate(TypePtr type) {
            auto t = bare(type);
            return t->kind == K::Array || (t->kind == K::Tagged && t->tag == TagKind::Struct);
        }
        size_t size_of(TypePtr type) { return ScalarDataModel::size_of(type); }
        uint64_t mask(TypePtr type) {
            auto bits = size_of(type) * 8;
            return bits == 64 ? UINT64_MAX : (uint64_t(1) << bits) - 1;
        }
        int64_t signed_bits(uint64_t value, TypePtr type) {
            auto bits = size_of(type) * 8;
            value &= mask(type);
            if (bits < 64 && (value & (uint64_t(1) << (bits - 1))))
                value |= ~mask(type);
            return std::bit_cast<int64_t>(value);
        }
        struct Allocation;
        struct Pointer {
            Allocation *allocation = nullptr;
            size_t offset = 0, lower = 0, upper = 0;
        };
        struct Snapshot;
        struct Value {
            TypePtr type = Type::scalar_type(S::Void);
            std::variant<std::monostate, uint64_t, double, Pointer, std::shared_ptr<Snapshot>> data;
        };
        struct Cell {
            Value value;
            bool initialized = false;
            bool readonly = false;
        };
        enum class AllocationKind { Declared, Heap, ZeroedHeap };
        struct Allocation {
            uintptr_t address = 0;
            bool alive = true;
            size_t size = 0;
            AllocationKind kind = AllocationKind::Declared;
            std::map<size_t, Cell> cells;
        };
        struct Snapshot {
            std::map<size_t, Cell> cells;
        };
        struct Reference {
            Pointer pointer;
            TypePtr type;
        };
        bool assignment(const std::string &op) { return op == "=" || op == "+=" || op == "-=" || op == "*=" || op == "/=" || op == "%=" || op == "<<=" || op == ">>=" || op == "&=" || op == "^=" || op == "|="; }
        std::vector<unsigned char> decode(const std::string &text) {
            std::vector<unsigned char> result;
            for (size_t i = 1; i + 1 < text.size(); ++i) {
                unsigned value = static_cast<unsigned char>(text[i]);
                if (text[i] == '\\') {
                    char c = text[++i];
                    if (c >= '0' && c <= '7') {
                        value = c - '0';
                        for (int n = 1; n < 3 && i + 2 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '7'; ++n)
                            value = value * 8 + text[++i] - '0';
                    } else if (c == 'x') {
                        value = 0;
                        while (i + 2 < text.size()) {
                            auto hex_char = text[i + 1];
                            unsigned digit = hex_char >= '0' && hex_char <= '9' ? hex_char - '0' : hex_char >= 'a' && hex_char <= 'f' ? hex_char - 'a' + 10 : hex_char >= 'A' && hex_char <= 'F' ? hex_char - 'A' + 10 : 16;
                            if (digit == 16)
                                break;
                            value = value * 16 + digit;
                            ++i;
                        }
                    } else {
                        const std::string escapes = "abfnrtv\\'\"?";
                        const std::vector<unsigned> values = {7, 8, 12, 10, 13, 9, 11, 92, 39, 34, 63};
                        value = values.at(escapes.find(c));
                    }
                }
                result.push_back(static_cast<unsigned char>(value));
            }
            return result;
        }
    } // namespace
    struct NativeObject::State {
        std::weak_ptr<int> lifetime;
        TypePtr type;
        std::function<ExecutionValue()> read;
        std::function<void(const ExecutionValue &)> write;
        std::function<NativeObject(size_t)> element;
        std::function<NativeObject(const std::string &)> field;
        std::function<std::string()> text;
        void check() const {
            if (lifetime.expired())
                throw std::runtime_error("native object used outside its callback");
        }
    };
    NativeObject::NativeObject(std::shared_ptr<State> state) : state(std::move(state)) {}
    TypePtr NativeObject::type() const {
        state->check();
        return state->type;
    }
    ExecutionValue NativeObject::value() const {
        state->check();
        return state->read();
    }
    void NativeObject::set(const ExecutionValue &value) const {
        state->check();
        state->write(value);
    }
    NativeObject NativeObject::dereference() const {
        state->check();
        if (state->type->unqualified().kind != K::Pointer)
            throw std::runtime_error("dereference requires a pointer");
        return state->element(0);
    }
    NativeObject NativeObject::at(size_t index) const {
        state->check();
        return state->element(index);
    }
    NativeObject NativeObject::member(const std::string &name) const {
        state->check();
        return state->field(name);
    }
    std::string NativeObject::string() const {
        state->check();
        return state->text();
    }

    struct Interpreter::Implementation {
        SemanticAnalyzer analyzer;
        std::unordered_map<std::string, NativeCallback> callbacks;
        std::set<std::string> variadic_callbacks;
        struct ImportedFunction {
            TypePtr signature;
            CstdOperation operation;
            CstdFileAccess file_access;
            CstdPathAccess path_access;
            std::shared_ptr<const BoundInteractiveConsole> console;
        };
        std::unordered_map<std::string, ImportedFunction> imported_functions;
        std::string imported_source;
        std::function<bool()> interrupt_handler;
        bool in_callback = false;
        ExecutionLimits limits;
        size_t remaining = 0;
        std::string *eval_output = nullptr;
        const BoundInteractiveConsole *console_io = nullptr;
        std::function<int()> host_read;
        std::function<void(std::string_view)> host_write;
        bool has_console_io() const { return console_io || host_read; }
        void flush_console() {
            if (console_io)
                console_io->flush();
        }
        std::optional<int> console_lookahead;
        bool console_eof = false;
        unsigned console_ticks = 0;
        SourceLocation location;
        explicit Implementation(ExecutionLimits limits) : limits(limits) {}
        [[noreturn]] void fail(const std::string &message) const { throw ExecutionException(message, location); }
        void require(bool condition, const std::string &message) const {
            if (!condition)
                fail(message);
        }
        void tick() {
            require(!interrupt_handler || !interrupt_handler(), "execution interrupted");
            if (console_io && ++console_ticks == 256) {
                console_ticks = 0;
                require(console_io->poll(), "execution interrupted");
            }
            if (limits.instructions != 0) {
                require(remaining > 0, "instruction limit exceeded");
                --remaining;
            }
        }
        enum class Action { Nop, Expression, Declaration, Test, Jump, Selection, Return };
        struct Instruction {
            Action action = Action::Nop;
            const ASTNode *node = nullptr;
            const ExprNode *expression = nullptr;
            size_t target = 0;
            std::vector<size_t> path;
            std::vector<std::pair<uint64_t, size_t>> cases;
            TypePtr control_type;
        };
        struct Plan {
            const FunctionNode *function = nullptr;
            std::vector<Instruction> code;
            std::vector<size_t> labels;
            std::vector<std::vector<const SemanticSymbol *>> locals{1};
        };
        std::unordered_map<std::string, Plan> functions;
        std::vector<std::unique_ptr<ProgramNode>> submissions;
        std::string session_source;
        size_t declaration_count = 0;
        size_t query_count = 0;
        using Objects = std::unordered_map<const SemanticSymbol *, Reference>;
        Objects globals;
        std::vector<std::unique_ptr<Allocation>> allocations;
        uintptr_t next_address = 0x10000;
        std::unordered_map<const LiteralNode *, Reference> strings;
        struct Scope {
            size_t id;
            Objects objects;
        };
        struct Frame {
            Plan *plan;
            std::vector<Scope> scopes;
            std::vector<Allocation *> temporaries;
        };
        std::vector<std::unique_ptr<Frame>> frames;
        ~Implementation() {
            for (auto &[symbol, ref] : globals) {
                (void)symbol;
                ref.pointer.allocation->alive = false;
            }
        }
        Value integer(uint64_t bits, TypePtr type = Type::scalar_type(S::Int)) { return {type, bits & mask(type)}; }
        Value from_public(const ExecutionValue &value) {
            if (auto n = std::get_if<int64_t>(&value))
                return integer(std::bit_cast<uint64_t>(*n), Type::scalar_type(S::LongLong));
            if (auto n = std::get_if<uint64_t>(&value))
                return integer(*n, Type::scalar_type(S::UnsignedLongLong));
            if (auto n = std::get_if<double>(&value))
                return {Type::scalar_type(S::Double), *n};
            return {};
        }
        ExecutionValue to_public(const Value &value) {
            if (auto n = std::get_if<uint64_t>(&value.data))
                return unsigned_type(value.type) ? ExecutionValue(*n) : ExecutionValue(signed_bits(*n, value.type));
            if (auto n = std::get_if<double>(&value.data))
                return *n;
            if (std::holds_alternative<std::monostate>(value.data))
                return std::monostate{};
            fail("object is not a scalar value");
        }
        NativeObject native_object(Reference ref, const std::shared_ptr<int> &lifetime) {
            auto state = std::make_shared<NativeObject::State>();
            state->lifetime = lifetime;
            state->type = ref.type;
            state->read = [this, ref] { return to_public(load(ref)); };
            state->write = [this, ref](const ExecutionValue &value) {
                require(!ref.type->top_qualifiers().is_const, "write to const object");
                require(!std::holds_alternative<std::monostate>(value), "cannot store void value");
                require(!aggregate(ref.type), "set requires a scalar object");
                store(ref, from_public(value));
            };
            std::weak_ptr<int> weak = lifetime;
            state->element = [this, ref, weak](size_t index) {
                auto t = bare(ref.type);
                require(t->kind == K::Array || t->kind == K::Pointer, "index requires an array or pointer");
                Reference child;
                if (t->kind == K::Array) {
                    require(index < *t->bound, "out-of-bounds native array access");
                    child = array_element(ref, index);
                    child.type = Type::qualified(child.type, ref.type->top_qualifiers());
                } else {
                    auto pointer = std::get<Pointer>(load(ref).data);
                    auto width = size_of(t->element);
                    require(width && pointer.offset <= pointer.upper && index <= (pointer.upper - pointer.offset) / width, "out-of-bounds native pointer access");
                    pointer.offset += index * width;
                    child = {pointer, t->element};
                }
                access(child);
                return native_object(child, weak.lock());
            };
            state->field = [this, ref, weak](const std::string &name) {
                auto t = bare(ref.type);
                require(t->kind == K::Tagged && t->tag == TagKind::Struct, "member requires a struct object");
                for (const auto &field : analyzer.members(t))
                    if (field.name == name) {
                        auto child = member(ref, Type::qualified(field.type, ref.type->top_qualifiers()), field.offset);
                        access(child);
                        return native_object(child, weak.lock());
                    }
                fail("unknown native object member: " + name);
            };
            state->text = [this, ref] { return c_string(load(ref)); };
            return NativeObject(std::move(state));
        }
        Value invoke_native(const std::string &name, const std::vector<Value> &arguments, const NativeCallback &callback, TypePtr signature) {
            if (!signature) {
                auto symbol = analyzer.symbols().lookup(name);
                require(symbol && symbol->kind == SemanticSymbolKind::Function, "native function requires a C prototype: " + name);
                signature = symbol->type;
            }
            signature = bare(signature);
            if (auto imported = imported_functions.find(name); imported != imported_functions.end())
                require(signature->equals(*imported->second.signature), "module function prototype does not match imported signature: " + name);
            require(signature->has_prototype, "native function requires a C prototype: " + name);
            const size_t fixed = signature->parameters.size();
            const bool variadic = variadic_callbacks.contains(name);
            require(variadic ? arguments.size() >= fixed : arguments.size() == fixed,
                    "wrong argument count for " + name);
            require(bare(signature->element)->kind == K::Scalar, "native callbacks return scalars or void only");
            tick();
            auto lifetime = std::make_shared<int>(0);
            std::vector<Allocation *> temporaries;
            std::vector<NativeObject> objects;
            try {
                for (size_t i = 0; i < arguments.size(); ++i) {
                    const auto &type = i < fixed ? signature->parameters[i] : arguments[i].type;
                    auto ref = allocate(type, false);
                    temporaries.push_back(ref.pointer.allocation);
                    store(ref, arguments[i], true);
                    objects.push_back(native_object(ref, lifetime));
                }
                in_callback = true;
                auto result = callback(objects);
                in_callback = false;
                lifetime.reset();
                for (auto allocation : temporaries)
                    allocation->alive = false;
                require(bare(signature->element)->scalar == S::Void || !std::holds_alternative<std::monostate>(result), "native callback returned void for a non-void function");
                return convert(from_public(result), signature->element);
            } catch (const std::exception &error) {
                in_callback = false;
                lifetime.reset();
                for (auto allocation : temporaries)
                    allocation->alive = false;
                fail("native callback " + name + ": " + error.what());
            } catch (...) {
                in_callback = false;
                lifetime.reset();
                for (auto allocation : temporaries)
                    allocation->alive = false;
                fail("native callback " + name + " threw an unknown exception");
            }
        }
        uint64_t bits(const Value &value) {
            require(std::holds_alternative<uint64_t>(value.data), "integer operand required");
            return std::get<uint64_t>(value.data);
        }
        long double numeric(const Value &value) {
            if (auto p = std::get_if<double>(&value.data))
                return *p;
            auto n = bits(value);
            return unsigned_type(value.type) ? static_cast<long double>(n) : static_cast<long double>(signed_bits(n, value.type));
        }
        bool truth(const Value &value) {
            if (auto p = std::get_if<Pointer>(&value.data)) {
                if (p->allocation)
                    require(p->allocation->alive, "pointer to expired object");
                return bool(p->allocation);
            }
            return numeric(value) != 0;
        }
        Value convert(Value value, TypePtr type) {
            auto t = bare(type);
            if (t->kind == K::Scalar && t->scalar == S::Void)
                return {};
            if (aggregate(type)) {
                require(aggregate(value.type) && bare(value.type)->tag_identity == t->tag_identity, "incompatible aggregate value");
                value.type = type;
                return value;
            }
            if (t->kind == K::Pointer) {
                if (auto p = std::get_if<Pointer>(&value.data))
                    return {type, *p};
                require(std::holds_alternative<uint64_t>(value.data) && bits(value) == 0, "unsupported integer-to-pointer conversion");
                return {type, Pointer{}};
            }
            if (t->scalar == S::Bool)
                return integer(truth(value), type);
            if (floating(type)) {
                double n = static_cast<double>(numeric(value));
                if (t->scalar == S::Float)
                    n = static_cast<float>(n);
                require(std::isfinite(n), "floating conversion overflow");
                return {type, n};
            }
            uint64_t n;
            if (auto floating = std::get_if<double>(&value.data)) {
                auto number = std::trunc(static_cast<long double>(*floating));
                auto limit = std::ldexp(1.0L, static_cast<int>(size_of(type) * 8) - (unsigned_type(type) ? 0 : 1));
                require(std::isfinite(number) && number >= (unsigned_type(type) ? 0 : -limit) && number < limit, "floating-to-integer conversion out of range");
                n = unsigned_type(type) ? static_cast<uint64_t>(number) : std::bit_cast<uint64_t>(static_cast<int64_t>(number));
            } else {
                n = bits(value);
                if (!unsigned_type(value.type))
                    n = std::bit_cast<uint64_t>(signed_bits(n, value.type));
            }
            return integer(n, type);
        }
        void access(const Reference &ref) {
            const auto &p = ref.pointer;
            require(p.allocation && p.allocation->alive, "null or expired object pointer");
            auto size = size_of(ref.type);
            require(p.offset >= p.lower && p.offset < p.upper && size <= p.upper - p.offset && p.offset <= p.allocation->size && size <= p.allocation->size - p.offset, "out-of-bounds or one-past object access");
            if (p.allocation->kind != AllocationKind::Declared)
                require(p.offset % ScalarDataModel::alignment_of(ref.type) == 0, "unaligned heap object access");
        }
        void visit_cells(TypePtr type, size_t offset, bool readonly, const auto &visit) {
            readonly |= type->top_qualifiers().is_const;
            auto t = bare(type);
            if (t->kind == K::Array) {
                for (size_t i = 0; i < *t->bound; ++i)
                    visit_cells(t->element, offset + i * size_of(t->element), readonly, visit);
            } else if (aggregate(t)) {
                for (const auto &member : analyzer.members(t))
                    visit_cells(member.type, offset + member.offset, readonly, visit);
            } else
                visit(type, offset, readonly);
        }
        Cell empty_cell(TypePtr type, bool zero, bool readonly = false) {
            auto t = bare(type);
            Value value = t->kind == K::Pointer ? Value{type, Pointer{}} : floating(t) ? Value{type, 0.0} : integer(0, type);
            return {std::move(value), zero, readonly};
        }
        void layout(Allocation *allocation, TypePtr type, size_t offset, bool zero, bool readonly = false) {
            visit_cells(type, offset, readonly, [&](const TypePtr &leaf, size_t position, bool const_cell) {
                allocation->cells[position] = empty_cell(leaf, zero, const_cell);
            });
        }
        Allocation *allocate_storage(size_t size, AllocationKind kind) {
            // Heap storage is aligned to the largest alignment in the ls-C data model.
            const auto padding = kind == AllocationKind::Declared ? 0 : (8 - next_address % 8) % 8;
            if (size > UINTPTR_MAX - 16 - padding || next_address > UINTPTR_MAX - 16 - padding - size)
                return nullptr;
            auto allocation = std::make_unique<Allocation>();
            allocation->size = size;
            allocation->kind = kind;
            allocation->address = next_address + padding;
            auto pointer = allocation.get();
            allocations.push_back(std::move(allocation));
            next_address = pointer->address + size + 16;
            return pointer;
        }
        Reference allocate(TypePtr type, bool zero, bool readonly = false) {
            const auto size = size_of(type);
            require(size <= limits.object_bytes, "object allocation limit exceeded");
            auto pointer = allocate_storage(size, AllocationKind::Declared);
            require(pointer, "virtual address space exhausted");
            layout(pointer, type, 0, zero, readonly);
            return {{pointer, 0, 0, size}, type};
        }
        Value invoke_memory(const std::string &name, const std::vector<Value> &args, TypePtr signature, const ImportedFunction &imported) {
            require(!signature || bare(signature)->equals(*imported.signature), "module function prototype does not match imported signature: " + name);
            const auto &parameters = imported.signature->parameters;
            require(args.size() == parameters.size(), "wrong argument count for " + name);
            tick();
            if (imported.operation == CstdOperation::Free) {
                const auto pointer = std::get<Pointer>(convert(args[0], parameters[0]).data);
                if (!pointer.allocation)
                    return {};
                require(pointer.allocation->kind != AllocationKind::Declared && pointer.offset == 0, "cstd_free requires the start of a heap allocation");
                require(pointer.allocation->alive, "cstd_free called on an already freed allocation");
                pointer.allocation->alive = false;
                pointer.allocation->cells.clear();
                return {};
            }
            const bool zero = imported.operation == CstdOperation::AllocateZeroed;
            const auto count = zero ? bits(convert(args[0], parameters[0])) : uint64_t(1);
            const auto width = bits(convert(args.back(), parameters.back()));
            const auto &type = imported.signature->element;
            if (!width || !count || count > limits.object_bytes / width)
                return {type, Pointer{}};
            const auto size = static_cast<size_t>(count * width);
            try {
                if (auto *allocation = allocate_storage(size, zero ? AllocationKind::ZeroedHeap : AllocationKind::Heap))
                    return {type, Pointer{allocation, 0, 0, size}};
            } catch (const std::bad_alloc &) {
                // Allocation failure is reported as a null pointer.
            }
            return {type, Pointer{}};
        }
        Reference member(Reference ref, TypePtr type, size_t offset) {
            ref.pointer.offset += offset;
            ref.type = type;
            ref.pointer.lower = ref.pointer.offset;
            ref.pointer.upper = ref.pointer.offset + size_of(type);
            return ref;
        }
        Reference array_element(Reference ref, size_t index) {
            auto t = bare(ref.type);
            ref.pointer.lower = ref.pointer.offset;
            ref.pointer.upper = ref.pointer.offset + size_of(t);
            ref.pointer.offset += index * size_of(t->element);
            ref.type = t->element;
            return ref;
        }
        Value make_argv(const std::vector<std::string> &arguments, const TypePtr &character, const TypePtr &string_pointer) {
            // Keep argv and its writable strings alive with the loaded program.
            auto argv = allocate(Type::array(string_pointer, arguments.size() + 1), true);
            for (size_t i = 0; i < arguments.size(); ++i) {
                const auto &argument = arguments[i];
                auto string = allocate(Type::array(character, argument.size() + 1), true);
                for (size_t j = 0; j < argument.size(); ++j)
                    store(array_element(string, j), integer(static_cast<unsigned char>(argument[j]), character));
                store(array_element(argv, i), {string_pointer, string.pointer});
            }
            return {Type::pointer(string_pointer), argv.pointer};
        }
        bool compatible_cell(const Cell &cell, const TypePtr &type) {
            auto t = bare(type);
            return bare(cell.value.type)->kind == t->kind && size_of(cell.value.type) == size_of(t) && floating(cell.value.type) == floating(t);
        }
        Cell *heap_cell(const Reference &ref) {
            auto &cells = ref.pointer.allocation->cells;
            const auto offset = ref.pointer.offset;
            auto next = cells.lower_bound(offset);
            if (next != cells.end() && next->first == offset) {
                require(compatible_cell(next->second, ref.type), "unsupported aliasing access");
                return &next->second;
            }
            require(next == cells.end() || size_of(ref.type) <= next->first - offset, "unsupported aliasing access");
            if (next != cells.begin()) {
                auto previous = std::prev(next);
                require(size_of(previous->second.value.type) <= offset - previous->first, "unsupported aliasing access");
            }
            return nullptr;
        }
        Value load(Reference ref) {
            access(ref);
            auto t = bare(ref.type);
            if (t->kind == K::Array) {
                auto p = ref.pointer;
                p.lower = p.offset;
                p.upper = p.offset + size_of(t);
                return {Type::pointer(Type::qualified(t->element, ref.type->top_qualifiers())), p};
            }
            auto &allocation = *ref.pointer.allocation;
            const bool heap = allocation.kind != AllocationKind::Declared;
            const bool zero = allocation.kind == AllocationKind::ZeroedHeap;
            if (aggregate(t)) {
                auto snapshot = std::make_shared<Snapshot>();
                if (heap) {
                    visit_cells(ref.type, ref.pointer.offset, false, [&](const TypePtr &type, size_t offset, bool readonly) {
                        auto leaf = ref;
                        leaf.pointer.offset = offset;
                        leaf.type = type;
                        const auto *cell = heap_cell(leaf);
                        snapshot->cells.emplace(offset - ref.pointer.offset, cell ? *cell : empty_cell(type, zero, readonly));
                    });
                } else {
                    auto first = allocation.cells.lower_bound(ref.pointer.offset);
                    for (auto it = first; it != allocation.cells.end() && it->first < ref.pointer.offset + size_of(t); ++it)
                        snapshot->cells[it->first - ref.pointer.offset] = it->second;
                }
                return {ref.type, snapshot};
            }
            if (heap) {
                const auto *cell = heap_cell(ref);
                if (!cell && zero)
                    return empty_cell(ref.type, true).value;
                require(cell && cell->initialized, "read of uninitialized object");
                return convert(cell->value, ref.type);
            }
            auto found = allocation.cells.find(ref.pointer.offset);
            require(found != allocation.cells.end(), "unaligned or unsupported object representation access");
            require(found->second.initialized, "read of uninitialized object");
            require(compatible_cell(found->second, ref.type), "unsupported aliasing access");
            return convert(found->second.value, ref.type);
        }
        void store_heap(Reference ref, Value value, bool initializing) {
            auto &cells = ref.pointer.allocation->cells;
            if (!aggregate(ref.type)) {
                auto *cell = heap_cell(ref);
                require(initializing || !(ref.type->top_qualifiers().is_const || (cell && cell->readonly)), "write to const object");
                if (cell) {
                    cell->value = std::move(value);
                    cell->initialized = true;
                } else
                    cells.emplace(ref.pointer.offset, Cell{std::move(value), true, ref.type->top_qualifiers().is_const});
                return;
            }
            const auto &snapshot = std::get<std::shared_ptr<Snapshot>>(value.data)->cells;
            std::map<size_t, Cell> staged;
            visit_cells(ref.type, ref.pointer.offset, false, [&](const TypePtr &type, size_t offset, bool readonly) {
                auto leaf = ref;
                leaf.pointer.offset = offset;
                leaf.type = type;
                const auto *target = heap_cell(leaf);
                readonly |= target && target->readonly;
                require(initializing || !readonly, "write to const object");
                auto source = snapshot.find(offset - ref.pointer.offset);
                require(source != snapshot.end() && compatible_cell(source->second, type), "incompatible aggregate layout");
                staged.emplace(offset, Cell{source->second.value, source->second.initialized, readonly});
            });
            for (auto &[offset, cell] : staged)
                if (auto existing = cells.find(offset); existing != cells.end())
                    existing->second = std::move(cell);
            cells.merge(staged);
        }
        void store(Reference ref, Value value, bool initializing = false) {
            access(ref);
            value = convert(std::move(value), ref.type);
            if (ref.pointer.allocation->kind != AllocationKind::Declared) {
                store_heap(ref, std::move(value), initializing);
                return;
            }
            auto &cells = ref.pointer.allocation->cells;
            if (aggregate(ref.type)) {
                auto snapshot = std::get<std::shared_ptr<Snapshot>>(value.data);
                for (const auto &[offset, cell] : snapshot->cells) {
                    auto found = cells.find(ref.pointer.offset + offset);
                    require(found != cells.end(), "incompatible aggregate layout");
                    require(initializing || !found->second.readonly, "write to const object");
                    auto readonly = found->second.readonly;
                    found->second = cell;
                    found->second.readonly = readonly;
                }
            } else {
                auto found = cells.find(ref.pointer.offset);
                require(found != cells.end(), "unaligned object store");
                require(initializing || !found->second.readonly, "write to const object");
                require(compatible_cell(found->second, ref.type), "unsupported aliasing store");
                found->second.value = std::move(value);
                found->second.initialized = true;
            }
        }
        Reference object(const SemanticSymbol *symbol) {
            if (!frames.empty())
                for (auto it = frames.back()->scopes.rbegin(); it != frames.back()->scopes.rend(); ++it) {
                    auto found = it->objects.find(symbol);
                    if (found != it->objects.end())
                        return found->second;
                }
            auto found = globals.find(symbol);
            require(found != globals.end(), "undefined external object or object outside lifetime");
            return found->second;
        }
        Reference literal(const LiteralNode &node) {
            if (auto found = strings.find(&node); found != strings.end())
                return found->second;
            auto type = analyzer.info(node).type;
            auto ref = allocate(type, true, true);
            std::istringstream input(node.value.get_token());
            Scanner scanner(input);
            size_t offset = 0;
            for (const auto &token : scanner.lex()) {
		mx::TOKEN_TYPE kind = token.get_type();
                if (kind == TOKEN_TYPE::TOKEN_NULL)
                    break;
                for (auto unit : decode(token.get_token()))
                    store(array_element(ref, offset++), integer(unit, Type::scalar_type(S::Char)), true);
            }
            strings[&node] = ref;
            return ref;
        }
        Reference reference(const ExprNode &expression) {
            location = expression.location;
            if (auto n = dynamic_cast<const VariableNode *>(&expression))
                return object(analyzer.info(*n).symbol.get());
            if (auto n = dynamic_cast<const LiteralNode *>(&expression))
                return literal(*n);
            if (auto n = dynamic_cast<const UnaryNode *>(&expression); n && n->op.get_token() == "*") {
                auto value = eval(*n->value);
                return {std::get<Pointer>(value.data), analyzer.info(expression).type};
            }
            if (auto n = dynamic_cast<const SubscriptNode *>(&expression)) {
                auto left = eval(*n->base), right = eval(*n->subscript);
                if (!std::holds_alternative<Pointer>(left.data))
                    std::swap(left, right);
                auto value = binary("+", left, right, left.type);
                return {std::get<Pointer>(value.data), analyzer.info(expression).type};
            }
            if (auto n = dynamic_cast<const MemberNode *>(&expression)) {
                Reference base;
                if (n->op.get_token() == "->") {
                    auto value = eval(*n->base);
                    base = {std::get<Pointer>(value.data), bare(value.type)->element};
                } else if (analyzer.info(*n->base).lvalue)
                    base = reference(*n->base);
                else {
                    auto value = eval(*n->base);
                    base = allocate(value.type, false);
                    store(base, value, true);
                    require(!frames.empty(), "aggregate temporary outside function");
                    frames.back()->temporaries.push_back(base.pointer.allocation);
                }
                access(base);
                return member(base, analyzer.info(expression).type, *analyzer.info(expression).member_offset);
            }
            fail("expression is not an object reference");
        }
        Value binary(const std::string &op, Value left, Value right, TypePtr result) {
            if (op == "&&" || op == "||")
                return integer(op == "&&" ? (truth(left) && truth(right)) : (truth(left) || truth(right)));
            if (std::holds_alternative<Pointer>(left.data) || std::holds_alternative<Pointer>(right.data)) {
                if (!std::holds_alternative<Pointer>(left.data) && op == "+")
                    std::swap(left, right);
                if (op == "==" || op == "!=") {
                    if (!std::holds_alternative<Pointer>(left.data))
                        left = convert(left, right.type);
                    if (!std::holds_alternative<Pointer>(right.data))
                        right = convert(right, left.type);
                    auto a = std::get<Pointer>(left.data), b = std::get<Pointer>(right.data);
                    require((!a.allocation || a.allocation->alive) && (!b.allocation || b.allocation->alive), "comparison using expired pointer");
                    bool equal = a.allocation == b.allocation && a.offset == b.offset;
                    return integer(op == "==" ? equal : !equal);
                }
                auto a = std::get<Pointer>(left.data);
                require(a.allocation && a.allocation->alive, "arithmetic on null or expired pointer");
                auto stride = size_of(bare(left.type)->element);
                if (auto b = std::get_if<Pointer>(&right.data)) {
                    require(b->allocation == a.allocation && a.lower == b->lower && a.upper == b->upper, "pointer operation requires the same array object");
                    if (op == "-") {
                        auto difference = static_cast<int64_t>(a.offset) - static_cast<int64_t>(b->offset);
                        return integer(std::bit_cast<uint64_t>(difference / static_cast<int64_t>(stride)), Type::scalar_type(S::Long));
                    }
                    bool value = op == "<" ? a.offset < b->offset : op == "<=" ? a.offset <= b->offset : op == ">" ? a.offset > b->offset : a.offset >= b->offset;
                    return integer(value);
                }
                auto number = numeric(right);
                if (op == "-")
                    number = -number;
                auto offset = static_cast<long double>(a.offset) + number * stride;
                require(offset >= a.lower && offset <= a.upper && offset <= SIZE_MAX, "pointer arithmetic outside array bounds");
                a.offset = static_cast<size_t>(offset);
                return {left.type, a};
            }
            auto common = (op == "<<" || op == ">>") ? ScalarDataModel::integer_promotion(left.type) : ScalarDataModel::arithmetic_type(left.type, right.type);
            left = convert(left, common);
            right = convert(right, (op == "<<" || op == ">>") ? ScalarDataModel::integer_promotion(right.type) : common);
            bool comparison = op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=";
            if (floating(common)) {
                double a = static_cast<double>(numeric(left)), b = static_cast<double>(numeric(right));
                if (comparison)
                    return integer(op == "==" ? a == b : op == "!=" ? a != b : op == "<" ? a < b : op == "<=" ? a <= b : op == ">" ? a > b : a >= b);
                require(op != "/" || b != 0, "division by zero");
                auto value = op == "+" ? a + b : op == "-" ? a - b : op == "*" ? a * b : a / b;
                return convert({common, value}, result);
            }
            auto a = bits(left), b = bits(right);
            auto x = signed_bits(a, common), y = signed_bits(b, right.type);
            bool u = unsigned_type(common);
            if (comparison) {
                bool value = op == "==" ? a == b : op == "!=" ? a != b : op == "<" ? (u ? a < b : x < y) : op == "<=" ? (u ? a <= b : x <= y) : op == ">" ? (u ? a > b : x > y) : (u ? a >= b : x >= y);
                return integer(value);
            }
            uint64_t value = 0;
            if (op == "&")
                value = a & b;
            else if (op == "|")
                value = a | b;
            else if (op == "^")
                value = a ^ b;
            else if (op == "<<" || op == ">>") {
                require(numeric(right) >= 0 && b < size_of(common) * 8, "invalid shift count");
                if (op == "<<") {
                    require(u || x >= 0, "left shift of negative signed value");
                    require(u || a <= ((mask(common) >> 1) >> b), "signed shift overflow");
                    value = a << b;
                } else
                    value = u ? a >> b : std::bit_cast<uint64_t>(x >> b);
            } else if (op == "/" || op == "%") {
                require(b != 0, "division by zero");
                auto min = size_of(common) == 8 ? INT64_MIN : -(int64_t(1) << (size_of(common) * 8 - 1));
                require(u || x != min || y != -1, "signed division overflow");
                value = u ? (op == "/" ? a / b : a % b) : std::bit_cast<uint64_t>(op == "/" ? x / y : x % y);
            } else if (u)
                value = op == "+" ? a + b : op == "-" ? a - b : a * b;
            else {
                int64_t n = 0;
                bool overflow = op == "+" ? add_overflow(x, y, &n) : op == "-" ? subtract_overflow(x, y, &n) : multiply_overflow(x, y, &n);
                auto limit = mask(common) >> 1;
                require(!overflow && n >= -static_cast<int64_t>(limit) - 1 && n <= static_cast<int64_t>(limit), "signed arithmetic overflow");
                value = std::bit_cast<uint64_t>(n);
            }
            return convert(integer(value, common), result);
        }
        Value eval(const ExprNode &expression) {
            location = expression.location;
            tick();
            const auto &info = analyzer.info(expression);
            if (auto n = dynamic_cast<const NumberNode *>(&expression)) {
                (void)n;
                return integer(*info.integer_constant, info.type);
            }
            if (auto n = dynamic_cast<const LiteralNode *>(&expression)) {
                if (bare(info.type)->kind == K::Array)
                    return load(literal(*n));
                if (info.integer_constant)
                    return integer(*info.integer_constant, info.type);
                if (floating(info.type))
                    return convert({info.type, std::stod(n->value.get_token())}, info.type);
                fail("unsupported multicharacter literal");
            }
            if (dynamic_cast<const VariableNode *>(&expression) && info.symbol->kind == SemanticSymbolKind::Enumerator)
                return integer(*info.integer_constant, info.type);
            if (dynamic_cast<const VariableNode *>(&expression) || dynamic_cast<const SubscriptNode *>(&expression) || dynamic_cast<const MemberNode *>(&expression))
                return load(reference(expression));
            if (auto n = dynamic_cast<const SizeofNode *>(&expression)) {
                (void)n;
                require(info.integer_constant.has_value(), "sizeof needs a known size");
                return integer(*info.integer_constant, info.type);
            }
            if (auto n = dynamic_cast<const CastNode *>(&expression))
                return convert(eval(*n->value), info.type);
            if (auto n = dynamic_cast<const ConditionalNode *>(&expression))
                return convert(eval(truth(eval(*n->condition)) ? *n->then_expr : *n->else_expr), info.type);
            if (auto n = dynamic_cast<const CallNode *>(&expression)) {
                auto callee = dynamic_cast<const VariableNode *>(n->callee.get());
                require(callee, "only direct calls are supported");
                std::vector<Value> args;
                for (const auto &arg : n->arguments)
                    args.push_back(eval(*arg));
                location = n->location;
                return invoke(callee->var.get_token(), args, analyzer.info(*callee).type);
            }
            if (auto n = dynamic_cast<const UnaryNode *>(&expression)) {
                auto op = n->op.get_token();
                if (op == "&")
                    return {info.type, reference(*n->value).pointer};
                if (op == "*")
                    return load(reference(expression));
                if (op == "++" || op == "--") {
                    auto ref = reference(*n->value);
                    auto old = load(ref);
                    auto value = convert(binary(op == "++" ? "+" : "-", old, integer(1), old.type), ref.type);
                    store(ref, value);
                    return n->postfix ? old : value;
                }
                auto value = eval(*n->value);
                if (op == "!")
                    return integer(!truth(value));
                value = convert(value, info.type);
                if (op == "+")
                    return value;
                if (op == "~")
                    return integer(~bits(value), info.type);
                if (floating(value.type))
                    return convert({info.type, -std::get<double>(value.data)}, info.type);
                return binary("-", integer(0, info.type), value, info.type);
            }
            if (auto n = dynamic_cast<const BinaryNode *>(&expression)) {
                auto op = n->op.get_token();
                if (assignment(op)) {
                    auto ref = reference(*n->left);
                    Value left;
                    if (op != "=")
                        left = load(ref);
                    auto right = eval(*n->right);
                    if (op != "=") {
                        TypePtr type;
                        if (bare(left.type)->kind == K::Pointer)
                            type = left.type;
                        else if (op == "<<=" || op == ">>=")
                            type = ScalarDataModel::integer_promotion(left.type);
                        else
                            type = ScalarDataModel::arithmetic_type(left.type, right.type);
                        right = binary(op.substr(0, op.size() - 1), left, right, type);
                    }
                    auto value = convert(right, ref.type);
                    store(ref, value);
                    return value;
                }
                auto left = eval(*n->left);
                if (op == ",")
                    return eval(*n->right);
                if ((op == "&&" && !truth(left)) || (op == "||" && truth(left)))
                    return integer(op == "||");
                return binary(op, left, eval(*n->right), info.type);
            }
            fail("unsupported expression: " + expression.to_string());
        }
        void initialize(Reference ref, const ExprNode &expression) {
            auto t = bare(ref.type);
            auto list = dynamic_cast<const InitializerListNode *>(&expression);
            if (t->kind == K::Array) {
                const ExprNode *string = &expression;
                if (list && list->elements.size() == 1)
                    string = list->elements.front().get();
                if (auto text = dynamic_cast<const LiteralNode *>(string); text && text->value.get_type() == TOKEN_TYPE::STRING_VALUE && bare(t->element)->kind == K::Scalar) {
                    auto source = literal(*text);
                    auto bound = *bare(source.type)->bound;
                    for (size_t i = 0; i < std::min(*t->bound, bound); ++i)
                        store(array_element(ref, i), load(array_element(source, i)), true);
                    for (size_t i = bound; i < *t->bound; ++i) {
                        auto element = array_element(ref, i);
                        layout(element.pointer.allocation, element.type, element.pointer.offset, true);
                    }
                    return;
                }
                require(list, "array initializer requires braces");
                for (size_t i = 0; i < list->elements.size(); ++i)
                    initialize(array_element(ref, i), *list->elements[i]);
                for (size_t i = list->elements.size(); i < *t->bound; ++i) {
                    auto element = array_element(ref, i);
                    layout(element.pointer.allocation, element.type, element.pointer.offset, true);
                }
                return;
            }
            if (aggregate(t)) {
                require(list, "struct initializer requires braces");
                const auto &fields = analyzer.members(t);
                for (size_t i = 0; i < list->elements.size(); ++i)
                    initialize(member(ref, fields[i].type, fields[i].offset), *list->elements[i]);
                for (size_t i = list->elements.size(); i < fields.size(); ++i) {
                    auto field = member(ref, fields[i].type, fields[i].offset);
                    layout(field.pointer.allocation, field.type, field.pointer.offset, true);
                }
                return;
            }
            if (list)
                initialize(ref, *list->elements.front());
            else
                store(ref, eval(expression), true);
        }
        void declaration(const DeclarationNode &node) {
            if (node.is_typedef)
                return;
            for (const auto &d : node.declarators) {
                if (bare(d.type ? d.type : node.declared_type())->kind == K::Function)
                    continue;
                const auto &symbol = analyzer.symbol(d);
                if (d.initializer) {
                    auto ref = object(&symbol);
                    initialize(ref, *d.initializer);
                }
            }
        }
        struct Builder {
            Implementation &runtime;
            Plan &plan;
            std::vector<size_t> path{0};
            struct Context {
                size_t done, next;
                bool loop;
                size_t selection;
            };
            std::vector<Context> contexts;
            size_t label() {
                plan.labels.push_back(0);
                return plan.labels.size() - 1;
            }
            size_t emit(Action action, const ASTNode *node = nullptr, const ExprNode *expr = nullptr, size_t target = 0) {
                Instruction i;
                i.action = action;
                i.node = node;
                i.expression = expr;
                i.target = target;
                i.path = path;
                plan.code.push_back(std::move(i));
                return plan.code.size() - 1;
            }
            void mark(size_t label) {
                plan.labels[label] = plan.code.size();
                emit(Action::Nop);
            }
            void scope() {
                path.push_back(plan.locals.size());
                plan.locals.emplace_back();
            }
            void end_scope() {
                path.pop_back();
                emit(Action::Nop);
            }
            void build(const ASTNode &node) {
                if (auto n = dynamic_cast<const ExprNode *>(&node)) {
                    emit(Action::Expression, n, n);
                    return;
                }
                if (auto n = dynamic_cast<const DeclarationNode *>(&node)) {
                    if (!n->is_typedef)
                        for (const auto &d : n->declarators)
                            if (bare(d.type ? d.type : n->declared_type())->kind != K::Function)
                                plan.locals[path.back()].push_back(&runtime.analyzer.symbol(d));
                    emit(Action::Declaration, n);
                    return;
                }
                if (auto n = dynamic_cast<const BlockNode *>(&node)) {
                    scope();
                    for (const auto &s : n->statements)
                        build(*s);
                    end_scope();
                    return;
                }
                if (auto n = dynamic_cast<const ReturnNode *>(&node)) {
                    emit(Action::Return, n, n->expression.get());
                    return;
                }
                if (auto n = dynamic_cast<const IfNode *>(&node)) {
                    auto otherwise = label(), done = label();
                    emit(Action::Test, n, n->condition.get(), otherwise);
                    build(*n->then_statement);
                    emit(Action::Jump, n, nullptr, done);
                    mark(otherwise);
                    if (n->else_statement)
                        build(*n->else_statement);
                    mark(done);
                    return;
                }
                if (auto n = dynamic_cast<const ForNode *>(&node)) {
                    scope();
                    auto start = label(), next = label(), done = label();
                    if (n->initializer)
                        build(*n->initializer);
                    mark(start);
                    if (n->condition)
                        emit(Action::Test, n, n->condition.get(), done);
                    contexts.push_back({done, next, true, 0});
                    build(*n->body);
                    contexts.pop_back();
                    mark(next);
                    if (n->update)
                        emit(Action::Expression, n, n->update.get());
                    emit(Action::Jump, n, nullptr, start);
                    mark(done);
                    end_scope();
                    return;
                }
                if (auto n = dynamic_cast<const WhileNode *>(&node)) {
                    auto start = label(), done = label();
                    mark(start);
                    emit(Action::Test, n, n->condition.get(), done);
                    contexts.push_back({done, start, true, 0});
                    build(*n->body);
                    contexts.pop_back();
                    emit(Action::Jump, n, nullptr, start);
                    mark(done);
                    return;
                }
                if (auto n = dynamic_cast<const DoWhileNode *>(&node)) {
                    auto start = label(), test = label(), done = label();
                    mark(start);
                    contexts.push_back({done, test, true, 0});
                    build(*n->body);
                    contexts.pop_back();
                    mark(test);
                    emit(Action::Test, n, n->condition.get(), done);
                    emit(Action::Jump, n, nullptr, start);
                    mark(done);
                    return;
                }
                if (auto n = dynamic_cast<const SwitchNode *>(&node)) {
                    scope();
                    auto done = label();
                    auto index = emit(Action::Selection, n, n->condition.get(), done);
                    plan.code[index].control_type = ScalarDataModel::integer_promotion(runtime.analyzer.info(*n->condition).type);
                    contexts.push_back({done, 0, false, index});
                    build(*n->body);
                    contexts.pop_back();
                    mark(done);
                    end_scope();
                    return;
                }
                if (auto n = dynamic_cast<const CaseNode *>(&node)) {
                    auto current = std::find_if(contexts.rbegin(), contexts.rend(), [](auto c) { return !c.loop; });
                    runtime.require(current != contexts.rend(), "case outside switch");
                    auto target = label();
                    mark(target);
                    auto &instruction = plan.code[current->selection];
                    auto info = runtime.analyzer.info(*n->value);
                    auto value = runtime.convert(runtime.integer(*info.integer_constant, info.type), instruction.control_type);
                    instruction.cases.push_back({runtime.bits(value), target});
                    build(*n->statement);
                    return;
                }
                if (auto n = dynamic_cast<const DefaultNode *>(&node)) {
                    auto current = std::find_if(contexts.rbegin(), contexts.rend(), [](auto c) { return !c.loop; });
                    runtime.require(current != contexts.rend(), "default outside switch");
                    auto target = label();
                    mark(target);
                    plan.code[current->selection].target = target;
                    build(*n->statement);
                    return;
                }
                if (auto n = dynamic_cast<const JumpNode *>(&node)) {
                    auto current = std::find_if(contexts.rbegin(), contexts.rend(), [&](auto c) { return n->is_break || c.loop; });
                    runtime.require(current != contexts.rend(), "jump outside context");
                    emit(Action::Jump, n, nullptr, n->is_break ? current->done : current->next);
                    return;
                }
                runtime.fail("unsupported execution statement");
            }
        };
        void pop(Frame &frame) {
            for (auto &[symbol, ref] : frame.scopes.back().objects) {
                (void)symbol;
                ref.pointer.allocation->alive = false;
                ref.pointer.allocation->cells.clear();
            }
            frame.scopes.pop_back();
        }
        void sync(Frame &frame, const std::vector<size_t> &path) {
            size_t common = 0;
            while (common < path.size() && common < frame.scopes.size() && path[common] == frame.scopes[common].id)
                ++common;
            while (frame.scopes.size() > common)
                pop(frame);
            for (size_t i = common; i < path.size(); ++i) {
                frame.scopes.push_back({path[i], {}});
                for (auto symbol : frame.plan->locals[path[i]])
                    frame.scopes.back().objects[symbol] = allocate(symbol->type, false);
            }
        }
        void clear_temporaries(Frame &frame) {
            for (auto &allocation : frame.temporaries) {
                allocation->alive = false;
                allocation->cells.clear();
            }
            frame.temporaries.clear();
        }
        bool character(TypePtr type) {
            auto t = bare(type);
            return t->kind == K::Scalar && (t->scalar == S::Char || t->scalar == S::SignedChar || t->scalar == S::UnsignedChar);
        }
        std::string c_string(const Value &value, std::optional<size_t> precision = {}) {
            require(bare(value.type)->kind == K::Pointer && character(bare(value.type)->element), "lsprintf requires a character pointer for strings");
            auto p = std::get<Pointer>(value.data);
            require(p.allocation && p.allocation->alive, "lsprintf string uses a null or expired pointer");
            auto bound = precision.value_or(limits.output_bytes);
            require(bound <= limits.output_bytes, "lsprintf string exceeds output limit");
            std::string result;
            for (size_t i = 0; i < bound; ++i) {
                tick();
                auto unit = bits(load({p, Type::scalar_type(S::Char)})) & 255;
                if (!unit)
                    return result;
                result += static_cast<char>(unit);
                ++p.offset;
            }
            if (precision)
                return result;
            if ((bits(load({p, Type::scalar_type(S::Char)})) & 255) == 0)
                return result;
            fail("lsprintf unterminated string or output limit exceeded");
        }
        S format_integer_type(std::string_view length, bool is_signed) {
            if (length == "hh")
                return is_signed ? S::SignedChar : S::UnsignedChar;
            if (length == "h")
                return is_signed ? S::Short : S::UnsignedShort;
            if (length == "ll")
                return is_signed ? S::LongLong : S::UnsignedLongLong;
            if (length.empty())
                return is_signed ? S::Int : S::UnsignedInt;
            return is_signed ? S::Long : S::UnsignedLong;
        }
        std::string format_output(std::span<const Value> input) {
            require(!input.empty(), "lsprintf requires a format string");
            auto format_type = Type::pointer(Type::qualified(Type::scalar_type(S::Char), {.is_const = true}));
            auto format = c_string(convert(input.front(), format_type));
            std::vector<Value> arguments;
            for (size_t i = 1; i < input.size(); ++i) {
                auto value = input[i];
                if (bare(value.type)->kind == K::Pointer)
                    arguments.push_back(value);
                else if (floating(value.type))
                    arguments.push_back(convert(value, Type::scalar_type(bare(value.type)->scalar == S::Float ? S::Double : bare(value.type)->scalar)));
                else
                    arguments.push_back(convert(value, ScalarDataModel::integer_promotion(value.type)));
            }
            size_t argument = 0;
            auto next = [&]() -> Value {
                require(argument < arguments.size(), "lsprintf has too few format arguments");
                return arguments[argument++];
            };
            auto integral = [&](Value value, size_t width) -> Value {
                require(!floating(value.type) && (bare(value.type)->kind == K::Scalar || (bare(value.type)->kind == K::Tagged && bare(value.type)->tag == TagKind::Enum)) && !std::holds_alternative<std::monostate>(value.data) && size_of(value.type) == width, "lsprintf integer argument type does not match format");
                return value;
            };
            std::string output;
            auto append = [&](const std::string &text) {
                require(text.size() <= limits.output_bytes - output.size() && text.size() <= size_t(INT32_MAX) - output.size(), "lsprintf output limit exceeded");
                output += text;
            };
            auto formatted = [&](const std::string &specification, auto value) {
                int count = std::snprintf(nullptr, 0, specification.c_str(), value);
                require(count >= 0, "lsprintf formatting failed");
                require(size_t(count) <= limits.output_bytes - output.size() && size_t(count) <= size_t(INT32_MAX) - output.size(), "lsprintf output limit exceeded");
                std::vector<char> buffer(size_t(count) + 1);
                int written = std::snprintf(buffer.data(), buffer.size(), specification.c_str(), value);
                require(written == count, "lsprintf formatting failed");
                append(std::string(buffer.data(), size_t(count)));
            };
            for (size_t i = 0; i < format.size();) {
                tick();
                if (format[i] != '%') {
                    append(format.substr(i++, 1));
                    continue;
                }
                ++i;
                require(i < format.size(), "lsprintf incomplete format conversion");
                if (format[i] == '%') {
                    append("%");
                    ++i;
                    continue;
                }
                std::string flags;
                while (i < format.size() && std::string("-+ #0").find(format[i]) != std::string::npos)
                    flags += format[i++];
                auto digits = [&]() {
                    size_t value = 0;
                    while (i < format.size() && format[i] >= '0' && format[i] <= '9') {
                        auto digit = size_t(format[i++] - '0');
                        require(value <= limits.output_bytes / 10 && value * 10 <= limits.output_bytes && digit <= limits.output_bytes - value * 10, "lsprintf field exceeds output limit");
                        value = value * 10 + digit;
                    }
                    return value;
                };
                std::optional<size_t> width, precision;
                if (i < format.size() && format[i] == '*') {
                    ++i;
                    auto value = convert(integral(next(), 4), Type::scalar_type(S::Int));
                    auto count = signed_bits(bits(value), value.type);
                    if (count < 0) {
                        flags += '-';
                        count = -count;
                    }
                    require(uint64_t(count) <= limits.output_bytes, "lsprintf field exceeds output limit");
                    width = size_t(count);
                } else if (i < format.size() && format[i] >= '0' && format[i] <= '9')
                    width = digits();
                if (i < format.size() && format[i] == '.') {
                    ++i;
                    if (i < format.size() && format[i] == '*') {
                        ++i;
                        auto value = convert(integral(next(), 4), Type::scalar_type(S::Int));
                        auto count = signed_bits(bits(value), value.type);
                        if (count >= 0) {
                            require(uint64_t(count) <= limits.output_bytes, "lsprintf field exceeds output limit");
                            precision = size_t(count);
                        }
                    } else
                        precision = digits();
                }
                std::string length;
                if (i < format.size() && std::string("hljztL").find(format[i]) != std::string::npos) {
                    length += format[i++];
                    if (i < format.size() && (length == "h" || length == "l") && format[i] == length.front())
                        length += format[i++];
                }
                require(i < format.size(), "lsprintf incomplete format conversion");
                char conversion = format[i++];
                require(std::string("diouxXfFeEgGaAcspn").find(conversion) != std::string::npos, "lsprintf unsupported format conversion");
                std::string specification = "%" + flags;
                if (width)
                    specification += std::to_string(*width);
                if (precision)
                    specification += "." + std::to_string(*precision);
                if (std::string("diouxXn").find(conversion) != std::string::npos) {
                    require(length != "L", "lsprintf invalid integer length modifier");
                    auto signed_type = format_integer_type(length, true);
                    if (conversion == 'n') {
                        require(flags.empty() && !width && !precision, "lsprintf %n does not allow flags, width, or precision");
                        auto value = next();
                        require(bare(value.type)->kind == K::Pointer, "lsprintf %n requires an integer pointer");
                        auto target = bare(value.type)->element;
                        require(bare(target)->kind == K::Scalar && bare(target)->scalar == signed_type && !target->top_qualifiers().is_const, "lsprintf %n pointer type does not match format");
                        require(output.size() <= (mask(target) >> 1), "lsprintf %n count does not fit its target");
                        store({std::get<Pointer>(value.data), target}, integer(output.size(), target));
                    } else {
                        bool signed_conversion = conversion == 'd' || conversion == 'i';
                        auto type = Type::scalar_type(format_integer_type(length, signed_conversion));
                        auto value = convert(integral(next(), length.empty() || length == "h" || length == "hh" ? 4 : 8), type);
                        if (signed_conversion)
                            formatted(specification + "ll" + conversion, static_cast<long long>(signed_bits(bits(value), type)));
                        else
                            formatted(specification + "ll" + conversion, static_cast<unsigned long long>(bits(value)));
                    }
                } else if (std::string("fFeEgGaA").find(conversion) != std::string::npos) {
                    require(length.empty() || length == "l" || length == "L", "lsprintf invalid floating length modifier");
                    auto value = next();
                    require(floating(value.type) && ((length == "L") == (bare(value.type)->scalar == S::LongDouble)), "lsprintf floating argument type does not match format");
                    if (length == "L")
                        formatted(specification + "L" + conversion, static_cast<long double>(numeric(value)));
                    else
                        formatted(specification + conversion, static_cast<double>(numeric(value)));
                } else if (conversion == 'c') {
                    require(length.empty() && !precision, "lsprintf wide characters and character precision are unsupported");
                    auto value = integral(next(), 4);
                    formatted(specification + "c", static_cast<int>(bits(value) & 255));
                } else if (conversion == 's') {
                    require(length.empty(), "lsprintf wide strings are unsupported");
                    auto text = c_string(next(), precision);
                    formatted(specification + "s", text.c_str());
                } else {
                    require(length.empty() && !precision, "lsprintf invalid pointer format");
                    auto value = next();
                    require(bare(value.type)->kind == K::Pointer, "lsprintf %p requires an object pointer");
                    auto p = std::get<Pointer>(value.data);
                    require(!p.allocation || p.allocation->alive, "lsprintf %p uses an expired pointer");
                    auto address = p.allocation ? p.allocation->address + p.offset : uintptr_t(0);
                    formatted(specification + "p", address ? reinterpret_cast<void *>(address) : nullptr);
                }
            }
            return output;
        }
        Value print(const std::vector<Value> &input) {
            const auto output = format_output(input);
            if (eval_output || has_console_io()) {
                append_eval_output(output);
                return integer(output.size());
            }
            try {
                std::cout.write(output.data(), static_cast<std::streamsize>(output.size()));
            } catch (const std::ios_base::failure &) {
                return integer(UINT32_MAX);
            }
            return std::cout ? integer(output.size()) : integer(UINT32_MAX);
        }
        void append_eval_output(std::string_view text) {
            if (eval_output) {
                require(text.size() <= limits.output_bytes - eval_output->size(), "cstd_eval output limit exceeded");
                eval_output->append(text);
            } else if (console_io) {
                console_io->write(text.data(), text.size());
            } else {
                host_write(text);
            }
        }
        int read_console_byte() {
            if (console_lookahead)
                return *std::exchange(console_lookahead, std::nullopt);
            const int byte = console_io ? console_io->read() : host_read();
            require(byte != -2, "execution interrupted");
            console_eof = byte == EOF;
            return byte;
        }
        CstdStream console_input_stream() {
            return {this, [](void *runtime) { return static_cast<Implementation *>(runtime)->read_console_byte(); },
                    [](void *runtime, int byte) { static_cast<Implementation *>(runtime)->console_lookahead = byte; },
                    [](void *) { return 0; }, nullptr};
        }
        static bool output_handle(uint64_t handle) {
            return handle == cstd_stdout_handle || handle == cstd_stderr_handle;
        }
        int read_stream(uint64_t handle, const ImportedFunction &imported, const std::function<int(CstdStream)> &read) {
            if (has_console_io() && handle == cstd_stdin_handle)
                return read(console_input_stream());
            return imported.file_access(handle, read);
        }
        std::optional<Value> console_stdio(std::span<const Value> args, const ImportedFunction &imported) {
            using O = CstdOperation;
            const auto operation = imported.operation;
            if (operation == O::GetChar)
                return integer(read_console_byte());
            if (operation == O::FlushOutput) {
                flush_console();
                return integer(0);
            }

            const size_t handle_index = operation == O::PutFileChar || operation == O::PutFileString ? 1 : 0;
            const auto &parameters = imported.signature->parameters;
            const auto handle = bits(convert(args[handle_index], parameters[handle_index]));
            if (handle == cstd_stdin_handle) {
                if (operation == O::GetFileChar)
                    return integer(read_console_byte());
                if (operation == O::FileEof)
                    return integer(console_eof);
                if (operation == O::FileError)
                    return integer(0);
            } else if (output_handle(handle)) {
                if (operation == O::PutFileChar) {
                    const auto byte = static_cast<unsigned char>(bits(convert(args[0], parameters[0])));
                    const auto character = static_cast<char>(byte);
                    append_eval_output(std::string_view(&character, 1));
                    return integer(byte);
                }
                if (operation == O::PutFileString) {
                    append_eval_output(c_string(convert(args[0], parameters[0])));
                    return integer(0);
                }
                if (operation == O::FlushFile) {
                    flush_console();
                    return integer(0);
                }
            }
            return {};
        }
        Reference format_destination(const Value &value, S kind) {
            const auto type = bare(value.type);
            require(type->kind == K::Pointer && bare(type->element)->kind == K::Scalar &&
                    bare(type->element)->scalar == kind && !type->element->top_qualifiers().is_const,
                    "cstd formatted I/O destination type does not match conversion");
            return {std::get<Pointer>(value.data), type->element};
        }
        void check_buffer(const Reference &buffer, size_t count) {
            if (count == 0)
                return;
            access(buffer);
            require(count <= buffer.pointer.upper - buffer.pointer.offset &&
                    count <= buffer.pointer.allocation->size - buffer.pointer.offset,
                    "cstd character buffer is too small");
        }
        void validate_byte_buffer(Reference buffer, size_t count, bool writable) {
            check_buffer(buffer, count);
            for (size_t i = 0; i < count; ++i, ++buffer.pointer.offset) {
                tick();
                const auto &allocation = *buffer.pointer.allocation;
                const Cell *cell;
                if (allocation.kind == AllocationKind::Declared) {
                    const auto found = allocation.cells.find(buffer.pointer.offset);
                    require(found != allocation.cells.end(), "cstd character buffer contains an incompatible object");
                    cell = &found->second;
                } else {
                    cell = heap_cell(buffer);
                }
                require(!cell || character(cell->value.type), "cstd character buffer contains an incompatible object");
                require(!writable || !cell || !cell->readonly, "cstd character buffer contains a read-only object");
            }
        }
        void write_chars(Reference buffer, std::string_view text, bool terminate) {
            const auto count = text.size() + size_t(terminate);
            validate_byte_buffer(buffer, count, true);
            for (size_t i = 0; i < count; ++i, ++buffer.pointer.offset)
                store(buffer, integer(i < text.size() ? static_cast<unsigned char>(text[i]) : 0, buffer.type));
        }
        std::bitset<256> scan_set(std::string_view format, size_t &index) {
            std::bitset<256> set;
            const bool negate = index < format.size() && format[index] == '^';
            index += size_t(negate);
            const auto start = index;
            if (index < format.size() && format[index] == ']')
                ++index;
            const auto end = format.find(']', index);
            require(end != std::string_view::npos, "cstd scanf has an unterminated scanset");
            for (auto pos = start; pos < end;) {
                const auto first = static_cast<unsigned char>(format[pos++]);
                set.set(first);
                if (pos + 1 < end && format[pos] == '-') {
                    const auto last = static_cast<unsigned char>(format[pos + 1]);
                    require(first <= last, "cstd scanf has a descending scanset range");
                    for (unsigned c = first; c <= last; ++c)
                        set.set(c);
                    pos += 2;
                }
            }
            index = end + 1;
            return negate ? ~set : set;
        }
        int scan(ScanInput &input, std::span<const Value> args, const TypePtr &format_type) {
            const auto format = c_string(convert(args.front(), format_type));
            size_t argument = 1;
            int assigned = 0;
            auto input_failure = [&] { return assigned ? assigned : -1; };
            const std::function<void()> consume = [&] {
                tick();
                require(input.count() < limits.output_bytes, "cstd scanf input limit exceeded");
            };
            auto skip_space = [&] {
                while (scan_space(input.peek())) {
                    consume();
                    input.take();
                }
            };

            for (size_t i = 0; i < format.size();) {
                tick();
                auto c = static_cast<unsigned char>(format[i++]);
                if (scan_space(c)) {
                    skip_space();
                    continue;
                }
                const bool literal = c != '%' || (i < format.size() && format[i] == '%');
                if (literal) {
                    if (c == '%') {
                        ++i;
                        skip_space();
                    }
                    if (input.peek() == EOF)
                        return input_failure();
                    if (input.peek() != c)
                        return assigned;
                    consume();
                    input.take();
                    continue;
                }

                const bool suppressed = i < format.size() && format[i] == '*';
                i += size_t(suppressed);
                size_t width = 0;
                const auto width_start = i;
                while (i < format.size() && format[i] >= '0' && format[i] <= '9') {
                    const auto digit = size_t(format[i++] - '0');
                    require(width <= (SIZE_MAX - digit) / 10, "cstd scanf field width is too large");
                    width = width * 10 + digit;
                }
                const bool has_width = i != width_start;
                require(!has_width || width != 0, "cstd scanf field width must be positive");
                const auto length_start = i;
                if (i < format.size() && std::string_view("hljztL").find(format[i]) != std::string_view::npos) {
                    const auto length = format[i++];
                    if (i < format.size() && (length == 'h' || length == 'l') && format[i] == length)
                        ++i;
                }
                const auto length = std::string_view(format).substr(length_start, i - length_start);
                require(i < format.size(), "cstd scanf has an incomplete conversion");
                const char conversion = format[i++];
                const bool floating_field = std::string_view("fFeEgGaA").find(conversion) != std::string_view::npos;
                const bool integral_field = std::string_view("diouxXn").find(conversion) != std::string_view::npos;
                const bool character_field = conversion == 'c' || conversion == 's' || conversion == '[';
                require(floating_field || integral_field || character_field, "cstd scanf has an unsupported conversion");
                require(!character_field || length.empty(), "cstd scanf wide character conversions are unsupported");
                require(!integral_field || length != "L", "cstd scanf has an invalid integer length modifier");
                require(!floating_field || length.empty() || length == "l" || length == "L",
                        "cstd scanf has an invalid floating length modifier");
                require(conversion != 'n' || (!suppressed && !has_width), "cstd scanf %n requires a destination and no field width");
                const auto characters = conversion == '[' ? scan_set(format, i) : std::bitset<256>{};
                const bool signed_field = conversion == 'd' || conversion == 'i' || conversion == 'n';
                const auto kind = character_field ? S::Char
                    : floating_field ? (length == "l" ? S::Double : length == "L" ? S::LongDouble : S::Float)
                    : format_integer_type(length, signed_field);
                Reference destination;
                if (!suppressed) {
                    require(argument < args.size(), "cstd scanf has too few destination arguments");
                    destination = format_destination(args[argument++], kind);
                    access(destination);
                }
                if (conversion == 'n') {
                    require(input.count() <= (mask(destination.type) >> 1), "cstd scanf %n count does not fit its destination");
                    store(destination, integer(input.count(), destination.type));
                    continue;
                }
                if (conversion != 'c' && conversion != '[')
                    skip_space();
                if (input.peek() == EOF)
                    return input_failure();
                if (!has_width)
                    width = conversion == 'c' ? 1 : SIZE_MAX;
                ScanItem item(input, width, consume);
                if (character_field) {
                    while (item.take_if([&](int byte) {
                        return conversion == 'c' || (conversion == 's' ? !scan_space(byte) : characters.test(byte));
                    })) {
                    }
                    if (conversion == 'c' && item.token.size() != width)
                        return input_failure();
                    if (item.token.empty())
                        return assigned;
                    if (!suppressed)
                        write_chars(destination, item.token, conversion != 'c');
                } else if (floating_field) {
                    const auto number = scan_float(item);
                    if (!number || !std::isfinite(*number) ||
                        (kind == S::Float && std::abs(*number) > std::numeric_limits<float>::max()))
                        return assigned;
                    if (!suppressed)
                        store(destination, {Type::scalar_type(S::Double), *number});
                } else {
                    const auto number = scan_integer(item, conversion);
                    if (!number)
                        return assigned;
                    if (!suppressed) {
                        const auto maximum = mask(destination.type);
                        const auto bound = signed_field ? (maximum >> 1) + uint64_t(number->negative) : maximum;
                        if (number->magnitude > bound)
                            return assigned;
                        const auto value = number->negative ? uint64_t(0) - number->magnitude : number->magnitude;
                        store(destination, integer(value, destination.type));
                    }
                }
                assigned += int(!suppressed);
            }
            return assigned;
        }
        Value transfer_file_block(std::span<const Value> args, const ImportedFunction &imported) {
            const auto &signature = imported.signature;
            const auto &parameters = signature->parameters;
            const auto size = bits(convert(args[1], parameters[1]));
            const auto count = bits(convert(args[2], parameters[2]));
            if (size == 0 || count == 0)
                return integer(0, signature->element);
            require(count <= SIZE_MAX / size, "cstd block transfer size is too large");
            const auto bytes = static_cast<size_t>(size * count);
            const auto handle = bits(convert(args[3], parameters[3]));
            const bool reading = imported.operation == CstdOperation::ReadBlock;
            auto buffer = Reference{std::get<Pointer>(convert(args[0], parameters[0]).data), Type::scalar_type(S::UnsignedChar)};
            size_t transferred = 0;
            const auto transfer = [&](CstdStream stream) {
                validate_byte_buffer(buffer, bytes, reading);
                if (reading) {
                    for (; transferred < bytes; ++transferred, ++buffer.pointer.offset) {
                        const int byte = stream.get(stream.context);
                        if (byte == EOF)
                            break;
                        store(buffer, integer(byte, buffer.type));
                    }
                } else {
                    std::string data(bytes, '\0');
                    for (auto &byte : data) {
                        byte = static_cast<char>(bits(load(buffer)));
                        ++buffer.pointer.offset;
                    }
                    transferred = stream.write(stream.context, data.data(), data.size());
                }
                return 0;
            };
            if (reading) {
                read_stream(handle, imported, transfer);
            } else if (has_console_io() && output_handle(handle)) {
                transfer({this, nullptr, nullptr, nullptr, [](void *runtime, const char *data, size_t length) {
                    static_cast<Implementation *>(runtime)->append_eval_output(std::string_view(data, length));
                    return length;
                }});
            } else {
                imported.file_access(handle, transfer);
            }
            return integer(transferred / size, signature->element);
        }
        Value read_file(const std::string &path, const ImportedFunction &imported) {
            const auto &type = imported.signature->element;
            if (limits.object_bytes == 0)
                return {type, Pointer{}};
            const auto &character = type->element;
            try {
                std::map<size_t, Cell> cells;
                size_t length = 0;
                const auto status = imported.path_access(path.c_str(), "r", [&](CstdStream stream) {
                    while (true) {
                        tick();
                        const int byte = stream.get(stream.context);
                        if (byte == EOF)
                            return stream.error(stream.context) ? -1 : 0;
                        if (length >= limits.object_bytes - 1)
                            return -1;
                        cells.emplace_hint(cells.end(), length++, Cell{integer(byte, character), true, false});
                    }
                });
                if (status == 0) {
                    cells.emplace_hint(cells.end(), length, Cell{integer(0, character), true, false});
                    const auto size = length + 1;
                    if (auto *allocation = allocate_storage(size, AllocationKind::Heap)) {
                        allocation->cells.swap(cells);
                        return {type, Pointer{allocation, 0, 0, size}};
                    }
                }
            } catch (const std::bad_alloc &) {
                // A whole-file read returns null if the result cannot be allocated.
            }
            return {type, Pointer{}};
        }
        Value write_file(std::span<const Value> args, const ImportedFunction &imported) {
            const auto &parameters = imported.signature->parameters;
            const auto mode = c_string(convert(args[1], parameters[1]));
            if (mode.empty() || (mode.front() != 'w' && mode.front() != 'a'))
                return integer(static_cast<uint64_t>(-1));
            const auto path = c_string(convert(args[0], parameters[0]));
            const auto text = c_string(convert(args[2], parameters[2]));
            return integer(imported.path_access(path.c_str(), mode.c_str(), [&](CstdStream stream) {
                return stream.write(stream.context, text.data(), text.size()) == text.size() ? 0 : -1;
            }));
        }
        Value invoke_stdio(std::span<const Value> args, const ImportedFunction &imported) {
            using O = CstdOperation;
            const auto operation = imported.operation;
            const auto &parameters = imported.signature->parameters;
            const auto status = [&](int result) { return integer(result); };
            if (operation == O::ReadFile)
                return read_file(c_string(convert(args[0], parameters[0])), imported);
            if (operation == O::WriteFile)
                return write_file(args, imported);
            if (operation == O::ReadBlock || operation == O::WriteBlock)
                return transfer_file_block(args, imported);
            if (operation == O::PutChar) {
                const auto byte = static_cast<unsigned char>(bits(convert(args[0], parameters[0])));
                const auto character = static_cast<char>(byte);
                append_eval_output(std::string_view(&character, 1));
                return status(byte);
            }
            if (operation == O::PutString) {
                auto text = c_string(convert(args[0], parameters[0]));
                text += '\n';
                append_eval_output(text);
                return status(0);
            }
            if (operation == O::Print) {
                const auto output = format_output(args);
                if (eval_output || has_console_io()) {
                    append_eval_output(output);
                    return integer(output.size());
                }
                return status(std::fwrite(output.data(), 1, output.size(), stdout) == output.size() ? int(output.size()) : -1);
            }
            if (operation == O::PrintString || operation == O::PrintBounded) {
                const auto buffer = format_destination(convert(args[0], parameters[0]), S::Char);
                const bool bounded = operation == O::PrintBounded;
                const auto capacity = bounded ? bits(convert(args[1], parameters[1])) : uint64_t(0);
                require(capacity <= SIZE_MAX, "cstd snprintf capacity is too large");
                if (bounded)
                    check_buffer(buffer, static_cast<size_t>(capacity));
                const auto output = format_output(args.subspan(bounded ? 2 : 1));
                if (!bounded || capacity) {
                    const auto written = bounded ? std::min(output.size(), static_cast<size_t>(capacity) - 1) : output.size();
                    write_chars(buffer, std::string_view(output).substr(0, written), true);
                }
                return integer(output.size());
            }
            if (operation == O::ScanString) {
                const auto text = c_string(convert(args[0], parameters[0]));
                ScanInput input(text);
                return status(scan(input, args.subspan(1), parameters[1]));
            }
            if (operation == O::Scan) {
                ScanInput input(has_console_io() ? console_input_stream() : CstdStream{
                    stdin, [](void *stream) { return std::fgetc(static_cast<std::FILE *>(stream)); },
                    [](void *stream, int c) { std::ungetc(c, static_cast<std::FILE *>(stream)); }, nullptr, nullptr,
                });
                return status(scan(input, args, parameters[0]));
            }
            if (operation == O::ReadLine) {
                const auto type = imported.signature->element;
                const auto capacity = signed_bits(bits(convert(args[1], parameters[1])), parameters[1]);
                if (capacity <= 0)
                    return {type, Pointer{}};
                require(static_cast<uint64_t>(capacity) <= limits.output_bytes, "cstd fgets input limit exceeded");
                const auto buffer = format_destination(convert(args[0], parameters[0]), S::Char);
                check_buffer(buffer, static_cast<size_t>(capacity));
                const auto handle = bits(convert(args[2], parameters[2]));
                const auto result = read_stream(handle, imported, [&](CstdStream stream) {
                    std::string line;
                    while (line.size() < static_cast<size_t>(capacity) - 1) {
                        tick();
                        const int byte = stream.get(stream.context);
                        if (byte == EOF) {
                            if (stream.error(stream.context))
                                return -1;
                            break;
                        }
                        line += static_cast<char>(byte);
                        if (byte == '\n')
                            break;
                    }
                    if (line.empty() && capacity > 1)
                        return -1;
                    write_chars(buffer, line, true);
                    return 0;
                });
                return {type, result == 0 ? buffer.pointer : Pointer{}};
            }
            const auto handle = bits(convert(args[0], parameters[0]));
            if (operation == O::PrintFile && (eval_output || has_console_io()) && output_handle(handle)) {
                const auto output = format_output(args.subspan(1));
                append_eval_output(output);
                return integer(output.size());
            }
            if (operation == O::PrintFile) {
                return status(imported.file_access(handle, [&](CstdStream stream) {
                    const auto output = format_output(args.subspan(1));
                    return stream.write(stream.context, output.data(), output.size()) == output.size() ? int(output.size()) : -1;
                }));
            }
            return status(read_stream(handle, imported, [&](CstdStream stream) {
                ScanInput input(stream);
                return scan(input, args.subspan(1), parameters[1]);
            }));
        }
        Value invoke(const std::string &name, const std::vector<Value> &arguments, TypePtr signature = {}) {
            if (builtin_print(name))
                return print(arguments);
            if (auto imported = imported_functions.find(name);
                imported != imported_functions.end() && imported->second.operation != CstdOperation::None &&
                (eval_output || has_console_io() || !plain_output(imported->second.operation)) &&
                (has_console_io() || !interactive_stdio(imported->second.operation))) {
                const auto &function = imported->second;
                if (function.operation < CstdOperation::Print)
                    return invoke_memory(name, arguments, std::move(signature), function);
                require(!signature || bare(signature)->equals(*function.signature), "module function prototype does not match imported signature: " + name);
                const auto fixed = function.signature->parameters.size();
                require(variadic(function.operation) ? arguments.size() >= fixed : arguments.size() == fixed, "wrong argument count for " + name);
                tick();
                if (function.operation == CstdOperation::Eval)
                    return eval_source(arguments[0], function.signature);
                if (function.operation == CstdOperation::ConsoleEval)
                    return eval_console(arguments, function);
                if (!interactive_stdio(function.operation))
                    return invoke_stdio(arguments, function);
                if (auto value = console_stdio(arguments, function))
                    return *value;
            }
            if (auto callback = callbacks.find(name); callback != callbacks.end()) {
                require(!functions.contains(name), "native callback conflicts with C definition: " + name);
                return invoke_native(name, arguments, callback->second, std::move(signature));
            }
            auto found = functions.find(name);
            require(found != functions.end(), "undefined function: " + name);
            auto &plan = found->second;
            require(arguments.size() == plan.function->parameters.size(), "wrong argument count for " + name);
            require(frames.size() < limits.recursion, "recursion limit exceeded");
            auto frame = std::make_unique<Frame>();
            frame->plan = &plan;
            auto *active = frame.get();
            frames.push_back(std::move(frame));
            try {
                sync(*active, {0});
                for (size_t i = 0; i < arguments.size(); ++i) {
                    auto symbol = &analyzer.symbol(plan.function->parameters[i]);
                    store(object(symbol), arguments[i], true);
                }
                size_t pc = 0;
                while (pc < plan.code.size()) {
                    const auto &instruction = plan.code[pc++];
                    if (instruction.node)
                        location = instruction.node->location;
                    tick();
                    sync(*active, instruction.path);
                    if (instruction.action == Action::Expression)
                        eval(*instruction.expression);
                    else if (instruction.action == Action::Declaration)
                        declaration(dynamic_cast<const DeclarationNode &>(*instruction.node));
                    else if (instruction.action == Action::Test) {
                        if (!truth(eval(*instruction.expression)))
                            pc = plan.labels[instruction.target];
                    } else if (instruction.action == Action::Jump)
                        pc = plan.labels[instruction.target];
                    else if (instruction.action == Action::Selection) {
                        auto value = bits(convert(eval(*instruction.expression), instruction.control_type));
                        auto label = instruction.target;
                        for (auto [constant, target] : instruction.cases)
                            if (constant == value) {
                                label = target;
                                break;
                            }
                        pc = plan.labels[label];
                    } else if (instruction.action == Action::Return) {
                        auto result_type = analyzer.symbols().lookup(name)->type->element;
                        Value value;
                        if (instruction.expression)
                            value = eval(*instruction.expression);
                        else if (instruction.node == nullptr && name == "main")
                            value = integer(0);
                        else
                            require(bare(result_type)->kind == K::Scalar && bare(result_type)->scalar == S::Void, "missing return value in " + name);
                        value = convert(value, result_type);
                        while (!active->scopes.empty())
                            pop(*active);
                        clear_temporaries(*active);
                        frames.pop_back();
                        return value;
                    }
                    clear_temporaries(*active);
                }
                fail("function plan has no return");
            } catch (...) {
                while (!active->scopes.empty())
                    pop(*active);
                clear_temporaries(*active);
                frames.pop_back();
                throw;
            }
        }
        void check_native_definitions(const ProgramNode &program) {
            for (const auto &node : program.declarations)
                if (auto f = dynamic_cast<const FunctionNode *>(node.get()); f && f->body)
                    require(!callbacks.contains(f->name.get_token()) && !imported_functions.contains(f->name.get_token()), "native callback conflicts with C definition: " + f->name.get_token());
        }
        void install(const ProgramNode &program) {
            check_native_definitions(program);
            for (const auto &node : program.declarations) {
                if (auto f = dynamic_cast<const FunctionNode *>(node.get()); f && f->body) {
                    auto &plan = functions[f->name.get_token()];
                    plan.function = f;
                    for (const auto &param : f->parameters)
                        plan.locals[0].push_back(&analyzer.symbol(param));
                    Builder builder{*this, plan, {0}, {}};
                    for (const auto &s : f->body->statements)
                        builder.build(*s);
                    builder.emit(Action::Return);
                }
                if (auto d = dynamic_cast<const DeclarationNode *>(node.get()); d && !d->is_typedef)
                    for (const auto &decl : d->declarators) {
                        if (bare(decl.type ? decl.type : d->declared_type())->kind == K::Function)
                            continue;
                        if (!d->storage.empty() && d->storage.front() == "extern" && !decl.initializer)
                            continue;
                        const auto &symbol = analyzer.symbol(decl);
                        if (!globals.contains(&symbol))
                            globals[&symbol] = allocate(symbol.type, true);
                    }
            }
            for (const auto &node : program.declarations)
                if (auto d = dynamic_cast<const DeclarationNode *>(node.get()))
                    declaration(*d);
        }
        void load_source(std::istream &source) {
            if (imported_source.empty()) {
                Parser parser(source);
                submissions.push_back(parser.parse_program());
            } else {
                std::ostringstream combined;
                combined << imported_source << '\n' << source.rdbuf();
                std::istringstream input(std::move(combined).str());
                Parser parser(input);
                submissions.push_back(parser.parse_program());
            }
            load(*submissions.back());
        }
        void load(const ProgramNode &program) {
            remaining = limits.instructions;
            configure_variadic_imports(analyzer);
            analyzer.validate(program);
            check_import_signatures(analyzer);
            install(program);
            session_source = program.to_string();
            declaration_count = program.declarations.size();
        }
        std::optional<std::string> display(const Value &value) {
            if (std::holds_alternative<std::monostate>(value.data))
                return {};
            if (auto n = std::get_if<uint64_t>(&value.data))
                return unsigned_type(value.type) ? std::to_string(*n) : std::to_string(signed_bits(*n, value.type));
            if (auto n = std::get_if<double>(&value.data)) {
                char buffer[128];
                auto result = bare(value.type)->scalar == S::Float ? std::to_chars(buffer, buffer + sizeof(buffer), static_cast<float>(*n)) : std::to_chars(buffer, buffer + sizeof(buffer), *n);
                require(result.ec == std::errc{}, "cannot display floating result");
                return std::string(buffer, result.ptr);
            }
            if (auto pointer = std::get_if<Pointer>(&value.data)) {
                require(!pointer->allocation || pointer->allocation->alive, "result points to an expired object");
                std::ostringstream text;
                text << "0x" << std::hex << (pointer->allocation ? pointer->allocation->address + pointer->offset : uintptr_t(0));
                return text.str();
            }
            auto name = bare(value.type)->name;
            return name.empty() ? "<struct>" : "<struct " + name + ">";
        }
        std::optional<std::string> query(const FunctionNode &function) {
            require(frames.size() < limits.recursion, "recursion limit exceeded");
            auto &plan = functions.at(function.name.get_token());
            auto frame = std::make_unique<Frame>();
            frame->plan = &plan;
            auto *active = frame.get();
            frames.push_back(std::move(frame));
            try {
                sync(*active, {0});
                auto value = eval(dynamic_cast<const ExprNode &>(*function.body->statements.front()));
                auto text = display(value);
                while (!active->scopes.empty())
                    pop(*active);
                clear_temporaries(*active);
                frames.pop_back();
                return text;
            } catch (...) {
                while (!active->scopes.empty())
                    pop(*active);
                clear_temporaries(*active);
                frames.pop_back();
                throw;
            }
        }
        Value eval_console(std::span<const Value> arguments, const ImportedFunction &imported) {
            require(!console_io && !eval_output, "cannot start a console evaluation from another evaluation");
            const auto &parameters = imported.signature->parameters;
            const auto source = c_string(convert(arguments[0], parameters[0]));
            const auto background = static_cast<int>(signed_bits(bits(convert(arguments[1], parameters[1])), parameters[1]));
            if (!imported.console->begin(background))
                return integer(0);

            console_io = imported.console.get();
            struct RestoreConsole {
                Implementation &runtime;
                SourceLocation location;
                std::optional<int> lookahead;
                bool eof;
                ~RestoreConsole() {
                    runtime.console_io->end();
                    runtime.console_io = nullptr;
                    runtime.console_lookahead = lookahead;
                    runtime.console_eof = eof;
                    runtime.location = std::move(location);
                }
            } restore{*this, location, std::exchange(console_lookahead, std::nullopt),
                      std::exchange(console_eof, false)};
            console_ticks = 0;

            try {
                if (auto result = submit(source)) {
                    console_io->flush();
                    append_eval_output(*result);
                    append_eval_output("\n");
                }
            } catch (const std::runtime_error &error) {
                console_io->flush();
                append_eval_output(std::string("Error: ") + error.what() + "\n");
            }
            return integer(1);
        }
        Value eval_source(const Value &argument, const TypePtr &signature) {
            const auto &type = signature->element;
            const auto source = c_string(convert(argument, signature->parameters.front()));
            std::string output;
            struct Restore {
                Implementation &runtime;
                std::string *output;
                SourceLocation location;
                ~Restore() {
                    runtime.eval_output = output;
                    runtime.location = std::move(location);
                }
            } restore{*this, eval_output, location};
            eval_output = &output;
            const auto append_line = [&](std::string_view text) {
                if (!output.empty() && output.back() != '\n')
                    output += '\n';
                output += text;
            };
            try {
                if (auto result = submit(source))
                    append_line(*result);
            } catch (const std::runtime_error &error) {
                append_line(std::string("Error: ") + error.what());
            }
            if (output.size() >= limits.object_bytes || output.size() > limits.output_bytes)
                return {type, Pointer{}};
            try {
                const auto size = output.size() + 1;
                if (auto *allocation = allocate_storage(size, AllocationKind::Heap)) {
                    const Pointer pointer{allocation, 0, 0, size};
                    const auto &character = type->element;
                    for (size_t i = 0; i < output.size(); ++i)
                        allocation->cells.emplace_hint(allocation->cells.end(), i, Cell{integer(static_cast<unsigned char>(output[i]), character), true, false});
                    allocation->cells.emplace_hint(allocation->cells.end(), output.size(), Cell{integer(0, character), true, false});
                    return {type, pointer};
                }
            } catch (const std::bad_alloc &) {
                // A transcript that cannot be allocated is reported as a null pointer.
            }
            return {type, Pointer{}};
        }
        std::optional<std::string> submit(const std::string &input) {
            auto end = input.find_last_not_of(" \t\r\n");
            if (end == std::string::npos)
                return {};
            auto text = input.substr(0, end + 1);
            std::istringstream probe(text);
            Scanner scanner(probe);
            std::string first_name, last_token;
            bool empty_statements = true;
            for (const auto &token : scanner.lex()) {
	        mx::TOKEN_TYPE token_type = token.get_type();
		if (token_type == TOKEN_TYPE::TOKEN_NULL)
                    break;
                if (token_type == TOKEN_TYPE::TOKEN_ERROR)
                    throw ParserException("Expected valid interactive input", SourceLocation::from_token(token));
                last_token = token.get_token();
                if (first_name.empty())
                    first_name = last_token;
                empty_statements &= last_token == ";";
            }
            if (empty_statements)
                return {};
            static const std::set<std::string> specifiers = {"void", "_Bool", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "const", "volatile", "restrict", "typedef", "static", "extern", "struct", "enum", "union", "inline", "auto", "register", "_Atomic", "_Complex", "_Static_assert"};
            auto symbol = analyzer.symbols().lookup(first_name);
            bool declaration = specifiers.contains(first_name) || (symbol && symbol->kind == SemanticSymbolKind::Typedef);
            bool suppress = last_token == ";";
            std::string query_name;
            if (declaration) {
                if (last_token != ";")
                    text += "\n;";
            } else {
                do {
                    query_name = "__ls_repl_query_" + std::to_string(query_count++);
                } while (analyzer.symbols().lookup(query_name));
                text = "void " + query_name + "(void){\n" + text + (suppress ? "\n}\n" : "\n;}\n");
            }
            std::istringstream source(session_source + "\n" + text);
            Parser parser(source);
            auto candidate = parser.parse_program();
            SemanticAnalyzer verification;
            configure_variadic_imports(verification);
            verification.validate(*candidate, true);
            check_import_signatures(verification);
            require(candidate->declarations.size() >= declaration_count, "interactive declaration history changed unexpectedly");
            candidate->declarations.erase(candidate->declarations.begin(), candidate->declarations.begin() + declaration_count);
            FunctionNode *submission_function = nullptr;
            bool expression = false;
            if (!declaration) {
                submission_function = dynamic_cast<FunctionNode *>(candidate->declarations.back().get());
                require(submission_function && submission_function->body, "REPL input must contain expressions, statements, declarations, or function definitions");
                const auto &statements = submission_function->body->statements;
                expression = statements.size() == 1 && dynamic_cast<ExprNode *>(statements.front().get());
            }
            auto accepted = candidate.get();
            check_native_definitions(*accepted);
            auto canonical = candidate->to_string();
            submissions.push_back(std::move(candidate));
            analyzer.append(*accepted, true);
            session_source += "\n" + canonical;
            declaration_count += accepted->declarations.size();
            install(*accepted);
            if (submission_function) {
                if (expression) {
                    auto result = query(*submission_function);
                    if (!suppress)
                        return result;
                } else
                    invoke(query_name, {});
            }
            return {};
        }
        void check_import_signatures(const SemanticAnalyzer &environment) {
            for (const auto &[name, imported] : imported_functions)
                if (auto symbol = environment.symbols().lookup(name))
                    require(symbol->kind == SemanticSymbolKind::Function && symbol->type->equals(*imported.signature), "module function prototype does not match imported signature: " + name);
        }
        void configure_variadic_imports(SemanticAnalyzer &environment) {
            auto names = variadic_callbacks;
            for (const auto &[name, imported] : imported_functions)
                if (variadic(imported.operation))
                    names.insert(name);
            environment.set_variadic_imports(std::move(names));
        }
    };
    ExecutionException::ExecutionException(const std::string &message, SourceLocation location) : std::runtime_error(SemanticException(message, location).what()), location(std::move(location)) {}
    Interpreter::Interpreter(ExecutionLimits limits) : implementation(std::make_unique<Implementation>(limits)), limits(limits) {}
    Interpreter::~Interpreter() = default;
    std::unique_ptr<Interpreter::Implementation> Interpreter::replacement_for_load() const {
        implementation->require(!implementation->in_callback, "cannot reenter interpreter from native callback");
        auto next = std::make_unique<Implementation>(limits);
        next->callbacks = implementation->callbacks;
        next->variadic_callbacks = implementation->variadic_callbacks;
        next->imported_functions = implementation->imported_functions;
        next->imported_source = implementation->imported_source;
        next->interrupt_handler = implementation->interrupt_handler;
        next->host_read = implementation->host_read;
        next->host_write = implementation->host_write;
        next->console_lookahead = implementation->console_lookahead;
        next->console_eof = implementation->console_eof;
        return next;
    }
    void Interpreter::load(const ProgramNode &program) {
        auto next = replacement_for_load();
        if (next->imported_source.empty()) {
            next->load(program);
        } else {
            std::istringstream source(program.to_string());
            next->load_source(source);
        }
        implementation = std::move(next);
    }
    void Interpreter::load(std::istream &source) {
        auto next = replacement_for_load();
        next->load_source(source);
        implementation = std::move(next);
    }
    std::optional<std::string> Interpreter::submit(const std::string &source) {
        implementation->require(!implementation->in_callback, "cannot reenter interpreter from native callback");
        implementation->remaining = limits.instructions;
        return implementation->submit(source);
    }
    void Interpreter::set_interrupt_handler(std::function<bool()> handler) {
        implementation->require(!implementation->in_callback, "cannot reenter interpreter from native callback");
        implementation->interrupt_handler = std::move(handler);
    }
    void Interpreter::set_console_io(std::function<int()> read,
                                     std::function<void(std::string_view)> write) {
        auto &runtime = *implementation;
        runtime.require(!runtime.in_callback && !runtime.console_io, "cannot replace active console input");
        runtime.require(read && write, "console input and output callbacks are required");
        runtime.host_read = std::move(read);
        runtime.host_write = std::move(write);
        runtime.console_lookahead.reset();
        runtime.console_eof = false;
    }
    void Interpreter::import_module(const std::string &module_path, const std::string &declarations_path) {
        import_module(module_path, declarations_path, {});
    }
    void Interpreter::import_module(const std::string &module_path, const std::string &declarations_path,
                                    NativeModuleDispatch dispatch) {
        auto &runtime = *implementation;
        runtime.require(!runtime.in_callback, "cannot reenter interpreter from native callback");
        auto imports = load_native_module(module_path, declarations_path, std::move(dispatch));
        if (runtime.host_read) {
            std::vector<NativeImport> aliases;
            using O = CstdOperation;
            for (const auto &function : imports.functions) {
                if (!function.name.starts_with("cstd_"))
                    continue;
                std::string_view declaration;
                switch (function.operation) {
                case O::Scan: declaration = "int scanf(const char *format);"; break;
                case O::ScanFile: declaration = "int fscanf(unsigned long long file, const char *format);"; break;
                case O::ReadLine: declaration = "char *fgets(char *buffer, int count, unsigned long long file);"; break;
                case O::ReadBlock: declaration = "unsigned long fread(void *buffer, unsigned long size, unsigned long count, unsigned long long file);"; break;
                case O::GetChar: declaration = "int getchar(void);"; break;
                case O::GetFileChar: declaration = "int fgetc(unsigned long long file);"; break;
                case O::FileEof: declaration = "int feof(unsigned long long file);"; break;
                case O::FileError: declaration = "int ferror(unsigned long long file);"; break;
                default: continue;
                }
                aliases.push_back(function);
                aliases.back().name = function.name.substr(5);
                imports.declarations += declaration;
                imports.declarations += '\n';
            }
            for (auto &alias : aliases)
                imports.functions.push_back(std::move(alias));
        }
        for (const auto &function : imports.functions) {
            runtime.require(!builtin_print(function.name), "invalid or reserved native function name");
            runtime.require(!runtime.callbacks.contains(function.name) && !runtime.imported_functions.contains(function.name), "native function already registered: " + function.name);
            runtime.require(!runtime.functions.contains(function.name), "native callback conflicts with C definition: " + function.name);
        }
        submit(imports.declarations);
        for (auto &function : imports.functions) {
            runtime.imported_functions.emplace(function.name, Implementation::ImportedFunction{
                std::move(function.signature), function.operation, std::move(function.file_access), std::move(function.path_access), std::move(function.console)});
            if (function.callback)
                runtime.callbacks.emplace(function.name, std::move(function.callback));
        }
        runtime.configure_variadic_imports(runtime.analyzer);
        runtime.imported_source += "\n" + imports.declarations;
    }
    void Interpreter::register_function(const std::string &name, NativeCallback callback) {
        auto &runtime = *implementation;
        runtime.require(!runtime.in_callback, "cannot reenter interpreter from native callback");
        runtime.require(!name.empty() && !builtin_print(name), "invalid or reserved native function name");
        auto identifier_start = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
        runtime.require(identifier_start(name.front()) && std::all_of(name.begin(), name.end(), [&](char c) { return identifier_start(c) || (c >= '0' && c <= '9'); }), "invalid native function name");
        runtime.require(bool(callback), "native callback must not be empty");
        runtime.require(!runtime.callbacks.contains(name) && !runtime.imported_functions.contains(name), "native function already registered: " + name);
        runtime.require(!runtime.functions.contains(name), "native callback conflicts with C definition: " + name);
        auto symbol = runtime.analyzer.symbols().lookup(name);
        runtime.require(!symbol || symbol->kind == SemanticSymbolKind::Function, "native callback conflicts with C object: " + name);
        runtime.callbacks.emplace(name, std::move(callback));
    }
    void Interpreter::register_variadic_function(const std::string &name, NativeCallback callback) {
        register_function(name, std::move(callback));
        implementation->variadic_callbacks.insert(name);
        implementation->configure_variadic_imports(implementation->analyzer);
    }
    ExecutionValue Interpreter::call(const std::string &name, const std::vector<ExecutionValue> &arguments) {
        auto &runtime = *implementation;
        runtime.require(!runtime.in_callback, "cannot reenter interpreter from native callback");
        runtime.remaining = limits.instructions;
        std::vector<Value> args;
        for (const auto &arg : arguments)
            args.push_back(runtime.from_public(arg));
        auto value = runtime.invoke(name, args);
        if (auto n = std::get_if<uint64_t>(&value.data))
            return unsigned_type(value.type) ? ExecutionValue(*n) : ExecutionValue(signed_bits(*n, value.type));
        if (auto n = std::get_if<double>(&value.data))
            return *n;
        if (std::holds_alternative<std::monostate>(value.data))
            return std::monostate{};
        runtime.fail("public calls return scalar values only; use a C wrapper for object results");
    }
    ExecutionValue Interpreter::call_main(const std::vector<std::string> &arguments) {
        auto &runtime = *implementation;
        runtime.require(!runtime.in_callback, "cannot reenter interpreter from native callback");
        auto main = runtime.functions.find("main");
        if (main == runtime.functions.end() || main->second.function->parameters.empty())
            return call();

        runtime.location = main->second.function->location;
        const auto signature = runtime.analyzer.symbols().lookup("main")->type;
        const auto &parameters = signature->parameters;
        const auto int_type = Type::scalar_type(S::Int);
        const auto character = Type::scalar_type(S::Char);
        const auto string_pointer = Type::pointer(character);
        const auto argv_type = Type::pointer(string_pointer);
        runtime.require(bare(signature->element)->equals(*int_type) && parameters.size() == 2 &&
                            bare(parameters[0])->equals(*int_type) && bare(parameters[1])->equals(*argv_type),
                        "main with parameters must have signature int main(int argc, char **argv)");
        runtime.require(arguments.size() <= std::numeric_limits<int32_t>::max(), "too many arguments for main");
        runtime.remaining = limits.instructions;
        return runtime.to_public(runtime.invoke("main", {runtime.integer(arguments.size()), runtime.make_argv(arguments, character, string_pointer)}));
    }
} // namespace mx
