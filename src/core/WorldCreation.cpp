#include "core/WorldCreation.h"

#include <string_view>

namespace javaui {

std::string makeLevelId(uint64_t randomBits) {
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";
    unsigned char bytes[8];
    for (int i = 0; i < 8; ++i) bytes[i] = static_cast<unsigned char>((randomBits >> (8 * i)) & 0xFFu);

    std::string out;
    out.reserve(12);
    for (int i = 0; i < 8; i += 3) {
        uint32_t const b0 = bytes[i];
        uint32_t const b1 = (i + 1 < 8) ? bytes[i + 1] : 0u;
        uint32_t const b2 = (i + 2 < 8) ? bytes[i + 2] : 0u;
        uint32_t const v  = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kAlphabet[(v >> 18) & 63u]);
        out.push_back(kAlphabet[(v >> 12) & 63u]);
        out.push_back((i + 1 < 8) ? kAlphabet[(v >> 6) & 63u] : '=');
        out.push_back((i + 2 < 8) ? kAlphabet[v & 63u] : '=');
    }
    return out;
}

std::string resolveNewWorldName(std::string_view typed, std::string_view fallback) {
    size_t b = 0;
    size_t e = typed.size();
    while (b < e && (typed[b] == ' ' || typed[b] == '\t')) ++b;
    while (e > b && (typed[e - 1] == ' ' || typed[e - 1] == '\t')) --e;
    if (b == e) return std::string(fallback);
    return std::string(typed.substr(b, e - b));
}

} // namespace javaui
