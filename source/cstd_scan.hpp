#pragma once
#include "../modules/cstd/stream.hpp"
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace mx {
    inline bool scan_space(int c) {
        return c == ' ' || c == '\f' || c == '\n' || c == '\r' || c == '\t' || c == '\v';
    }

    class ScanInput {
      public:
        explicit ScanInput(std::string_view text) : text(text) {}
        explicit ScanInput(CstdStream stream) : stream(stream) {}
        ScanInput(const ScanInput &) = delete;
        ScanInput &operator=(const ScanInput &) = delete;
        ~ScanInput() {
            if (stream && pending && *pending != EOF)
                stream->unget(stream->context, *pending);
        }

        int peek() {
            if (!stream)
                return position < text.size() ? static_cast<unsigned char>(text[position]) : EOF;
            if (!pending)
                pending = stream->get(stream->context);
            return *pending;
        }
        char take() {
            const auto c = peek();
            pending.reset();
            ++position;
            return static_cast<char>(c);
        }
        size_t count() const { return position; }

      private:
        std::string_view text;
        std::optional<CstdStream> stream;
        std::optional<int> pending;
        size_t position = 0;
    };

    class ScanItem {
      public:
        ScanItem(ScanInput &input, size_t width, const std::function<void()> &tick)
            : input(input), width(width), tick(tick) {}

        int peek() { return token.size() < width ? input.peek() : EOF; }
        bool take_if(auto test) {
            const auto c = peek();
            if (c == EOF || !test(c))
                return false;
            tick();
            token += input.take();
            return true;
        }
        bool take(int c) { return take_if([c](int next) { return next == c; }); }
        std::string token;

      private:
        ScanInput &input;
        size_t width;
        const std::function<void()> &tick;
    };

    inline int scan_digit(int c) {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return 16;
    }
    inline void scan_digits(ScanItem &item, int base) {
        while (item.take_if([base](int c) { return scan_digit(c) < base; })) {
        }
    }
    inline bool scan_hex_prefix(ScanItem &item) {
        return item.take_if([](int c) { return c == 'x' || c == 'X'; });
    }
    struct ScanInteger {
        uint64_t magnitude;
        bool negative;
    };
    inline std::optional<ScanInteger> scan_integer(ScanItem &item, char conversion) {
        const bool negative = item.take('-');
        if (!negative)
            item.take('+');
        auto digits = item.token.size();
        int base = conversion == 'o' ? 8 : conversion == 'x' || conversion == 'X' ? 16 : 10;
        if ((conversion == 'i' || base == 16) && item.take('0')) {
            if (scan_hex_prefix(item)) {
                base = 16;
                digits = item.token.size();
            } else if (conversion == 'i')
                base = 8;
        }
        scan_digits(item, base);
        uint64_t number = 0;
        auto parsed = std::from_chars(item.token.data() + digits, item.token.data() + item.token.size(), number, base);
        if (parsed.ec != std::errc{})
            return {};
        return ScanInteger{number, negative};
    }
    inline std::optional<double> scan_float(ScanItem &item) {
        if (!item.take('-'))
            item.take('+');
        const bool zero = item.take('0');
        const bool hex = zero && scan_hex_prefix(item);
        auto digits = item.token.size();
        scan_digits(item, hex ? 16 : 10);
        bool significand = item.token.size() != digits || (zero && !hex);
        if (item.take('.')) {
            digits = item.token.size();
            scan_digits(item, hex ? 16 : 10);
            significand |= item.token.size() != digits;
        }
        if (!significand)
            return {};
        if (item.take_if([hex](int c) { return hex ? c == 'p' || c == 'P' : c == 'e' || c == 'E'; })) {
            if (!item.take('-'))
                item.take('+');
            digits = item.token.size();
            scan_digits(item, 10);
            if (item.token.size() == digits)
                return {};
        }
        char *end = nullptr;
        const double number = std::strtod(item.token.c_str(), &end);
        if (end != item.token.data() + item.token.size())
            return {};
        return number;
    }
}
