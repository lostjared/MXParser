#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string_view>
#include <utility>
#include <vector>
#include "stream.hpp"
#include "../../source/native_path.hpp"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

#ifdef _MSC_VER
#include <share.h>
#endif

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
        switch (handle) {
        case mx::cstd_stdin_handle:
            return operation(stdin);
        case mx::cstd_stdout_handle:
            return operation(stdout);
        case mx::cstd_stderr_handle:
            return operation(stderr);
        }
        auto file = files.find(handle);
        return file == files.end() ? -1 : operation(file->second.get());
    }

    using RegexCode = std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)>;
    using RegexData = std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)>;

    namespace fs = std::filesystem;

    struct DirectoryEntry {
        std::u8string path;
        int type;
    };

    struct DirectoryScan {
        fs::path root;
        fs::directory_iterator children;
        fs::recursive_directory_iterator descendants;
        RegexCode pattern{nullptr, pcre2_code_free};
        RegexData match_data{nullptr, pcre2_match_data_free};
        std::vector<DirectoryEntry> entries;
        bool failed = false;

        template <typename Iterator>
        int next(Iterator &it, int budget) {
            while (budget-- > 0) {
                if (failed)
                    return -1;
                if (it == Iterator{})
                    return 0;
                const auto entry = *it;
                std::error_code error;
                it.increment(error);
                failed = bool(error);

                if (pattern) {
                    const auto name = entry.path().filename().u8string();
                    const auto matched = pcre2_match(pattern.get(), reinterpret_cast<PCRE2_SPTR>(name.data()),
                                                     name.size(), 0, 0, match_data.get(), nullptr);
                    if (matched == PCRE2_ERROR_NOMATCH)
                        continue;
                    if (matched < 0) {
                        failed = true;
                        return -1;
                    }
                }
                error.clear();
                const auto type = entry.status(error).type();
                if (entries.size() == static_cast<std::size_t>(std::numeric_limits<int>::max())) {
                    failed = true;
                    return -1;
                }
                entries.push_back({entry.path().generic_u8string(),
                                   type == fs::file_type::directory ? 2 : (type == fs::file_type::regular ? 1 : 3)});
                return static_cast<int>(entries.size());
            }
            return -2;
        }
    };

    std::mutex directories_mutex;
    std::map<Handle, DirectoryScan> directories;
    Handle next_directory = 1;

    struct RegexMatch {
        RegexCode code{nullptr, pcre2_code_free};
        RegexData data{nullptr, pcre2_match_data_free};
        int result = PCRE2_ERROR_NULL;
    };

    RegexMatch regex_match(const char *text, const char *pattern, long long offset, std::uint32_t options) {
        RegexMatch match;
        if (!text || !pattern || !std::in_range<PCRE2_SIZE>(offset))
            return match;

        const auto size = std::strlen(text);
        if (!std::in_range<long long>(size) || static_cast<PCRE2_SIZE>(offset) > size)
            return match;

        int error;
        PCRE2_SIZE error_offset;
        match.code.reset(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern), PCRE2_ZERO_TERMINATED,
                                      0, &error, &error_offset, nullptr));
        if (!match.code)
            return match;
        match.data.reset(pcre2_match_data_create_from_pattern(match.code.get(), nullptr));
        if (!match.data)
            return match;

        match.result = pcre2_match(match.code.get(), reinterpret_cast<PCRE2_SPTR>(text), size,
                                   static_cast<PCRE2_SIZE>(offset), options, match.data.get(), nullptr);
        return match;
    }

    struct RegexCapture {
        RegexCode code;
        std::vector<PCRE2_SIZE> offsets;
        int group_count;

        const PCRE2_SIZE *group_offsets(int group) const {
            if (group < 0 || static_cast<std::size_t>(group) >= offsets.size() / 2)
                return nullptr;
            const auto *pair = offsets.data() + 2 * group;
            return pair[0] != PCRE2_UNSET && pair[0] <= pair[1] ? pair : nullptr;
        }
    };

    std::mutex captures_mutex;
    std::map<long long, RegexCapture> captures;
    Handle next_capture = 1;

    template <typename Operation>
    auto with_capture(long long handle, Operation operation) {
        const std::lock_guard lock(captures_mutex);
        auto capture = captures.find(handle);
        return capture == captures.end() ? -1 : operation(capture->second);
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

// The import loader implements these operations on the interpreter heap.
CSTD_API void cstd_interpreter_memory(void) {}
CSTD_API void cstd_interpreter_standard_streams(void) {}
CSTD_API void cstd_interpreter_eval(void) {}

CSTD_API int cstd_interpreter_stream(Handle handle, void *context, mx::CstdStreamOperation operation) {
    return with_file(handle, [&](std::FILE *file) {
        mx::CstdStream stream{
            file,
            [](void *f) { return std::fgetc(static_cast<std::FILE *>(f)); },
            [](void *f, int c) { std::ungetc(c, static_cast<std::FILE *>(f)); },
            [](void *f) { return std::ferror(static_cast<std::FILE *>(f)); },
            [](void *f, const char *data, std::size_t size) {
                return std::fwrite(data, 1, size, static_cast<std::FILE *>(f));
            },
        };
        return operation(context, stream);
    });
}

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

CSTD_API int cstd_regex_match(const char *text, const char *pattern) {
    const auto match = regex_match(text, pattern, 0, PCRE2_ANCHORED | PCRE2_ENDANCHORED);
    if (match.result < 0)
        return match.result == PCRE2_ERROR_NOMATCH ? 0 : -1;
    return 1;
}

CSTD_API long long cstd_regex_search(const char *text, const char *pattern) {
    const auto match = regex_match(text, pattern, 0, 0);
    if (match.result < 0)
        return match.result == PCRE2_ERROR_NOMATCH ? -1 : -2;
    return static_cast<long long>(pcre2_get_ovector_pointer(match.data.get())[0]);
}

CSTD_API long long cstd_regex_capture(const char *text, const char *pattern, long long offset) {
    auto match = regex_match(text, pattern, offset, 0);
    if (match.result <= 0)
        return match.result == PCRE2_ERROR_NOMATCH ? 0 : -1;

    const auto *offsets = pcre2_get_ovector_pointer(match.data.get());
    const int group_count = pcre2_get_ovector_count(match.data.get()) - 1;
    try {
        // Native input strings are temporary. Keep only the byte offsets and pattern.
        RegexCapture capture{std::move(match.code), {offsets, offsets + 2 * match.result}, group_count};
        const std::lock_guard lock(captures_mutex);
        if (!std::in_range<long long>(next_capture))
            return -1;
        const auto handle = static_cast<long long>(next_capture);
        captures.try_emplace(handle, std::move(capture));
        ++next_capture;
        return handle;
    } catch (const std::bad_alloc &) {
        return -1;
    }
}

CSTD_API int cstd_regex_group_count(long long handle) {
    return with_capture(handle, [](const RegexCapture &capture) { return capture.group_count; });
}

CSTD_API long long cstd_regex_group_start(long long handle, int group) {
    return with_capture(handle, [group](const RegexCapture &capture) -> long long {
        const auto *pair = capture.group_offsets(group);
        return pair ? static_cast<long long>(pair[0]) : -1;
    });
}

CSTD_API long long cstd_regex_group_length(long long handle, int group) {
    return with_capture(handle, [group](const RegexCapture &capture) -> long long {
        const auto *pair = capture.group_offsets(group);
        return pair ? static_cast<long long>(pair[1] - pair[0]) : -1;
    });
}

CSTD_API int cstd_regex_group_index(long long handle, const char *name) {
    if (!name)
        return -1;
    return with_capture(handle, [name](const RegexCapture &capture) {
        PCRE2_SPTR first, last;
        const int width = pcre2_substring_nametable_scan(capture.code.get(), reinterpret_cast<PCRE2_SPTR>(name),
                                                        &first, &last);
        if (width <= 0)
            return -1;
        for (auto entry = first; entry <= last; entry += width) {
            const int group = (entry[0] << 8) | entry[1];
            if (capture.group_offsets(group))
                return group;
        }
        return -1;
    });
}

CSTD_API int cstd_regex_close(long long handle) {
    const std::lock_guard lock(captures_mutex);
    return captures.erase(handle) ? 0 : -1;
}

CSTD_API int cstd_getchar(void) { return character_result(std::getchar()); }
CSTD_API int cstd_putchar(int c) { return character_result(std::putchar(c)); }
CSTD_API int cstd_puts(const char *text) { return character_result(std::puts(text)); }
CSTD_API int cstd_flush_stdout(void) { return status_result(std::fflush(stdout)); }

CSTD_API long long cstd_dir_open(const char *path, const char *pattern) {
    if (!path || !*path || !pattern)
        return 0;
    try {
        DirectoryScan scan;
        std::error_code error;
        scan.root = fs::canonical(mx::native_path(path), error);
        if (error)
            return 0;
        scan.children = fs::directory_iterator(scan.root, error);
        if (error)
            return 0;
        if (*pattern) {
            int pattern_error;
            PCRE2_SIZE offset;
            scan.pattern.reset(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern), PCRE2_ZERO_TERMINATED,
                                             0, &pattern_error, &offset, nullptr));
            if (!scan.pattern)
                return -1;
            scan.match_data.reset(pcre2_match_data_create_from_pattern(scan.pattern.get(), nullptr));
            if (!scan.match_data)
                return 0;
            scan.descendants = fs::recursive_directory_iterator(
                scan.root, fs::directory_options::skip_permission_denied, error);
            scan.children = {};
        }
        if (error)
            return 0;
        const std::lock_guard lock(directories_mutex);
        if (!std::in_range<long long>(next_directory))
            return 0;
        const auto handle = next_directory++;
        directories.emplace(handle, std::move(scan));
        return static_cast<long long>(handle);
    } catch (...) {
        return 0;
    }
}

CSTD_API int cstd_dir_next(Handle handle, int budget) {
    try {
        const std::lock_guard lock(directories_mutex);
        auto it = directories.find(handle);
        if (it == directories.end() || budget <= 0)
            return -1;
        auto &scan = it->second;
        try {
            return scan.pattern ? scan.next(scan.descendants, budget) : scan.next(scan.children, budget);
        } catch (...) {
            scan.failed = true;
            return -1;
        }
    } catch (...) {
        return -1;
    }
}

CSTD_API int cstd_dir_type(Handle handle, int entry) {
    try {
        const std::lock_guard lock(directories_mutex);
        const auto it = directories.find(handle);
        if (it == directories.end() || entry <= 0 || static_cast<std::size_t>(entry) > it->second.entries.size())
            return -1;
        return it->second.entries[entry - 1].type;
    } catch (...) {
        return -1;
    }
}

CSTD_API int cstd_dir_path(Handle handle, int entry, char *buffer, int capacity) {
    if (capacity < 0 || (capacity > 0 && !buffer))
        return -1;
    try {
        const std::lock_guard lock(directories_mutex);
        const auto it = directories.find(handle);
        if (it == directories.end() || entry < -1 || (entry > 0 && static_cast<std::size_t>(entry) > it->second.entries.size()))
            return -1;
        const auto &scan = it->second;
        std::u8string root_path;
        if (entry <= 0)
            root_path = (entry == 0 ? scan.root : scan.root.parent_path()).generic_u8string();
        const auto &path = entry <= 0 ? root_path : scan.entries[entry - 1].path;
        if (!std::in_range<int>(path.size()))
            return -1;
        const auto size = static_cast<int>(path.size());
        if (size < capacity) {
            std::memcpy(buffer, path.data(), path.size());
            buffer[size] = '\0';
        }
        return size;
    } catch (...) {
        return -1;
    }
}

CSTD_API int cstd_dir_close(Handle handle) {
    try {
        const std::lock_guard lock(directories_mutex);
        return directories.erase(handle) == 1 ? 0 : -1;
    } catch (...) {
        return -1;
    }
}

CSTD_API Handle cstd_fopen(const char *path, const char *mode) {
    if (!valid_mode(mode))
        return 0;

    const std::lock_guard lock(files_mutex);
    if (next_handle == mx::cstd_stderr_handle)
        return 0;

    // Allocate handle storage before fopen so failure cannot truncate the path.
    try {
        auto entry = files.try_emplace(next_handle).first;
#ifdef _MSC_VER
        entry->second.reset(_fsopen(path, mode, _SH_DENYNO));
#else
        entry->second.reset(std::fopen(path, mode));
#endif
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

CSTD_API int cstd_fflush(Handle handle) {
    if (handle == mx::cstd_stdin_handle)
        return -1;
    return with_file(handle, [](std::FILE *file) { return status_result(std::fflush(file)); });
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
