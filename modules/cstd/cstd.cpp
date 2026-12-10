#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string_view>

#ifdef _WIN32
#define CSTD_API extern "C" __declspec(dllexport)
#else
#define CSTD_API extern "C" __attribute__((visibility("default")))
#endif

namespace {
    // Zero is reserved for failed opens. Closed handles are never reused.
    using Handle = unsigned long long;
    struct CloseFile {
        void operator()(std::FILE *file) const { std::fclose(file); }
    };
    using File = std::unique_ptr<std::FILE, CloseFile>;

    std::mutex files_mutex;
    std::map<Handle, File> files;
    Handle next_handle = 1;

    template <typename Operation>
    auto with_file(Handle handle, Operation operation) {
        const std::lock_guard lock(files_mutex);
        auto file = files.find(handle);
        return file == files.end() ? -1 : operation(file->second.get());
    }

    int ctype_input(int c) { return c == -1 ? EOF : static_cast<unsigned char>(c); }
    int character_result(int c) { return c == EOF ? -1 : c; }
    int status_result(int status) { return status == 0 ? 0 : -1; }
    bool valid_base(int base) { return base == 0 || (base >= 2 && base <= 36); }

    bool valid_mode(std::string_view mode) {
        return !mode.empty() && std::string_view("rwa").find(mode.front()) != std::string_view::npos &&
               (mode.size() == 1 || mode.substr(1) == "b" || mode.substr(1) == "+" ||
                mode.substr(1) == "b+" || mode.substr(1) == "+b");
    }
} // namespace

CSTD_API unsigned int cstd_abs(int n) {
    auto magnitude = static_cast<unsigned int>(n);
    return n < 0 ? 0u - magnitude : magnitude;
}

CSTD_API double cstd_fabs(double x) { return std::fabs(x); }
CSTD_API double cstd_fmin(double x, double y) { return std::fmin(x, y); }
CSTD_API double cstd_fmax(double x, double y) { return std::fmax(x, y); }
CSTD_API double cstd_fmod(double x, double y) { return std::fmod(x, y); }
CSTD_API double cstd_sqrt(double x) { return std::sqrt(x); }
CSTD_API double cstd_cbrt(double x) { return std::cbrt(x); }
CSTD_API double cstd_pow(double x, double y) { return std::pow(x, y); }
CSTD_API double cstd_hypot(double x, double y) { return std::hypot(x, y); }
CSTD_API double cstd_exp(double x) { return std::exp(x); }
CSTD_API double cstd_log(double x) { return std::log(x); }
CSTD_API double cstd_log10(double x) { return std::log10(x); }
CSTD_API double cstd_log2(double x) { return std::log2(x); }
CSTD_API double cstd_sin(double x) { return std::sin(x); }
CSTD_API double cstd_cos(double x) { return std::cos(x); }
CSTD_API double cstd_tan(double x) { return std::tan(x); }
CSTD_API double cstd_asin(double x) { return std::asin(x); }
CSTD_API double cstd_acos(double x) { return std::acos(x); }
CSTD_API double cstd_atan(double x) { return std::atan(x); }
CSTD_API double cstd_atan2(double y, double x) { return std::atan2(y, x); }
CSTD_API double cstd_floor(double x) { return std::floor(x); }
CSTD_API double cstd_ceil(double x) { return std::ceil(x); }
CSTD_API double cstd_round(double x) { return std::round(x); }
CSTD_API double cstd_trunc(double x) { return std::trunc(x); }

CSTD_API int cstd_isalnum(int c) { return std::isalnum(ctype_input(c)) != 0; }
CSTD_API int cstd_isalpha(int c) { return std::isalpha(ctype_input(c)) != 0; }
CSTD_API int cstd_isblank(int c) { return std::isblank(ctype_input(c)) != 0; }
CSTD_API int cstd_iscntrl(int c) { return std::iscntrl(ctype_input(c)) != 0; }
CSTD_API int cstd_isdigit(int c) { return std::isdigit(ctype_input(c)) != 0; }
CSTD_API int cstd_isgraph(int c) { return std::isgraph(ctype_input(c)) != 0; }
CSTD_API int cstd_islower(int c) { return std::islower(ctype_input(c)) != 0; }
CSTD_API int cstd_isprint(int c) { return std::isprint(ctype_input(c)) != 0; }
CSTD_API int cstd_ispunct(int c) { return std::ispunct(ctype_input(c)) != 0; }
CSTD_API int cstd_isspace(int c) { return std::isspace(ctype_input(c)) != 0; }
CSTD_API int cstd_isupper(int c) { return std::isupper(ctype_input(c)) != 0; }
CSTD_API int cstd_isxdigit(int c) { return std::isxdigit(ctype_input(c)) != 0; }
CSTD_API int cstd_tolower(int c) { return character_result(std::tolower(ctype_input(c))); }
CSTD_API int cstd_toupper(int c) { return character_result(std::toupper(ctype_input(c))); }

CSTD_API unsigned long long cstd_strlen(const char *text) { return std::strlen(text); }
CSTD_API int cstd_strcmp(const char *left, const char *right) { return std::strcmp(left, right); }
CSTD_API int cstd_strncmp(const char *left, const char *right, unsigned long long count) {
    // A comparison past both terminators has the same result as strcmp.
    if (count > std::numeric_limits<std::size_t>::max())
        return std::strcmp(left, right);
    return std::strncmp(left, right, static_cast<std::size_t>(count));
}

CSTD_API long long cstd_strchr_index(const char *text, int c) {
    const auto *match = std::strchr(text, c);
    return match ? match - text : -1;
}

CSTD_API long long cstd_strrchr_index(const char *text, int c) {
    const auto *match = std::strrchr(text, c);
    return match ? match - text : -1;
}

CSTD_API long long cstd_strstr_index(const char *text, const char *needle) {
    const auto *match = std::strstr(text, needle);
    return match ? match - text : -1;
}

CSTD_API unsigned long long cstd_strspn(const char *text, const char *accept) { return std::strspn(text, accept); }
CSTD_API unsigned long long cstd_strcspn(const char *text, const char *reject) { return std::strcspn(text, reject); }

CSTD_API long long cstd_strtoll(const char *text, int base) {
    return valid_base(base) ? std::strtoll(text, nullptr, base) : 0;
}

CSTD_API unsigned long long cstd_strtoull(const char *text, int base) {
    return valid_base(base) ? std::strtoull(text, nullptr, base) : 0;
}

CSTD_API double cstd_strtod(const char *text) { return std::strtod(text, nullptr); }

CSTD_API int cstd_getchar(void) { return character_result(std::getchar()); }
CSTD_API int cstd_putchar(int c) { return character_result(std::putchar(c)); }
CSTD_API int cstd_puts(const char *text) { return character_result(std::puts(text)); }
CSTD_API int cstd_flush_stdout(void) { return status_result(std::fflush(stdout)); }

CSTD_API Handle cstd_fopen(const char *path, const char *mode) {
    if (!valid_mode(mode))
        return 0;

    const std::lock_guard lock(files_mutex);
    if (next_handle == 0)
        return 0;

    // Allocate handle storage before fopen so failure cannot truncate the path.
    try {
        auto entry = files.try_emplace(next_handle).first;
        entry->second.reset(std::fopen(path, mode));
        if (entry->second)
            return next_handle++;
        files.erase(entry);
    } catch (const std::bad_alloc &) {
        return 0;
    }
    return 0;
}

CSTD_API int cstd_fclose(Handle handle) {
    const std::lock_guard lock(files_mutex);
    auto file = files.find(handle);
    if (file == files.end())
        return -1;
    int status = std::fclose(file->second.release());
    files.erase(file);
    return status_result(status);
}

CSTD_API int cstd_fgetc(Handle handle) {
    return with_file(handle, [](std::FILE *file) { return character_result(std::fgetc(file)); });
}

CSTD_API int cstd_fputc(int c, Handle handle) {
    return with_file(handle, [c](std::FILE *file) { return character_result(std::fputc(c, file)); });
}

CSTD_API int cstd_fputs(const char *text, Handle handle) {
    return with_file(handle, [text](std::FILE *file) { return character_result(std::fputs(text, file)); });
}

CSTD_API int cstd_fseek(Handle handle, long offset, int origin) {
    static constexpr int origins[] = {SEEK_SET, SEEK_CUR, SEEK_END};
    if (origin < 0 || origin > 2)
        return -1;
    return with_file(handle, [offset, origin](std::FILE *file) {
        return status_result(std::fseek(file, offset, origins[origin]));
    });
}

CSTD_API long cstd_ftell(Handle handle) {
    return with_file(handle, [](std::FILE *file) { return std::ftell(file); });
}

CSTD_API int cstd_feof(Handle handle) {
    return with_file(handle, [](std::FILE *file) -> int { return std::feof(file) != 0; });
}

CSTD_API int cstd_ferror(Handle handle) {
    return with_file(handle, [](std::FILE *file) -> int { return std::ferror(file) != 0; });
}

CSTD_API int cstd_remove(const char *path) { return status_result(std::remove(path)); }
CSTD_API int cstd_rename(const char *old_path, const char *new_path) { return status_result(std::rename(old_path, new_path)); }

CSTD_API long long cstd_time(void) { return static_cast<long long>(std::time(nullptr)); }

CSTD_API double cstd_clock_seconds(void) {
    const auto ticks = std::clock();
    return ticks == static_cast<std::clock_t>(-1) ? -1.0 : static_cast<double>(ticks) / CLOCKS_PER_SEC;
}
