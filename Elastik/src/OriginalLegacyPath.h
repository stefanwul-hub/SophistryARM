#pragma once

#include <string_view>

namespace elastik_state::original_path {
// The i386 path helpers compare the low byte of each UTF-16 code unit.
inline bool is(char16_t unit, char delimiter) noexcept {
    return static_cast<unsigned char>(unit) == static_cast<unsigned char>(delimiter);
}
inline std::size_t last_slash(std::u16string_view path) noexcept {
    for (std::size_t index = path.size(); index > 0; --index) if (is(path[index - 1], '/')) return index - 1;
    return path.npos;
}
inline std::u16string_view basename(std::u16string_view path) noexcept {
    const auto at = last_slash(path);
    return at == path.npos ? path : path.substr(at + 1);
}
inline std::u16string_view parent(std::u16string_view path) noexcept {
    if (path.size() == 1 && is(path.front(), '/')) return {};
    const auto at = last_slash(path);
    return at == path.npos ? path : path.substr(0, at == 0 ? 1 : at);
}
inline std::size_t extension_dot(std::u16string_view path) noexcept {
    if (path.size() < 3) return path.npos;
    for (std::size_t index = path.size() - 2; index > 0; --index) {
        if (is(path[index], '.')) return index;
        if (is(path[index], '/')) break;
    }
    return path.npos;
}
} // namespace elastik_state::original_path
