#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace mx {
    inline std::filesystem::path native_path(std::string_view text) { return std::filesystem::path(std::u8string(text.begin(), text.end())); }
}
