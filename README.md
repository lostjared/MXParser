# MXParser

MXParser is a simple C++23 parser built on MXLex.

See [LANGUAGE.md](LANGUAGE.md) for the supported language syntax, runtime
behavior, examples, and limitations.

## Requirements

- A C++23 compiler and standard library with `std::generator` (`<generator>`),
  such as GCC 14 or newer with libstdc++. [GCC 14 release notes](https://gcc.gnu.org/gcc-14/changes.html)
- Installed MXLex headers and library with coroutine-based `Scanner::lex()`.
  [MXLex repository](https://github.com/lostjared/MXLex)
- CMake 3.20 or newer with Make or Ninja, or Pcons 0.24 or newer with Python
  3.11 or newer and Ninja for the Pcons commands below. `uvx` runs Pcons on
  demand. [CMake C++ standard support](https://cmake.org/cmake/help/latest/prop_tgt/CXX_STANDARD.html), [Pcons package](https://pypi.org/project/pcons/)
- GNU Readline development files for `ls-c` on Unix-like systems. Windows
  uses its native console API.
- libffi development files for native imports and 8-bit PCRE2 development
  files (10.30 or newer) for `cstd`. Native modules are enabled by default.
  Use `-DWITH_NATIVE_MODULES=OFF` with CMake or `WITH_NATIVE_MODULES=0` with
  Pcons to build without them.
- `pkg-config` (or `pkgconf`) for Pcons dependency discovery and for CMake
  builds that find PCRE2 through its `pkg-config` metadata.
- Python 3 and a C compiler for the Unix terminal and C99 comparison tests,
  respectively.
- SDL3 development files (3.2 or newer) for the optional graphics demo. Enable
  it in CMake with `-DWITH_SDL3_DEMO=ON`.

MXParser consumes installed dependencies and does not require their source
repositories to be adjacent to the MXParser checkout. Standard prefixes such
as `/usr` and `/usr/local` are searched automatically.

### Debian 13 (Trixie)

Install the default CMake build dependencies, including native imports and
`cstd`. Debian 13 provides GCC 14 as its default compiler. [Debian g++ package](https://packages.debian.org/trixie/g%2B%2B)

```bash
sudo apt update
sudo apt install build-essential cmake git pkgconf python3 libreadline-dev libffi-dev libpcre2-dev
```

For the Pcons build, install Ninja and `uv`. Open a new terminal after
`pipx ensurepath` so `uvx` is on your `PATH`. [uv installation guide](https://docs.astral.sh/uv/getting-started/installation/)

```bash
sudo apt install ninja-build pipx
pipx install uv
pipx ensurepath
```

For the optional graphics demo, install SDL3. [Debian SDL3 package](https://packages.debian.org/trixie/libsdl3-dev)

```bash
sudo apt install libsdl3-dev
```

### Arch Linux

Install the default CMake build dependencies. `base-devel` supplies GCC,
Make, and `pkgconf`. [Arch base-devel package](https://archlinux.org/packages/core/any/base-devel/)

```bash
sudo pacman -Syu --needed base-devel cmake git python readline libffi pcre2
```

For the Pcons build, install Ninja and `uv`. [Arch uv package](https://archlinux.org/packages/extra/x86_64/uv/)

```bash
sudo pacman -S --needed ninja uv
```

For the optional graphics demo, install SDL3. [Arch SDL3 package](https://archlinux.org/packages/extra/x86_64/sdl3/)

```bash
sudo pacman -S --needed sdl3
```

### Install MXLex

On either distro, run these commands from the MXParser checkout to build and
install MXLex under `/usr/local`. If you already have an MXLex checkout, use
its path and skip the clone.

```bash
git clone https://github.com/lostjared/MXLex.git ../MXLex
cmake -S ../MXLex -B ../MXLex/build/cmake -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build ../MXLex/build/cmake --parallel
sudo cmake --install ../MXLex/build/cmake
```

### Windows (Visual Studio and vcpkg)

Use an x64 Visual Studio developer shell with C++23 `<generator>` support
(tested with Visual Studio 2026) and CMake and Ninja on `PATH`. Install MXLex
with the same compiler, architecture, and build configuration. Set
`VCPKG_ROOT` to your vcpkg checkout and run these PowerShell commands from
the MXParser checkout. CMake defaults to `C:\acmx\lsc` on Windows and looks
there for MXLex. Set `CMAKE_INSTALL_PREFIX` at configure time to change the
destination and `CMAKE_PREFIX_PATH` if MXLex is installed elsewhere.

```powershell
& "$env:VCPKG_ROOT/vcpkg.exe" install libffi:x64-windows pcre2:x64-windows
cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build/windows
ctest --test-dir build/windows --output-on-failure
cmake --install build/windows
$env:Path = "$env:VCPKG_ROOT/installed/x64-windows/bin;$env:Path"
& "C:/acmx/lsc/bin/ls-c.exe" --module cstd -e "cstd_sqrt(81.0)"
```

For the optional graphics module, install `sdl3:x64-windows` and configure
with `-DWITH_SDL3_DEMO=ON`. For a build without native modules, configure
with `-DWITH_NATIVE_MODULES=OFF` and omit the vcpkg dependency and toolchain
steps. Run `ls-c.exe --repl` to use Windows console line editing.

## Building with Pcons

On Windows, run `python install-mxparser.py` in the same developer shell used
to install MXLex with Pcons. Make `pkgconf` available on `PATH` and add the
vcpkg triplet's `lib/pkgconfig` directory to `PKG_CONFIG_PATH`. The installer
defaults to `C:\acmx\lsc`. Use `--prefix` to change the install
location and `--mxlex-prefix` if MXLex is installed elsewhere.

After installing MXLex, run from the MXParser repository:

```bash
uvx pcons -B build/pcons --reconfigure
```

If MXLex is installed under a non-standard prefix, pass it through `PREFIX`:

```bash
uvx pcons -B build/pcons \
    PREFIX=/path/to/mxlex-prefix \
    --reconfigure
```

This builds the static `mxparser` library and three example/test programs:

- `build/pcons/test-parser`
- `build/pcons/parser-test`
- `build/pcons/ls-c`

Native-module builds also produce the `cstd` shared library.

For example:

```bash
./build/pcons/parser-test --input /path/to/source-file
./build/pcons/ls-c /path/to/expression-file
```

Use `VARIANT=debug` for a debug build or `PROGRAMS=0` to build only the
library.

### Installation

The default installation is staged under `dist`:

```bash
uvx pcons -B build/pcons all install
```

To use another prefix:

```bash
uvx pcons -B build/pcons \
    PCONS_INSTALL_PREFIX=/path/to/prefix \
    PCONS_FINAL_PREFIX=/path/to/prefix \
    all install
```

The installation contains `bin/ls-c` when programs are enabled, plus
`libmxparser.a`, the public headers, and `lib/pkgconfig/mxparser.pc`.
Consumers must also be able to find the installed
MXLex package referenced by that metadata.

## Building with CMake

For dependencies installed in standard prefixes:

```bash
cmake -S . -B build/cmake
cmake --build build/cmake
cmake --install build/cmake --prefix /path/to/prefix
```

For non-standard dependency prefixes:

```bash
cmake -S . -B build/cmake \
    -DCMAKE_PREFIX_PATH="/path/to/mxlex-prefix"
cmake --build build/cmake
```

## Interactive REPL

`ls-c` uses the bundled `MXParser/argx.hpp` for command-line options. Long and short names are equivalent:

| Short | Long | Action |
|-------|------|--------|
| `-h` (alone) | `--help` | Show usage and options |
| `-s` | `--syntax` | Print expression syntax |
| `-S` | `--syntax-program` | Print translation-unit syntax |
| `-c` | `--check-program` | Validate a translation unit |
| `-r` | `--run-program` | Execute `main` |
| `-p` | `--print-result` | Execute `main` and print its result |
| `-e 'source'` | `--eval 'source'` | Evaluate inline source and print its expression value |
| `-h file.c ...` | `--helpers file.c ...` | Load helper source files in run, print-result, or eval mode |
| `-i` | `--repl` | Start the REPL, optionally preloading a file |
| `-f filename` | `--file filename` | Select the input file |
| `-m cstd,graphics` | `--module cstd,graphics` | Load one or more native modules by name or shared-library path |
| `-H header.ls-h` | `--imports header.ls-h` | Override the import header for each module, in the same order |
| `-n count` | `--instructions count` | Set the execution budget; 0 disables it for a long-running game or REPL session |
| | `--args0` | Append NUL-terminated arguments from standard input in run, print-result, or eval mode |

Choose one mode. A filename can also be positional, so `ls-c -r example.c`
and `ls-c --run-program --file example.c` are equivalent. Options may appear
before or after the filename. Use `--` before a positional filename beginning
with `-`, or pass it with `-f`. A filename without a mode keeps the legacy
expression demo behavior.

In `-r` and `-p` modes, put program arguments after the filename and `--`.
Declare `int main(int argc, char **argv)` or `int main(int argc, char *argv[])`
to receive them. `argv[0]` is the filename as supplied on the command line,
`argv[1]` is the first program argument, and `argv[argc]` is a null pointer.
`argc` includes the filename, so it is one with no program arguments.
The strings and array entries are writable. A parameterless `main` still runs
and ignores any supplied arguments.

```bash
ls-c -m cstd -r file.c -- "arg1" "two words" --flag
```

Use `--args0` to pass a file list from `shell-cmd` directly to the program.
Each NUL-terminated record becomes one argument, including paths with spaces
or newlines. Arguments supplied after `--` come first. An empty stream adds
zero arguments. The option reads standard input to EOF before running the code.

```bash
shell-cmd -print0 . '\.c$' | ls-c -m cstd -r main.c --args0
```

Pass one quoted source string to `-e` or `--eval` to evaluate it in a fresh
session. As in the REPL, a trailing semicolon suppresses the expression value.
Statements can write to standard output with `lsprintf`.

```bash
./build/cmake/ls-c -e '6 * 7'
./build/cmake/ls-c --eval '{ int n = 6 * 7; lsprintf("answer=%d\n", n); }'
./build/cmake/ls-c --eval='-6 * 7'  # Attach source that starts with a dash
```

Use `-h` or `--helpers` to share functions, structs, typedefs, and globals
across source files. The helper list runs up to the next option or `--`.
ls-C reads the files in the order listed as one translation unit, before
the main file or inline source. Put dependencies first or declare them
before use. In run and print-result modes, give the main filename before
the helper list or select it with `-f`.

```bash
ls-c -m cstd -r file1.c -h file2.c file3.c
ls-c -m cstd -e 'helper_function()' --helpers file2.c file3.c
```

Pass arguments after `--` or through `--args0` to make them available to the
snippet as read-only strings. `argc` counts them, `argv[0]` is the first value, and `argv[argc]` is
a null pointer. Keep any `ls-c` options before `--`.

```bash
ls-c -e 'lsprintf("%s\n", argv[0]);' -- 'Hello world'
shell-cmd --exec-argv . -- ls-c '\.cpp$' -e 'lsprintf("%s\n", argv[0]);' -- '%1'
```

Start an interactive session with GNU Readline editing/history on Unix, or native
Windows console line editing on Windows:

```bash
./build/ls-c --repl
# Running ./build/ls-c without arguments also starts the REPL.
```

```text
>>> 1 + 2 * 3
7
>>> int count = 4
>>> count += 2
6
>>> double half(double x) {
...     return x / 2.0;
... }
...
>>> half(count)
3
>>> lsprintf("count=%d\n", count);
count=6
>>> :quit
```

Variables, typedefs, structs/enums, functions, and side effects persist. Declare
variables using C types; function definitions follow the existing C subset and
use `(void)` for no parameters. Open a function's `{` on its first line to enter
a multiline definition. Parentheses, brackets, braces, and block comments produce
`...` continuation prompts. Once at `...`, enter a blank line after completing the
code to submit it. Blank lines inside unclosed brackets or block comments keep
collecting input. Expressions print bare values (without `Result:`);
a trailing semicolon suppresses the value, and void calls print none. Declarations
can omit their final semicolon. Runtime initializers such as `double y=half(count)`
are allowed in the REPL. Accepted initializers and earlier calls are never replayed.

Statements such as `if`, `while`, `do`/`while`, `for`, and `switch`, blocks, and
multiple statements per submission execute without displaying a result. They can
update session variables and call functions. Variables declared inside a block or
`for` loop stay local to it. Open a statement's `{` on its first line for multiline
input, then enter a blank line to submit it. You can put `else` on a new line after
`}`, and add more statements before the blank line:

```c
for (int i = 0; i < 3; ++i) {
    if (i != 1) count += i;
}
```

Use `:help`, `:quit`/`:exit`, `exit()`/`quit()`, `:reset` to clear the session, and
`:cancel` to discard unfinished input. Ctrl-C cancels pending terminal input or
interrupts running interpreter code and returns to the prompt. Session variables
and completed side effects are preserved when execution is interrupted.
Ctrl-D exits on Unix, and Ctrl-Z followed by Enter exits on Windows. Readline keeps
up to 500 input lines in memory for arrow-key history. The Windows console provides
native editing/history. Redirected input works on either platform without prompts.

Preload a file's declarations/functions without automatically calling `main`:

```bash
./build/ls-c --repl examples/functions.c
# Then enter: factorial(5), average(2.5, 5.0), or main()
```

Normal C duplicate-definition rules apply; use assignments to change variables
or `:reset` before defining them again. Compile/type errors leave accepted state
unchanged. Runtime errors report the problem and return to the prompt, retaining
completed writes; a validated declaration whose initializer fails remains bound
(with its zero-initialized or partially initialized storage). Object results show
an address or struct summary; use member expressions or `lsprintf` to inspect them.
Session state is discarded when the REPL exits, and history is not saved to disk.
Existing file execution/check/syntax modes keep their behavior.

The CMake Windows build does not search for or link Readline. For a Visual Studio
Debug build, start it with `.\build\Debug\ls-c.exe --repl`. Build with a C++23
Windows toolchain and MXLex. Compiler-specific overflow
intrinsics have been replaced with portable checked arithmetic. On Unix, a
nonstandard Readline installation can be selected using `CMAKE_PREFIX_PATH`, or
`READLINE_INCLUDE_DIR` and `READLINE_LIBRARY`. Pcons also links Readline only on
non-Windows builds. The static parser library itself has no Readline dependency.

## C expressions

Use `Parser::parse_expression()` to obtain an expression AST without evaluating
it or writing output files. It accepts one expression and an optional trailing
semicolon, and throws `ParserException` for invalid input:

```cpp
#include <MXParser/parser.hpp>
#include <sstream>

std::istringstream input("ptr->items[i + 1] != 0 ? f(x, y) : -1");
mx::Parser parser(input);
auto expression = parser.parse_expression();
std::cout << expression->to_string() << '\n';
```

`parse_expressions()` returns a vector of ASTs for semicolon-separated
expressions. The final semicolon is optional; empty statements are ignored.
Both APIs consume their input stream. Register typedef names before parsing
with `parser.add_type_name("size_t")` to distinguish casts from parentheses.
For translation units, `parse_program()` reads scoped typedef declarations
directly and tracks ordinary names that shadow them.

Supported syntax includes:

- Arithmetic, shifts, comparisons, bitwise and logical operators with C
  precedence and associativity.
- Right-associative assignments and compound assignments, `?:`, and the comma
  operator.
- Unary `+ - ! ~ * &`, prefix/postfix `++ --`, calls, subscripts, and `.` / `->`
  member access.
- Integer, floating-point, character, and string literals, including adjacent
  string literals, as tokenized by MXLex.
- Casts and `sizeof` with scalar types, tagged `struct`/`union`/`enum` types,
  registered typedef names, qualifiers, pointers, and array abstract declarators.

This is expression syntax parsing, without name resolution or type/lvalue
checking. Preprocessing, compound literals, `_Generic`, complex and atomic
type specifiers, and function-pointer declarations remain unsupported. Function
abstract declarators can be represented; their use still needs semantic validation.
Declarations and function bodies are supported through
`parse_program()`, described below.

Try the syntax parser from either build system:

```bash
./build/cmake/ls-c --syntax expressions.c
```

The `parse()` API and `ls-c filename` mode evaluate expressions and emit
intermediate code plus `out.html`. For a file containing declarations and
functions, they load the program and call `main()` when it is defined.
New visitor overloads have throwing defaults so existing visitors remain
source-compatible.

## Functions and floating-point arithmetic

`parse_program()` returns a program AST containing function prototypes,
definitions, and global numeric declarations. Function bodies support local
numeric declarations (including multiple declarators), nested blocks, `return`,
`if`/`else`, `while`, `for`, `break`, `continue`, and expression statements.
Functions support typed parameters and return values, recursion, forward calls,
and separate local scopes. Use `(void)` or `()` for a function without parameters.

Syntax parsing and semantic validation also support `do`/`while` and
`switch`/`case`/`default`, including stacked labels and fallthrough. Try
`ls-c --check-program examples/statements.c`. The validated `Interpreter` executes these statements, and ICode/HTML emit their
control flow. The legacy `Evaluate` visitor retains its original numeric subset.

For example, [examples/functions.c](examples/functions.c) combines a
floating-point average function with a recursive factorial function:

```bash
./build/cmake/ls-c examples/functions.c
# Prints intermediate code and writes out.html
./build/cmake/ls-c --syntax-program examples/functions.c
```

To call a parsed function directly:

```cpp
std::istringstream input("double half(double x) { return x / 2.0; }");
mx::Parser parser(input);
auto program = parser.parse_program();
mx::Evaluate evaluator;
program->accept(evaluator);
evaluator.call("half", {5.0});
std::cout << evaluator.result() << '\n'; // 2.5
```

Keep the program AST alive while using its functions. `clear()` clears the
result stack while preserving variables and registered functions. `result()`
now returns `long double` to expose fractional results; `result_value()` returns
a `NumericValue` variant holding `int64_t`, `double`, or `monostate` for void.

The evaluator retains integer arithmetic for integer operands (`5 / 2 == 2`)
and promotes mixed arithmetic to floating point (`5 / 2.0 == 2.5`). It supports
floating assignments, compound assignments, increments, comparisons, unary
operators, numeric casts, and short-circuit `&&`, `||`, and `?:`. Remainder,
bitwise operators, and shifts require integer operands. Numeric parameters,
returns, and assignments convert to their declared type; float conversions
round through C++ `float`. Integer overflow, division by zero, invalid calls,
and use of uninitialized locals report runtime errors.

This is a numeric C interpreter subset. Integer types use signed 64-bit storage
without C's distinct integer widths or unsigned arithmetic. Floating arithmetic
uses `double`, including `long double` declarations and `L` literals; this is
not a complete implementation of C's type system. Character/string evaluation,
pointer operations, `sizeof` evaluation, arrays, structs, function pointers,
variadic functions, external/library calls, preprocessing, `switch`, `do`/`while`,
and `goto` remain unsupported. Function recursion is limited to 256 frames.
The emitted intermediate code is illustrative and is not a native C backend.

Run the expression and function regression tests with:

```bash
cmake -S . -B build/cmake -DBUILD_TESTING=ON
cmake --build build/cmake
ctest --test-dir build/cmake --output-on-failure
```

Use `ls-c --check-program filename` for name and type validation without
execution or output files. The library API is `mx::SemanticAnalyzer` in
`<MXParser/semantic.hpp>`; see the [semantic API and limits](docs/c-subset.md#semantic-validation).
Validation and `Interpreter` use the documented LP64 model; the legacy `Evaluate`
API retains its numeric subset and permissive behavior.

## Validated C subset

All eight roadmap steps are implemented for the documented single-translation-unit
subset, with execution limits listed below. [examples/subset.c](examples/subset.c) combines structs, enums, arrays,
initializers, pointer parameters, struct returns, and nested control flow:

```bash
./build/cmake/ls-c --check-program examples/subset.c
./build/cmake/ls-c --syntax-program examples/subset.c
```

The first command checks names/types; the second prints C syntax. Neither runs
source code nor writes `out.html`. To execute the same example with the validated
interpreter:

```bash
./build/cmake/ls-c --run-program examples/subset.c
# No output: this example returns 2 without calling lsprintf
```

This mode validates before execution and writes no HTML or intermediate code.
It prints only output requested by the program (such as `lsprintf` calls), with
no automatic `Result:` line. Use `ls-c --print-result filename` to explicitly
inspect the return value when debugging.
See the [exact boundary and API notes](docs/c-subset.md) for the fixed LP64 data
model and exclusions.

| Feature | Parsing | Semantic validation | Interpreter execution |
| --- | --- | --- | --- |
| Scalar declarations, typedefs, prototypes, functions | Yes | Names, scopes, qualifiers, conversions, and calls | Yes, LP64 arithmetic |
| Arithmetic, assignments, casts, calls, `?:`, comma | Yes | Operand and lvalue checks | Yes, LP64 arithmetic |
| Narrow characters and adjacent strings | Yes | Escape decoding and typed literals | Yes |
| Pointers, fixed arrays, subscripts, `sizeof` | Yes | Complete types, constant bounds, pointer conversions | Yes, with object bounds/lifetime checks |
| Structs, enum definitions, `.`, `->` | Yes | Scoped tags, layout, members, enum constants | Yes, including struct assignment/returns |
| Scalar, positional brace, string-array initializers | Yes | Type, shape, extents, and constant requirements | Yes, including omitted-element zero filling |
| Blocks, `if`, `while`, `for`, return and loop jumps | Yes | Conditions and jump contexts | Yes |
| `do`/`while`, `switch`, `case`, `default` | Yes | Conditions, constants, duplicate labels, contexts | Yes, including fallthrough and loop jumps |
| Built-in `lsprintf` | Direct calls without a declaration | Format pointer and scalar/pointer arguments | Formatted application stdout |
| Preprocessing, unions, bit-fields, VLA, function pointers, user-defined variadics, designated initializers, `goto` | Outside subset | Rejected with diagnostics | Unsupported |

CTest checks the final fixture contract, AST structure and printing, source
locations, malformed/EOF input, and visitor compatibility. When `cc`, `gcc`, or
`clang` is available, `subset-c99-comparison` also checks every positive fixture
and the combined example, both original and printed, with
`-std=c99 -pedantic-errors -fsyntax-only`. Set `MXPARSER_C99_COMPILER` at CMake
configuration time to select a compiler; configuration reports when this optional
comparison cannot be registered. The comparison does not link or execute C.

## Shared-library imports

An `.ls-h` import file lists exported C functions using `__import__`:

```c
__import__ int add(int left, int right);
__import__ double scale(double value, double factor);
__import__ int string_length(const char *text);
```

Build the example library with CMake, then import its declarations in the REPL:

```text
$> :import "./build/repl-statements/libnative-module-example.so" "examples/module.ls-h"
$> add(20, 22)
42
$> scale(3.0, 2.5)
7.5
$> string_length("hello")
5
```

Use the path for your build directory. macOS libraries normally end in `.dylib`;
Windows uses `.dll` (the example is `native-module-example.dll`). Paths are relative
to the current working directory; quotes allow spaces. The declaration file is
plain text with one `__import__` prototype per declaration, ending in `;`. Comments
and multiline prototypes are accepted. `.ls-h` is the conventional extension;
the loader does not enforce an extension. In import files, `function()` means
`function(void)`.

From C++, use the same loader before submitting code or loading a program:

```cpp
mx::Interpreter interpreter;
interpreter.import_module("./libnative-module-example.so", "examples/module.ls-h");
auto result = interpreter.submit("add(20, 22)"); // "42"
```

Imports make their prototypes available immediately and survive `load()`. `:reset`
clears them. Missing libraries/symbols, duplicate registrations, and unsupported
signatures report errors without registering any functions from that import.
Library handles stay alive as long as their registered functions.

Supported signatures use numeric arguments/results, `void` results, and non-null
`const char *` input strings. Strings are copied for the duration of the call and
must not be retained by native code. Writable pointers, pointer results, structs,
variadics, and callbacks are rejected. Prototypes must match the library's exported
C ABI exactly; C++ exports need `extern "C"` and Windows exports use the default C
calling convention. Host `long` widths apply at the native boundary, with range
checks when converting interpreter values. Interpreter instruction limits and
Ctrl-C polling apply to interpreted execution; native calls run until they return.
Calls use [libffi's runtime calling interface](https://github.com/libffi/libffi/blob/master/doc/libffi.texi).

The optional [MXVK module](examples/mxvk/README.md) brings windowed and headless
Vulkan rendering to `ls-c` programs, with sprites, text, 3D models, shaders,
frame readback, and optional audio and video features.

### cstd standard library module

`cstd` provides memory allocation, math, character classification and case
conversion, string inspection, PCRE2 regular expressions, numeric conversion,
console and file I/O, and time. Its APIs use the `cstd_` prefix. See the
[standard library reference](StandardLibrary.md) and the
[import declarations](modules/cstd/cstd.ls-h).

Both build systems build `cstd` when native modules are enabled. The installed
`ls-c` goes in `bin`, and `cstd.ls-h` goes in `share/ls-c` by default. Use
`--module cstd` to find the shared library and its declarations in either the
build tree or the installed layout.

```sh
ls-c -e 'cstd_sqrt(81.0)' --module cstd
ls-c --repl --module cstd
```

```text
$> cstd_sqrt(81.0)
9
$> cstd_strtoll("2a", 16)
42
$> cstd_strstr_index("hello", "lo")
3
```

The same options work with `--run-program program.c` and `--print-result program.c`.
Load `cstd` to use the `stdin`, `stdout`, and `stderr` stream handles.
`cstd_fprintf(stderr, "error: %s\n", message)` writes formatted output to
standard error. Use `printf` or `lsprintf` for built-in formatted output.

- String lengths and search positions count bytes. Search functions ending in
  `_index` return a zero-based index or `-1` when the search misses.
- Character predicates return `0` or `1`. Pass a byte value or `-1` for EOF.
  `cstd_abs` returns an unsigned magnitude, including for the smallest `int`.
- Numeric conversions use the host C locale and parse an initial numeric
  prefix. They return zero when no number is found. Integer bases are `0` for
  autodetection or `2` through `36`. An invalid base returns zero. Overflow
  follows the corresponding C conversion function's return-value rules.
- `cstd_fopen(path, mode)` returns an `unsigned long long` handle or `0` on
  failure. Modes are `r`, `w`, or `a`, with optional `b` and `+`.
  Paths are passed to the host C runtime. Close a handle with `cstd_fclose`.
- `cstd_fgetc` returns a byte as an `int`, or `-1` on EOF or error.
  Use `cstd_feof` and `cstd_ferror` to distinguish those conditions.
  `cstd_fseek` uses origins `0` for start, `1` for current position, and `2`
  for end. A successful seek returns `0`. Seek between reading and writing
  on a stream opened with `+`.
- `cstd_fread(buffer, size, count, stream)` and
  `cstd_fwrite(buffer, size, count, stream)` transfer bytes through character
  buffers and return the number of complete elements transferred.
- `cstd_readfile(path)` reads a whole text file into a NUL-terminated string
  that you release with `cstd_free`. Use `cstd_writefile(path, "w", text)` to
  write a string or pass `"a"` to append it.
- `cstd_time()` returns epoch seconds. `cstd_clock_seconds()` returns the
  host C runtime's clock reading in seconds. Both return `-1` if unavailable.

The optional [SDL3 graphics demo](examples/graphics/README.md) provides a window,
persistent drawing canvas, colored points/rectangles, images, text, and simple
keyboard/mouse/quit events through `graphics.ls-h`. Build it with
`-DWITH_SDL3_DEMO=ON`.

Pass a comma-separated list of module names or shared-library paths to
`--module` or `-m`. This works with file execution, `--eval`, and the REPL.

```sh
ls-c --module cstd,graphics --run-program program.c
ls-c -m cstd,graphics --repl
```

For a bare module name, `ls-c` looks beside the executable, in its installed
library directory, and in the current working directory. It looks for a matching
`.ls-h` header beside the library and in the installed `share/ls-c` directory.
For example, `graphics` finds `libls-graphics.so` and `graphics.ls-h` on Linux.
Use `--imports` to override header discovery. Supply one comma-separated entry
per module and leave any entry empty to use automatic lookup for that module.

The playable [Tetris example](examples/graphics/tetris.md) is written entirely in
ls-C and uses this module. Build with `-DWITH_SDL3_DEMO=ON`, then run the
`run-tetris` target for colored blocks, keyboard controls, line clears, hold/next
previews, pause, and restart. The target uses `--instructions 0` for unlimited
gameplay; the default interpreter budget stays at 20,000,000 operations.

[Columns](examples/graphics/columns.md) adds falling three-gem columns, color
cycling, horizontal/vertical/diagonal matches, and cascading clears. The
`run-columns` target builds and launches it with no demo timeout.

## Validated execution

`mx::Interpreter` in `<MXParser/interpreter.hpp>` validates and loads a program,
then calls its functions. Keep the AST alive while using it:

```cpp
std::istringstream input("unsigned int bump(unsigned int n) { return n + 1u; }");
mx::Parser parser(input);
auto program = parser.parse_program();
mx::Interpreter interpreter;
interpreter.load(*program);
auto result = interpreter.call("bump", {std::uint64_t{4294967295}});
std::cout << std::get<std::uint64_t>(result) << '\n'; // 0
```

`ExecutionValue` holds void (`monostate`), `int64_t`, `uint64_t`, or `double`.
Calls between C functions also pass and return pointers and structs; the public
C++ call boundary exchanges scalars. Use a C wrapper to expose a scalar result
from an object-valued function. Globals persist between calls. A successful
`load()` replaces the program; a failed load preserves the previous one.

The interpreter implements the fixed LP64 model, integer promotions, unsigned
wrapping, signed overflow checks, scalar conversions, and binary32 rounding for
`float`. `double` and `long double` both use binary64. It supports scoped objects,
arrays, strings, pointer references/arithmetic, positional initialization, struct
copies/parameters/returns, member access, unevaluated `sizeof`, and every parsed
control-flow statement. Compound assignments evaluate their target once.

Runtime checks report uninitialized reads, null/expired/one-past access, const
writes, invalid shifts, arithmetic overflow, and unresolved external objects or
functions. Pointer arithmetic stays within its originating array (including the
one-past address). This is typed object storage, not a byte-addressable host
process: incompatible representation casts and character-byte aliasing into
other object types, and casts that recover enclosing objects from member bounds,
are unsupported. Load `cstd` for interpreter heap allocation, or register C++
callbacks for external functions as described below. `lsprintf` is built in.
No complete undefined-behavior or
unsequenced-access detection is promised.

`ExecutionLimits` defaults to one million instructions per call/load, 256 call
frames, and one MiB per object. Interpreter failures throw `ExecutionException`
with source locations; validation failures throw `SemanticException`. Failed calls
clean up frames/scopes while retaining completed global writes.

`execution` tests runtime behavior and errors. When a system C compiler is
available, `execution-c99-comparison` builds and runs matching scalar-result
programs against the interpreter on an LP64 host. Fixed-model `sizeof(long double)`
and full-width public unsigned results have separate unit checks because host
storage/result conventions differ. Generated binaries and C files stay in the
build tree. Legacy expression mode and `Evaluate` retain their previous behavior;
ICode/HTML remain illustrative numeric output with explicit object-operation
errors, rather than a backend for the interpreter.

## Calling C++ functions from interpreted C

Register a C++ function by name and declare its C prototype in the interpreted
program. Registration works before or after `load()` and persists across loads.
It also works with interactive `submit()`:

```cpp
#include <MXParser/interpreter.hpp>

int add(int left, int right) { return left + right; }

mx::Interpreter interpreter;
interpreter.register_function("add", &add);
interpreter.submit("int add(int left, int right);");
auto result = interpreter.submit("add(2, 3)"); // optional string containing "5"
```

The function-pointer adapter accepts C++ arithmetic parameters, `std::string`
(including `const std::string &`), and `mx::NativeObject` views. It returns a
number or `void`. Choose C++ numeric types that match the declared C prototype;
out-of-range argument conversions throw. C strings become copied C++ strings.
Raw host pointers and mutable C++ reference parameters are not supported.

For capturing lambdas or custom argument handling, register a callback that
receives `const std::vector<mx::NativeObject> &` and returns `mx::ExecutionValue`:

```cpp
int calls = 0;
interpreter.register_function("update", [&](const std::vector<mx::NativeObject> &args)
    -> mx::ExecutionValue {
    ++calls;
    auto record = args.at(0).dereference();
    record.member("total").set(std::int64_t{42});
    record.member("samples").at(1).set(3.5);
    return std::monostate{}; // void
});
interpreter.submit(R"(
    struct Record { int total; double samples[2]; };
    void update(struct Record *record);
    struct Record record={0,{1.0,2.0}};
)");
interpreter.submit("update(&record);");
auto total = interpreter.submit("record.total"); // "42"
```

`NativeObject` provides `type()`, `value()` (the scalar variant), `as<T>()`,
`set(value)`, `dereference()`, `at(index)`, `member(name)`, and `string()`.
Use `dereference().member(name)` for a pointer to a struct, and `at(index)`
for pointers or fixed arrays. String reads require a terminated character
array/pointer and respect the output-byte limit.

Arguments follow C value semantics: writing a scalar or struct parameter changes
the callback's private copy; writing through a pointer changes the original
interpreter object. Bounds, object lifetime, initialization, and const checks
remain active. Handles, including member and element views, expire when the
callback returns or throws; keeping them for later access reports an error.
They never expose host addresses.

Callbacks return signed/unsigned 64-bit integers, `double`, or `monostate` for
void; values convert to the declared C return type. Struct and pointer return
types are currently unsupported. Functions need explicit prototypes, including
`(void)` for no parameters. Registrations using reserved names (`lsprintf` or
`printf`), duplicate names, or names defined in C are rejected.
Exceptions become `ExecutionException` at the
C call site. Callbacks must not reenter the same interpreter; captured host
objects must stay alive while registered. Register only callbacks you intend
interpreted programs to invoke; host code runs outside interpreter instruction
limits.

See [examples/native.cpp](examples/native.cpp) for a complete embedding example;
build and run the `native-example` target with CMake.

## Built-in formatted output

`printf` and its alias `lsprintf` write formatted output to standard output.
Both return the number of bytes written, or a negative value on an output
failure. The validated interpreter provides them without a header or prototype.

```c
int main(void) {
    lsprintf("Hello, %s! count=%d, average=%.2f\n", "world", 3, 2.5);
    return 0;
}
```

```bash
./build/ls-c --run-program examples/lsprintf.c
```

Supported conversions are `%d`, `%i`, `%u`, `%o`, `%x`, `%X`, `%f`, `%F`, `%e`,
`%E`, `%g`, `%G`, `%a`, `%A`, `%c`, `%s`, `%p`, `%n`, and `%%`, with standard
flags, width/precision (including `*`), and applicable `hh`, `h`, `l`, `ll`, `j`,
`z`, `t`, and `L` modifiers. Arguments receive C default promotions. `%n` stores
its byte count through a correctly typed writable integer pointer. `%p` prints
an interpreter virtual address rather than a host-process address.

The format can be a string literal or a runtime character array/pointer. Missing
arguments, incompatible argument types, invalid strings/pointers, and unsupported
formats report execution errors. Wide `%lc`/`%ls`, POSIX positional arguments,
and nonstandard format extensions are outside this subset. The
`ExecutionLimits::output_bytes` budget defaults to one MiB per call and bounds
format/string scanning, field sizes, and generated output. Both names are reserved
for built-in functions. Ordinary local objects may shadow them under normal name
lookup. Formatted output is available through `Interpreter` and `--run-program`.

## Roadmap: basic C language subset

All steps below are implemented within their documented limits. The validated
`Interpreter` and the original numeric `Evaluate` API are both available.

The first target is a documented subset of C99 syntax for a single translation
unit: scalar types, typedefs, pointers, fixed-size arrays, simple structs and
enums, declarations, functions with prototypes, and structured control flow.
Source input must be free of preprocessing directives; a preprocessor, standard
library, linker, and native code backend are outside this milestone. Also defer
unions, bit-fields, variable-length arrays, function pointers, variadic functions,
compound literals, designated initializers, and `goto`/labels. This target does
not claim full C99 conformance.

Parsing, semantic validation, and execution are separate capabilities. The parser
produces the chosen subset's AST; the independent semantic pass checks names and
types. `Interpreter` executes validated programs; `Evaluate` remains the legacy
numeric subset described above.

1. **Define the grammar and acceptance cases.**
   Status: complete. See the [subset contract and support matrix](docs/c-subset.md)
   and [acceptance fixture manifest](tests/subset/manifest.tsv). The CTest
   `subset-fixtures` suite enforces final parsing and semantic expectations for
   every fixture, including named exclusion diagnostics.

   - Write a compact grammar and feature matrix covering the target above,
     current support, planned additions, and explicit exclusions. Specify the
     accepted storage classes, qualifiers, initializer forms, and declarator
     restrictions so that "basic C" has a testable boundary.
   - Preserve the existing expression and function tests as the baseline. Add
     small valid and invalid source fixtures for each upcoming milestone.
   - Done when every target feature has an acceptance example and unsupported
     constructs have an expected diagnostic, with no implied runtime support.

2. **Introduce structured types and source locations.**
   Status: complete. Parsed types now use the shared model in
   [MXParser/type.hpp](MXParser/type.hpp). AST nodes and parser exceptions carry
   source locations with token lines and columns; see [the API notes](docs/c-subset.md#structured-types-and-source-locations).
   CTest covers type structure, lexer coverage, and diagnostic locations.

   - Replace type strings as the internal representation with scalar, qualified,
     pointer, array, function, and tagged types. Keep printable type names for
     AST output and compatibility where needed.
   - Preserve source locations from MXLex on AST nodes and report the offending
     token, line, and expected syntax in parser errors. Check lexer coverage
     for the chosen keywords, literals, and punctuation before extending grammar.
   - Done when existing casts, `sizeof`, declarations, and function signatures
     use the shared type model and malformed input reports useful locations.

3. **Unify declaration and declarator parsing.**
   Status: complete. Declarations, parameters, casts, and `sizeof` now share
   declarator parsing. See the [declaration API notes](docs/c-subset.md#declarations-and-typedef-scopes)
   and [examples/declarations.c](examples/declarations.c). CTest covers type
   binding, scoped typedefs, array parameters, round trips, and excluded forms.

   - Parse declaration specifiers separately from each declarator, including
     pointer qualifiers, fixed-size array suffixes, function prototypes, and
     parenthesized declarators within the chosen subset. Reuse the machinery
     for cast and `sizeof` type names, including abstract declarators.
   - Support scoped `typedef` declarations and ordinary-name shadowing, building
     on `add_type_name()` for expression-only callers. Give each declarator its
     own derived type, so `int *p, count;` declares distinct types.
   - Done when globals, locals, parameters, prototypes, and definitions share
     the same declaration rules; tests distinguish `int *items[4]` from
     `int (*items)[4]` and reject deferred function-pointer declarations clearly.

4. **Add name resolution and semantic validation.**
   Status: complete. Use `mx::SemanticAnalyzer::validate()` or
   `ls-c --check-program filename` to check a translation unit without
   execution. See the [semantic API and limits](docs/c-subset.md#semantic-validation).
   CTest checks the step 1–4 semantic fixtures and the scalar model, scopes,
   qualifiers, calls, returns, and diagnostics.

   - Extend the symbol-table infrastructure with translation-unit, function,
     and block scopes, plus the separate tag namespace. Resolve variables,
     functions, typedef names, and compatible repeated declarations.
   - Check operand types, modifiable lvalues, calls, return values, casts,
     qualifiers, and loop/jump context without executing the AST. Define a
     scalar data model for sizes, signedness, promotions, and conversions.
   - Done when undeclared names, incompatible prototypes, invalid assignments,
     and invalid returns are diagnosed even inside branches that never execute.
     Keep any permissive legacy expression-evaluation behavior explicit.

5. **Complete structured statements.**
   Status: complete for parsing and validation. See the
   [structured-statement notes](docs/c-subset.md#structured-statements) and
   [examples/statements.c](examples/statements.c). CTest covers case conversion,
   label/jump contexts, nesting, round trips, and visitor compatibility.

   - Add `do`/`while`, `switch`, `case`, and `default` AST nodes and parsing.
     Retain existing blocks, empty statements, `if`/`else`, `while`, `for`,
     `return`, `break`, and `continue`.
   - Track loop and switch contexts separately: `break` can leave either, while
     `continue` targets the enclosing loop. Validate integral case constants,
     duplicate cases, and multiple defaults; preserve switch fallthrough.
   - Done when nested loop/switch examples and dangling-`else` cases produce
     the expected ASTs and invalid jump contexts are rejected.

6. **Add basic aggregate declarations and initialization.**
   Status: complete for parsing and validation. See the
   [aggregate notes](docs/c-subset.md#aggregates-and-initialization) and
   [examples/aggregates.c](examples/aggregates.c). CTest covers struct layout and
   member access, enum constants, array bounds, initializer shape, and round trips.
   Aggregate execution is available through step 8's validated `Interpreter`.

   - Parse simple struct and enum definitions, tagged forward declarations,
     fixed-size arrays, scalar initializers, positional brace initializers,
     and character-array string initializers. Decode character/string escapes
     and evaluate the integer constant expressions needed for enums and bounds.
   - Resolve member access and validate array bounds, initializer shape, complete
     types, and illegal recursive objects; allow self-references through pointers.
   - Done when a small program can declare an array of structs, access its
     members, and use enum constants, with invalid layouts and initializers
     covered by rejection tests. Execution can still be unsupported.

7. **Validate and publish the parser subset.**
   Status: complete. See the [published matrix](#validated-c-subset),
   [combined example](examples/subset.c), and [verification notes](docs/c-subset.md#publication-and-verification).
   CTest audits every AST kind, accepted fixture round trips, malformed/EOF
   diagnostics, explicit visitor errors, and optional system C99 comparisons.

   - Extend AST printing and visitor interfaces for every new node. Each visitor
     must either handle the node or report an explicit unsupported operation.
   - Add end-to-end syntax examples combining declarations, functions, arrays,
     structs, and control flow. Check AST structure, parse/print/parse stability,
     malformed input, and unexpected end-of-file errors through CTest.
   - Compare acceptance of supported fixtures with a system C compiler in C99
     syntax-only mode; exclude extensions and undefined behavior from fixtures.
     Update the README feature matrix and examples to match verified support.
   - Done when all target grammar features and semantic checks pass their
     acceptance cases, existing regressions pass, and exclusions fail clearly.

8. **Optionally expand execution after the parser milestone.**
   Status: complete for the validated interpreter. See [execution support](#validated-execution)
   and [runtime details](docs/c-subset.md#validated-execution). Object operations
   execute in `Interpreter`; illustrative ICode/HTML support numeric do/switch
   control flow and explicitly reject unsupported object operations.

   - Align scalar evaluation with the documented data model, then implement
     object storage, lvalue references, pointers, arrays, strings, aggregate
     initialization, member access, and `sizeof`. Add execution for the new
     control-flow nodes and update intermediate-code visitors accordingly.
   - Verify numeric conversions, object lifetime, short-circuit behavior,
     fallthrough, and loop jumps with runtime tests. Compare defined results
     against compiled C examples and document interpreter limits.
   - Done when the support matrix identifies exactly which parsed constructs
     can execute and every remaining execution gap produces a clear error.
