#pragma once
#include <string_view>
#include <vector>

namespace mx {
    inline bool repl_input_has_open_delimiter(std::string_view source) {
        std::vector<char> brackets;
        char quote = 0;
        bool escaped = false, block_comment = false, line_comment = false;
        for (size_t i = 0; i < source.size(); ++i) {
            char current = source[i];
            char next = i + 1 < source.size() ? source[i + 1] : '\0';
            if (line_comment) {
                if (current == '\n')
                    line_comment = false;
                continue;
            }
            if (block_comment) {
                if (current == '*' && next == '/') {
                    block_comment = false;
                    ++i;
                }
                continue;
            }
            if (quote) {
                if (current == '\n')
                    return false;
                if (escaped)
                    escaped = false;
                else if (current == '\\')
                    escaped = true;
                else if (current == quote)
                    quote = 0;
                continue;
            }
            if (current == '/' && next == '/') {
                line_comment = true;
                ++i;
            } else if (current == '/' && next == '*') {
                block_comment = true;
                ++i;
            } else if (current == '\'' || current == '"')
                quote = current;
            else if (current == '(' || current == '[' || current == '{')
                brackets.push_back(current);
            else if (current == ')' || current == ']' || current == '}') {
                char expected = current == ')' ? '(' : current == ']' ? '[' : '{';
                if (brackets.empty() || brackets.back() != expected)
                    return false;
                brackets.pop_back();
            }
        }
        return !brackets.empty() || block_comment;
    }

    inline bool repl_input_needs_more(std::string_view source, bool continuing, bool blank) {
        return repl_input_has_open_delimiter(source) || (continuing && !blank);
    }
} // namespace mx
