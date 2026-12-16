# ls-C standard library

`cstd` provides memory allocation, math, character classification, string inspection, regular expressions, numeric conversion, console and file I/O, and time. The `cstd_` prefix is part of each function name.

## Load the module

Install the 8-bit PCRE2 development library (10.30 or newer), then build from the repository root with native imports enabled. `--module cstd`
finds the shared library and [its import declarations](modules/cstd/cstd.ls-h)
automatically, including when you run the installed `ls-c` from another directory.

```sh
cmake -S . -B build/cmake -DWITH_NATIVE_MODULES=ON
cmake --build build/cmake --target ls-c cstd

./build/cmake/ls-c -e 'cstd_sqrt(81.0)' --module cstd
./build/cmake/ls-c --repl --module cstd
```

The library is `libcstd.so` on Linux, `libcstd.dylib` on macOS, and `cstd.dll` on Windows. With a multi-configuration generator such as Visual Studio, look for both the executable and library in the selected configuration directory, such as `build/cmake/Release`.

For a saved program, replace `--repl` with `--run-program example.c`. Use `--print-result example.c` to also display the value returned by `main`. You can pass an explicit library path with `--module` or override the declarations with `--imports`. Formatted output uses ls-C's built-in [`lsprintf`](LANGUAGE.md#built-in-formatted-output).

## Fixed-width integers

Loading `cstd` makes these signed and unsigned integer aliases available.

| Width | Signed | Unsigned |
| --- | --- | --- |
| 8 bits | `int8_t` (`signed char`) | `uint8_t` (`unsigned char`) |
| 16 bits | `int16_t` (`short`) | `uint16_t` (`unsigned short`) |
| 32 bits | `int32_t` (`int`) | `uint32_t` (`unsigned int`) |
| 64 bits | `int64_t` (`long long`) | `uint64_t` (`unsigned long long`) |

```sh
ls-c -m cstd -e '{ uint64_t bytes = cstd_strlen("hello"); printf("%llu\n", bytes); }'
```

## Memory allocation

`--module cstd` makes these functions available to ls-C.

```c
__import__ void *cstd_malloc(unsigned long bytes);
__import__ void *cstd_calloc(unsigned long count, unsigned long bytes);
__import__ void cstd_free(void *pointer);
```

| Function | What it does |
| --- | --- |
| `cstd_malloc(bytes)` | Allocates an uninitialized block. Write each object before reading it. |
| `cstd_calloc(count, bytes)` | Allocates a block for `count` elements of `bytes` bytes each. Untouched numbers read as zero and untouched pointers read as null. |
| `cstd_free(pointer)` | Releases the block identified by its starting pointer. Passing `0` has no effect. |

Use `sizeof` to compute the space needed for your type. Both allocators return
an aligned `void *` that you can assign to a typed object pointer. They return
a null pointer for a zero-size request, an overflow, a size above the
interpreter's per-object limit (1 MiB by default), or an allocation failure.

Allocated blocks survive the function that created them. Free each block when
you finish using it. The interpreter reports errors for accessing freed memory,
freeing a block twice, or freeing a non-heap or interior pointer. The usual
ls-C bounds, alignment, and typed-access rules apply to allocated objects.

```c
int main(void) {
    int *values = cstd_calloc(3, sizeof(int));
    if (!values)
        return 1;

    values[0] = 20;
    values[2] = 22;
    int total = values[0] + values[1] + values[2];
    cstd_free(values);
    return total;
}
```

## Math

The math functions take and return `double` values, except `cstd_abs`. Trigonometric functions use radians. Supply inputs inside each function's domain when you need a finite real result.

| Function | What it does | Example |
| --- | --- | --- |
| `cstd_abs(n)` | Returns the unsigned magnitude of an `int`, including the smallest representable `int`. | `cstd_abs(-12)` → `12` |
| `cstd_fabs(x)` | Returns the absolute value of a floating-point number. | `cstd_fabs(-2.5)` → `2.5` |
| `cstd_fmin(x, y)` | Returns the smaller value. | `cstd_fmin(7.0, 3.0)` → `3` |
| `cstd_fmax(x, y)` | Returns the larger value. | `cstd_fmax(7.0, 3.0)` → `7` |
| `cstd_fmod(x, y)` | Returns the remainder after division by a nonzero `y`, with the sign of `x`. | `cstd_fmod(-7.5, 2.0)` → `-1.5` |
| `cstd_sqrt(x)` | Returns the nonnegative square root of `x` for `x >= 0`. | `cstd_sqrt(81.0)` → `9` |
| `cstd_cbrt(x)` | Returns the real cube root, including for negative inputs. | `cstd_cbrt(-8.0)` → approximately `-2` |
| `cstd_pow(x, y)` | Raises `x` to the power `y`. Use an integer exponent with a negative real base. | `cstd_pow(2.0, 5.0)` → `32` |
| `cstd_hypot(x, y)` | Computes the length of a vector with components `x` and `y`, avoiding unnecessary overflow or underflow from squaring the components. | `cstd_hypot(3.0, 4.0)` → `5` |
| `cstd_exp(x)` | Computes the natural exponential, e raised to `x`. | `cstd_exp(1.0)` → approximately `2.71828` |
| `cstd_log(x)` | Computes the natural logarithm of a positive number. | `cstd_log(1.0)` → `0` |
| `cstd_log10(x)` | Computes the base-10 logarithm of a positive number. | `cstd_log10(1000.0)` → approximately `3` |
| `cstd_log2(x)` | Computes the base-2 logarithm of a positive number. | `cstd_log2(256.0)` → `8` |
| `cstd_sin(x)` | Returns the sine of an angle. | `cstd_sin(0.0)` → `0` |
| `cstd_cos(x)` | Returns the cosine of an angle. | `cstd_cos(0.0)` → `1` |
| `cstd_tan(x)` | Returns the tangent of an angle. Near odd multiples of π/2, the magnitude can become very large. | `cstd_tan(0.0)` → `0` |
| `cstd_asin(x)` | Returns the principal arcsine for inputs from `-1` through `1`. | `cstd_asin(1.0)` → approximately `1.5708` |
| `cstd_acos(x)` | Returns the principal arccosine for inputs from `-1` through `1`. | `cstd_acos(-1.0)` → approximately `3.14159` |
| `cstd_atan(x)` | Returns the principal arctangent of a slope. | `cstd_atan(1.0)` → approximately `0.785398` |
| `cstd_atan2(y, x)` | Returns the angle from the positive x-axis to a vector, using both components to choose the quadrant. | `cstd_atan2(1.0, -1.0)` → approximately `2.35619` |
| `cstd_floor(x)` | Rounds down toward negative infinity. | `cstd_floor(-2.3)` → `-3` |
| `cstd_ceil(x)` | Rounds up toward positive infinity. | `cstd_ceil(-2.3)` → `-2` |
| `cstd_round(x)` | Rounds to the nearest integer value, with halfway cases rounded away from zero. | `cstd_round(-2.5)` → `-3` |
| `cstd_trunc(x)` | Discards the fractional part by rounding toward zero. | `cstd_trunc(-2.9)` → `-2` |

## Character classification and case conversion

Pass an `int` holding a byte value, such as `'A'`, or `-1` for EOF. Predicates return `1` when true and `0` otherwise. Case conversion uses the host C locale and returns a byte value or `-1` for EOF. These functions work one byte at a time.

| Function | What it does | Example |
| --- | --- | --- |
| `cstd_isalnum(c)` | Checks for a letter or decimal digit. | `cstd_isalnum('7')` → `1` |
| `cstd_isalpha(c)` | Checks for a letter. | `cstd_isalpha('Q')` → `1` |
| `cstd_isblank(c)` | Checks for horizontal blank space, such as a space or tab. | `cstd_isblank('\t')` → `1` |
| `cstd_iscntrl(c)` | Checks for a control character. | `cstd_iscntrl('\n')` → `1` |
| `cstd_isdigit(c)` | Checks for a decimal digit from `'0'` to `'9'`. | `cstd_isdigit('A')` → `0` |
| `cstd_isgraph(c)` | Checks for a printable character with a visible mark. | `cstd_isgraph(' ')` → `0` |
| `cstd_islower(c)` | Checks for a lowercase letter. | `cstd_islower('q')` → `1` |
| `cstd_isprint(c)` | Checks for a printable character, including a space. | `cstd_isprint(' ')` → `1` |
| `cstd_ispunct(c)` | Checks for printable punctuation or a symbol, such as `!` or `$`. | `cstd_ispunct('!')` → `1` |
| `cstd_isspace(c)` | Checks for whitespace, including spaces, tabs, and line breaks. | `cstd_isspace('\n')` → `1` |
| `cstd_isupper(c)` | Checks for an uppercase letter. | `cstd_isupper('Q')` → `1` |
| `cstd_isxdigit(c)` | Checks for a hexadecimal digit from `0–9`, `a–f`, or `A–F`. | `cstd_isxdigit('F')` → `1` |
| `cstd_tolower(c)` | Converts an uppercase byte to lowercase when the locale defines a lowercase form. Otherwise returns the input. | `cstd_tolower('Q')` gives the byte value for `'q'`. |
| `cstd_toupper(c)` | Converts a lowercase byte to uppercase when the locale defines an uppercase form. Otherwise returns the input. | `cstd_toupper('q')` gives the byte value for `'Q'`. |

## Strings and numeric conversion

Pass non-null, NUL-terminated strings. Lengths and offsets count bytes, so they may differ from character counts in UTF-8 text. Search functions with the `_index` suffix return a signed, zero-based byte offset or `-1` if there is no match. Comparison functions return a negative value, zero, or a positive value. Check the sign when testing order.

The numeric conversions skip leading whitespace and parse the initial portion of the string that forms a number. An unparseable string produces zero. A return value of zero can also represent valid input. The integer conversions accept bases from `2` through `36`, or `0` for automatic base selection. An invalid base returns zero. Range behavior follows the host C runtime. These wrappers return only the converted value, so validating an entire field requires checking its contents separately.

| Function | What it does | Example |
| --- | --- | --- |
| `cstd_strlen(text)` | Returns the byte length before the terminating NUL. | `cstd_strlen("ls-C")` → `4` |
| `cstd_strcmp(left, right)` | Compares two strings in unsigned byte order. | `cstd_strcmp("abc", "abd") < 0` is true. |
| `cstd_strncmp(left, right, count)` | Compares at most `count` bytes, stopping at a string terminator. | `cstd_strncmp("INFO: ready", "INFO:", 5)` → `0` |
| `cstd_strchr_index(text, c)` | Finds the first occurrence of a byte. Searching for `0` finds the terminating NUL. | `cstd_strchr_index("a/b/c", '/')` → `1` |
| `cstd_strrchr_index(text, c)` | Finds the last occurrence of a byte. Searching for `0` finds the terminating NUL. | `cstd_strrchr_index("a/b/c", '/')` → `3` |
| `cstd_strstr_index(text, needle)` | Finds the first occurrence of a substring. An empty needle matches at offset zero. | `cstd_strstr_index("level=warning", "warning")` → `6` |
| `cstd_strspn(text, accept)` | Counts the leading bytes that all appear in `accept`. | `cstd_strspn("120ms", "0123456789")` → `3` |
| `cstd_strcspn(text, reject)` | Counts the leading bytes before the first byte that appears in `reject`. | `cstd_strcspn("host:8080", ":/")` → `4` |
| `cstd_strtoll(text, base)` | Parses a signed `long long` using the given base. | `cstd_strtoll("-2a", 16)` → `-42` |
| `cstd_strtoull(text, base)` | Parses an `unsigned long long`. Check for a leading minus if the field must reject negative input, since the C conversion accepts a sign. | `cstd_strtoull("101010", 2)` → `42` |
| `cstd_strtod(text)` | Parses a `double` using the host C locale's numeric conventions. | `cstd_strtod("2.5ms")` → `2.5` in the C locale. |

## Regular expressions

Patterns use PCRE2 syntax, including named groups, lookaround, backreferences, and inline options such as `(?i)` for case-insensitive matching. Pass NUL-terminated strings in `text, pattern` order, with no pattern delimiters. Double pattern backslashes inside ls-C string literals, as in `"\\d+"`. [PCRE2 syntax reference](https://www.pcre.org/current/doc/html/pcre2pattern.html)

Matching uses bytes by default. Start a pattern with `(*UTF)` for UTF-8 input and add `(*UCP)` to make classes such as `\w` use Unicode character properties. Offsets and lengths always count bytes. In UTF-8 mode, pass a code point boundary as the starting offset.

### Function signatures

`--module cstd` loads these declarations automatically.

```c
__import__ int cstd_regex_match(const char *text, const char *pattern);
__import__ long long cstd_regex_search(const char *text, const char *pattern);
__import__ long long cstd_regex_capture(const char *text, const char *pattern, long long offset);
__import__ int cstd_regex_group_count(long long handle);
__import__ long long cstd_regex_group_start(long long handle, int group);
__import__ long long cstd_regex_group_length(long long handle, int group);
__import__ int cstd_regex_group_index(long long handle, const char *name);
__import__ int cstd_regex_close(long long handle);
```

| Function | What it returns |
| --- | --- |
| `cstd_regex_match(text, pattern)` | `1` when the pattern matches the entire input, `0` when it misses, or `-1` on error. |
| `cstd_regex_search(text, pattern)` | The zero-based byte offset of the first match, `-1` when it misses, or `-2` on error. |
| `cstd_regex_capture(text, pattern, offset)` | A positive `long long` handle for the first match at or after the given offset, `0` when it misses, or `-1` on error. Use `0` to search from the beginning. |
| `cstd_regex_group_count(handle)` | The number of capture groups declared by the pattern, excluding group `0`, or `-1` for an invalid handle. |
| `cstd_regex_group_start(handle, group)` | The group's zero-based byte offset in the original input. |
| `cstd_regex_group_length(handle, group)` | The group's length in bytes, including `0` for a participating group that matched an empty string. |
| `cstd_regex_group_index(handle, name)` | The number of the first participating group with that name. |
| `cstd_regex_close(handle)` | `0` after freeing a capture handle, or `-1` for an invalid or closed handle. |

Group `0` is the whole match. The group start, length, and index functions return `-1` for an invalid handle or when the requested group is absent from the match. Matching errors include invalid patterns, invalid offsets, and PCRE2 resource limit errors.

To find subsequent non-overlapping matches, pass the previous group `0` start plus its length as the next offset. After an empty match, advance by one byte in byte mode or one code point in UTF-8 mode. Stop if the empty match was at the end of the string. Close each capture handle after reading its groups.

### Examples

```sh
ls-c --module cstd -e 'cstd_regex_match("200", "\\d+")'          # 1
ls-c --module cstd -e 'cstd_regex_search("status=200", "\\d+")'  # 7
```

This program prints the text captured by the named group `code`.

```c
int main(void) {
    const char *text = "status=200";
    long long match = cstd_regex_capture(text, "status=(?<code>\\d+)", 0);
    if (match <= 0)
        return 1;

    int code = cstd_regex_group_index(match, "code");
    long long start = cstd_regex_group_start(match, code);
    long long length = cstd_regex_group_length(match, code);
    cstd_regex_close(match);
    for (long long i = 0; i < length; ++i)
        cstd_putchar(text[start + i]);
    cstd_putchar('\n');
    return 0;
}
```

## Formatted I/O

Load `--module cstd` to use these functions. Pass a handle returned by
`cstd_fopen` or one of the standard stream handles. The built-in names
`printf` and `lsprintf` are aliases and work without loading a module.

| Function | What it does |
| --- | --- |
| `cstd_printf(format, ...)` | Writes formatted output to standard output. |
| `cstd_fprintf(stream, format, ...)` | Writes formatted output to a stream. For example, `cstd_fprintf(stderr, "error %d\n", code)` writes to standard error. |
| `cstd_sprintf(buffer, format, ...)` | Writes formatted output and a terminating NUL to a writable `char` buffer. An undersized buffer raises an execution error. |
| `cstd_snprintf(buffer, capacity, format, ...)` | Writes at most `capacity - 1` bytes plus a terminating NUL. Returns the full length, so a result of `capacity` or more indicates truncation for a nonzero capacity. With zero capacity, you can pass `0` as the buffer to compute the length. |
| `cstd_scanf(format, ...)` | Reads formatted input from standard input and assigns through the supplied pointers. |
| `cstd_fscanf(file, format, ...)` | Reads formatted input from an open file. |
| `cstd_sscanf(text, format, ...)` | Reads formatted input from a NUL-terminated string. |

The output functions support the same conversions, flags, field widths, and
precisions as [`lsprintf`](LANGUAGE.md#built-in-formatted-output). Successful
calls return a byte count excluding the NUL terminator. Stream write failures
return `-1`.

The input functions support `%d`, `%i`, `%u`, `%o`, `%x`, finite floating-point
conversions, `%c`, `%s`, scansets such as `%[a-z]`, `%n`, and `%%`. They accept
field widths and assignment suppression with `*`. Integer length modifiers
include `hh`, `h`, `l`, `ll`, `j`, `z`, and `t`. Use `%f` with `float *`,
`%lf` with `double *`, and `%Lf` with `long double *`. Wide characters,
positional arguments, and reading pointer addresses are unsupported.

Scanning returns the number of assignments made. `%n` stores the number of
input bytes consumed and does not increment this count. A mismatch or an
out-of-range number stops scanning. EOF or an input error before the first
assignment returns `-1`. A scan leaves the first byte beyond a matched field
unread. `%s` and `%[` append a NUL, so use a field width at most one less than
the destination size. `%c` writes exactly its field width, or one byte by
default, without appending a NUL.

```c
int main(void) {
    int id;
    char name[16];
    char message[40];

    if (cstd_sscanf("42 Ada", "%d %15s", &id, name) != 2)
        return 1;
    cstd_snprintf(message, sizeof(message), "%s has ID %d", name, id);
    cstd_printf("%s\n", message);
    return 0;
}
```

## Console

The module exposes the ls-C process streams as read-only `unsigned long long`
handles named `stdin`, `stdout`, and `stderr`. Pass them to file I/O functions just
as you would a handle returned by `cstd_fopen`. Calling `cstd_fclose` on a
standard stream returns `-1` and leaves it open. Read single bytes into an `int`
to distinguish all byte values from the `-1` sentinel.

| Function | What it does | Example |
| --- | --- | --- |
| `cstd_getchar()` | Reads one byte from standard input. Returns `-1` at EOF or on a read error. | `int byte = cstd_getchar();` |
| `cstd_putchar(c)` | Writes one byte to standard output. Returns the written byte value or `-1` on error. | `cstd_putchar('\n');` |
| `cstd_puts(text)` | Writes a string followed by a newline. Returns a nonnegative value on success or `-1` on error. | `cstd_puts("Report complete");` |
| `cstd_flush_stdout()` | Flushes buffered standard output. Returns `0` on success or `-1` on error. | Call `cstd_flush_stdout()` after a prompt before waiting for input. |

### Evaluate ls-C source

`char *cstd_eval(const char *source)` executes source in the current interpreter.
It can read or change program globals and call existing functions, including
functions from loaded modules. New file-scope declarations and function
definitions are available to later submissions. The evaluated source shares
the caller's instruction budget and uses its own local scope.

The returned string contains output from `printf`, `lsprintf`, `cstd_printf`,
`cstd_puts`, `cstd_putchar`, and `cstd_fprintf` to `stdout` or `stderr`.
An expression entered without a trailing semicolon also displays its value.
Diagnostics begin with `Error: `. Successful submissions with no displayable
output return an empty string. A transcript that exceeds the output or object
size limit, or cannot be allocated, returns `0`. Release the result with
`cstd_free`.

```c
char *reply = cstd_eval("cstd_sqrt(81.0)");
if (reply)
    cstd_puts(reply);
cstd_free(reply);
```

## Directories

`cstd_dir_open(path, pattern)` opens a read-only scan and returns a positive
`long long` handle. An empty pattern lists the directory's immediate children.
A nonempty PCRE2 expression searches the filenames of files and folders
recursively, skips inaccessible descendants, and does not descend through
directory symlinks. It returns `0` if the directory cannot be opened and `-1`
if the pattern is invalid. Paths are UTF-8 and relative paths are resolved
against the process working directory.

| Function | Result |
| --- | --- |
| `cstd_dir_next(handle, budget)` | Scans up to `budget` entries and returns the next result's positive index, `0` at the end, `-2` to continue scanning, or `-1` on error. Pass a positive budget. |
| `cstd_dir_type(handle, entry)` | `1` for a regular file, `2` for a directory, `3` for another kind of entry, or `-1` for an invalid handle or index. |
| `cstd_dir_path(handle, entry, buffer, capacity)` | Returns the number of UTF-8 bytes excluding the terminator, or `-1` on error. Use `0` for the scan root, `-1` for its parent, or a positive result index. The path is absolute. With `0` capacity, this only reports the required size. If the string and terminator fit, the function copies them to the buffer. |
| `cstd_dir_close(handle)` | Releases the scan and returns `0`, or returns `-1` for an invalid or closed handle. |

Result indices start at `1` and remain valid until the handle closes.
Entries appear in filesystem traversal order.

## Files

Store a file handle in an `unsigned long long`. A failed open returns zero.

Choose `"r"` to read an existing file, `"w"` to create or truncate a file, and `"a"` to create a file or append writes at its end. Add `b` for binary I/O and `+` to allow both reading and writing. For example, `"rb"` reads raw bytes and `"w+b"` creates or truncates a binary file for reading and writing. On an update stream, seek between reading and writing. Relative paths are resolved from the process's working directory.

| Function | What it does | Example |
| --- | --- | --- |
| `cstd_fopen(path, mode)` | Opens a file and returns its handle or `0` on failure. | `unsigned long long file = cstd_fopen("report.txt", "a");` |
| `cstd_fclose(file)` | Flushes pending output and closes the file. It invalidates the handle and returns `0` on success or `-1` on error. | `if (cstd_fclose(file) < 0) return 1;` |
| `cstd_fgetc(file)` | Reads one byte as an `int`. Returns `-1` at EOF or on error. | `int byte = cstd_fgetc(file);` |
| `cstd_fputc(c, file)` | Writes one byte. Returns the written byte value or `-1` on error. | `cstd_fputc('\n', file);` |
| `cstd_fputs(text, file)` | Writes a string as given. It returns a nonnegative value on success or `-1` on error. | `cstd_fputs("status=ok\n", file);` |
| `cstd_fgets(buffer, capacity, file)` | Reads up to `capacity - 1` bytes into a writable `char` buffer, includes the newline if read, and appends a NUL. Returns the buffer on success or `0` on EOF before any data, a read error, an invalid handle, or a nonpositive capacity. | `cstd_fgets(line, sizeof(line), file);` |
| `cstd_fread(buffer, size, count, file)` | Reads up to `size * count` bytes into a writable character buffer. Returns the number of complete elements read. | `unsigned long n = cstd_fread(buffer, 1, sizeof(buffer), stdin);` |
| `cstd_fwrite(buffer, size, count, file)` | Writes up to `size * count` bytes from a character buffer. Returns the number of complete elements written. | `cstd_fwrite(buffer, 1, n, stdout);` |
| `cstd_fflush(file)` | Flushes pending output for the file. Returns `0` on success or `-1` on error. | `cstd_fflush(file);` |
| `cstd_fseek(file, offset, origin)` | Repositions the file using origin `0` for start, `1` for current position, or `2` for end. Returns `0` on success, which also clears the EOF flag, or `-1` on failure. For text streams, use zero offsets or a position returned by `cstd_ftell` with origin `0`. | `cstd_fseek(file, 0, 0);` |
| `cstd_ftell(file)` | Returns the current position as a `long` or `-1` on error. For binary streams this is a byte offset. For text streams use it as a position to seek back to. | `long saved = cstd_ftell(file);` |
| `cstd_feof(file)` | Returns `1` after a read encounters EOF, `0` if the EOF flag is clear, or `-1` for an invalid handle. | `if (cstd_feof(file) == 1) cstd_puts("End of file");` |
| `cstd_ferror(file)` | Returns `1` if the stream's error flag is set, `0` if it is clear, or `-1` for an invalid handle. | `if (cstd_ferror(file) == 1) cstd_puts("Read failed");` |
| `cstd_remove(path)` | Removes the named file and returns `0` on success or `-1` on failure. | `cstd_remove("report.tmp");` |
| `cstd_rename(old_path, new_path)` | Renames a file and returns `0` on success or `-1` on failure. Behavior when the destination exists depends on the host. | `cstd_rename("draft.txt", "final.txt");` |

Block I/O supports `char`, `signed char`, and `unsigned char` buffers, including
heap memory used as a byte buffer. Embedded NUL bytes are transferred, and
`cstd_fread` adds no terminator. The buffer must cover the full requested range.
Either function returns zero for a zero size, a zero count, or an invalid
handle. A short read may fill part of the last element. Use `cstd_feof` and
`cstd_ferror` to check why a read stopped.

### Whole-file text I/O

`cstd_readfile(path)` opens a file in text mode, reads it into a new
NUL-terminated `char *`, and closes the file. It returns `0` if the file could
not be read or the result exceeds the interpreter's object size limit,
including the terminator. An empty file returns an empty string. Release the
result with `cstd_free`.

`cstd_writefile(path, mode, text)` writes a NUL-terminated string and closes
the file. It returns `0` on success or `-1` on an invalid mode, open failure,
write failure, or close failure. Use `"w"` to replace the file or `"a"` to
append. The usual `b` and `+` modifiers are accepted for these modes.

```c
int main(void) {
    char *text = cstd_readfile("input.txt");
    if (!text)
        return 1;
    int status = cstd_writefile("output.txt", "w", text);
    cstd_free(text);
    return status != 0;
}
```

## Time

| Function | What it does | Example |
| --- | --- | --- |
| `cstd_time()` | Returns wall-clock time as a `long long` count of seconds since the Unix epoch, or `-1` if unavailable. Use it to timestamp events. | `long long timestamp = cstd_time();` |
| `cstd_clock_seconds()` | Returns the host C runtime's `clock()` reading as a `double` in seconds, or `-1.0` if unavailable. Compare two successful readings from the same process to measure the change in that runtime's clock. Its meaning and resolution depend on the platform. | `double start = cstd_clock_seconds();` |

## Real-world examples

### Calculate the distance and heading between two points

`cstd_hypot` computes the distance from the coordinate differences. `cstd_atan2` uses both differences to produce a heading measured counterclockwise from the positive x-axis. This prints `Distance 5.00 m, heading 53.1 degrees`.

```c
int main(void) {
    double dx = 13.0 - 10.0;
    double dy = 24.0 - 20.0;
    double distance = cstd_hypot(dx, dy);
    double heading = cstd_atan2(dy, dx) * 180.0 / cstd_acos(-1.0);
    lsprintf("Distance %.2f m, heading %.1f degrees\n", distance, heading);
    return 0;
}
```

### Validate a timeout setting with units

This accepts a setting such as `timeout=250ms`. It checks the key, requires one to six decimal digits, and checks the suffix before converting. A field such as `timeout=250oops` is rejected even though the numeric conversion alone would read `250`.

```c
int main(void) {
    const char *setting = "timeout=250ms";
    if (cstd_strncmp(setting, "timeout=", 8) != 0) {
        cstd_puts("Expected a timeout setting");
        return 1;
    }

    const char *value = setting + 8;
    unsigned long long digits = cstd_strspn(value, "0123456789");
    if (digits == 0 || digits > 6 || cstd_strcmp(value + digits, "ms") != 0) {
        cstd_puts("Expected up to six digits followed by ms");
        return 2;
    }

    unsigned long long milliseconds = cstd_strtoull(value, 10);
    lsprintf("Timeout set to %llu ms\n", milliseconds);
    return 0;
}
```

### Append a log entry and read the log back

This appends a line to `cstd-demo.log` in the current directory, checks that the write and close succeeded, then copies the log to standard output. Run it again to see the history accumulate.

```c
int main(void) {
    unsigned long long log = cstd_fopen("cstd-demo.log", "a");
    if (log == 0) {
        cstd_puts("Could not open the log for writing");
        return 1;
    }

    int written = cstd_fputs("Inventory check completed\n", log);
    int closed = cstd_fclose(log);
    if (written < 0 || closed < 0) {
        cstd_puts("Could not save the log entry");
        return 2;
    }

    log = cstd_fopen("cstd-demo.log", "r");
    if (log == 0) {
        cstd_puts("Could not reopen the log");
        return 3;
    }

    int byte = cstd_fgetc(log);
    while (byte != -1) {
        if (cstd_putchar(byte) < 0) {
            cstd_fclose(log);
            return 4;
        }
        byte = cstd_fgetc(log);
    }
    int read_error = cstd_ferror(log);
    closed = cstd_fclose(log);
    if (read_error != 0 || closed < 0 || cstd_flush_stdout() < 0)
        return 5;
    return 0;
}
```
