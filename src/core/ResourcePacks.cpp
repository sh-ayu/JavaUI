#include "core/ResourcePacks.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace javaui {
namespace {

// Minimal reader for the one shape global_resource_packs.json has: an array of flat objects whose values are
// strings, numbers or arrays of numbers. Anything else is skipped as a whole value.
class Reader {
public:
    // A leading UTF-8 BOM (EF BB BF) is skipped.
    explicit Reader(std::string_view s) : mS(s.starts_with(std::string_view("\357\273\277", 3)) ? s.substr(3) : s) {}

    bool parse(std::vector<GlobalPackRef>& out) {
        skipWs();
        if (!eat('[')) return false;
        skipWs();
        if (eat(']')) return true;
        for (;;) {
            skipWs();
            if (peek() == '{') {
                GlobalPackRef ref;
                bool          hasId = false;
                if (!parseObject(ref, hasId)) return false;
                if (hasId && !ref.uuid.empty()) out.push_back(std::move(ref));
            } else if (!skipValue()) {
                return false;
            }
            skipWs();
            if (eat(',')) continue;
            if (eat(']')) return true;
            return false;
        }
    }

private:
    std::string_view mS;
    size_t           mPos = 0;

    char peek() const { return mPos < mS.size() ? mS[mPos] : '\0'; }
    bool eat(char c) {
        if (peek() != c) return false;
        ++mPos;
        return true;
    }
    void skipWs() {
        while (mPos < mS.size() && std::isspace(static_cast<unsigned char>(mS[mPos]))) ++mPos;
    }

    bool parseString(std::string& out) {
        if (!eat('"')) return false;
        out.clear();
        while (mPos < mS.size()) {
            char c = mS[mPos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (mPos >= mS.size()) return false;
                char e = mS[mPos++];
                switch (e) {
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'u': {
                    if (mPos + 4 > mS.size()) return false;
                    unsigned cp = static_cast<unsigned>(std::strtoul(std::string(mS.substr(mPos, 4)).c_str(), nullptr, 16));
                    mPos += 4;
                    if (cp < 0x80) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp < 0x800) {
                        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    }
                    break;
                }
                default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseNumber(double& out) {
        size_t const start = mPos;
        while (mPos < mS.size() && (std::isdigit(static_cast<unsigned char>(mS[mPos])) || mS[mPos] == '-' || mS[mPos] == '+'
                                    || mS[mPos] == '.' || mS[mPos] == 'e' || mS[mPos] == 'E')) {
            ++mPos;
        }
        if (mPos == start) return false;
        out = std::strtod(std::string(mS.substr(start, mPos - start)).c_str(), nullptr);
        return true;
    }

    // Nested arrays / objects are skipped recursively; a hand-edited file nested deeper than this is rejected
    // instead of overflowing the stack.
    bool skipValue(int depth = 0) {
        if (depth > 32) return false;
        skipWs();
        char const c = peek();
        if (c == '"') {
            std::string s;
            return parseString(s);
        }
        if (c == '{' || c == '[') {
            char const close = (c == '{') ? '}' : ']';
            ++mPos;
            skipWs();
            if (eat(close)) return true;
            for (;;) {
                skipWs();
                if (c == '{') {
                    std::string k;
                    if (!parseString(k)) return false;
                    skipWs();
                    if (!eat(':')) return false;
                }
                if (!skipValue(depth + 1)) return false;
                skipWs();
                if (eat(',')) continue;
                return eat(close);
            }
        }
        if (c == 't' && mS.substr(mPos, 4) == "true") return (mPos += 4), true;
        if (c == 'f' && mS.substr(mPos, 5) == "false") return (mPos += 5), true;
        if (c == 'n' && mS.substr(mPos, 4) == "null") return (mPos += 4), true;
        double d = 0.0;
        return parseNumber(d);
    }

    bool parseObject(GlobalPackRef& ref, bool& hasId) {
        if (!eat('{')) return false;
        skipWs();
        if (eat('}')) return true;
        for (;;) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (!eat(':')) return false;
            skipWs();
            if (key == "pack_id" && peek() == '"') {
                if (!parseString(ref.uuid)) return false;
                std::transform(ref.uuid.begin(), ref.uuid.end(), ref.uuid.begin(), [](unsigned char ch) {
                    return static_cast<char>(std::tolower(ch));
                });
                hasId = true;
            } else if (key == "subpack" && peek() == '"') {
                if (!parseString(ref.subpack)) return false;
            } else if (key == "version" && peek() == '[') {
                ++mPos;
                for (int i = 0;; ++i) {
                    skipWs();
                    if (eat(']')) break;
                    double d = 0.0;
                    if (!parseNumber(d)) return false;
                    if (i < 3) ref.version[static_cast<size_t>(i)] = static_cast<int>(d);
                    skipWs();
                    if (eat(',')) continue;
                    if (!eat(']')) return false;
                    break;
                }
            } else if (!skipValue()) {
                return false;
            }
            skipWs();
            if (eat(',')) continue;
            return eat('}');
        }
    }
};

std::string escape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(kHex[(c >> 4) & 0xF]);
                out.push_back(kHex[c & 0xF]);
            } else {
                out.push_back(c);
            }
        }
    }
    return out;
}

std::string lowerAscii(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

} // namespace

std::vector<GlobalPackRef> parseGlobalPacksJson(std::string_view text) {
    std::vector<GlobalPackRef> out;
    Reader                     reader(text);
    if (!reader.parse(out)) return {};
    return out;
}

std::string globalPacksToJson(std::vector<PackInfo> const& selectedTopFirst) {
    // Same layout Bedrock writes (tab indents, a blank line before each object).
    std::string out = "[";
    bool        first = true;
    for (auto const& p : selectedTopFirst) {
        if (p.fixed || p.uuid.empty()) continue;
        out += first ? "\n\t\n\t{\n" : ",\n\t\n\t{\n";
        first = false;
        out += "\t\t\"pack_id\" : \"" + escape(p.uuid) + "\",\n";
        if (!p.subpack.empty()) out += "\t\t\"subpack\" : \"" + escape(p.subpack) + "\",\n";
        out += "\t\t\"version\" : [ " + std::to_string(p.version[0]) + ", " + std::to_string(p.version[1]) + ", "
             + std::to_string(p.version[2]) + " ]\n\t}";
    }
    out += first ? "]\n" : "\n]\n";
    return out;
}

bool PackSelection::select(size_t availableIndex) {
    if (availableIndex >= available.size()) return false;
    PackInfo p = std::move(available[availableIndex]);
    available.erase(available.begin() + static_cast<std::ptrdiff_t>(availableIndex));
    selected.insert(selected.begin(), std::move(p));
    return true;
}

bool PackSelection::unselect(size_t selectedIndex) {
    if (selectedIndex >= selected.size() || selected[selectedIndex].fixed) return false;
    PackInfo p = std::move(selected[selectedIndex]);
    selected.erase(selected.begin() + static_cast<std::ptrdiff_t>(selectedIndex));
    available.insert(available.begin(), std::move(p));
    return true;
}

bool PackSelection::canMoveUp(size_t i) const {
    return i < selected.size() && !selected[i].fixed && i > 0 && !selected[i - 1].fixed;
}

bool PackSelection::canMoveDown(size_t i) const {
    return i < selected.size() && !selected[i].fixed && i + 1 < selected.size() && !selected[i + 1].fixed;
}

bool PackSelection::moveUp(size_t i) {
    if (!canMoveUp(i)) return false;
    std::swap(selected[i], selected[i - 1]);
    return true;
}

bool PackSelection::moveDown(size_t i) {
    if (!canMoveDown(i)) return false;
    std::swap(selected[i], selected[i + 1]);
    return true;
}

std::vector<PackInfo> PackSelection::activePacks() const {
    std::vector<PackInfo> out;
    for (auto const& p : selected) {
        if (!p.fixed) out.push_back(p);
    }
    return out;
}

bool packMatchesSearch(PackInfo const& pack, std::string_view query) {
    bool blank = true;
    for (char c : query) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            blank = false;
            break;
        }
    }
    if (blank) return true;
    std::string const q = lowerAscii(query);
    return lowerAscii(pack.uuid).find(q) != std::string::npos || lowerAscii(pack.name).find(q) != std::string::npos
        || lowerAscii(pack.description).find(q) != std::string::npos;
}

std::optional<std::vector<GlobalPackRef>> restoreDroppedGlobalPacks(
    std::vector<GlobalPackRef> const& saved,
    std::vector<GlobalPackRef> const& current,
    std::set<std::string> const&      known
) {
    if (current.size() >= saved.size()) return std::nullopt;
    // `current` must be `saved` with entries left out: walk both in order.
    std::vector<bool> kept(saved.size(), false);
    size_t            si = 0;
    for (auto const& c : current) {
        while (si < saved.size() && saved[si].uuid != c.uuid) ++si;
        if (si == saved.size()) return std::nullopt;
        kept[si++] = true;
    }
    std::vector<GlobalPackRef> out;
    bool                       restored = false;
    for (size_t i = 0; i < saved.size(); ++i) {
        if (kept[i]) {
            out.push_back(saved[i]);
        } else if (known.contains(saved[i].uuid)) {
            out.push_back(saved[i]);
            restored = true;
        }
    }
    if (!restored) return std::nullopt;
    return out;
}

std::string packDisplayText(std::string_view text, std::string_view fallback) {
    if (text.empty() || text == "pack.name" || text == "pack.description") return std::string(fallback);
    return std::string(text);
}

std::string packDisplayName(std::string_view text, std::string_view fallback) {
    std::string out;
    for (char const c : packDisplayText(text, fallback)) {
        bool const space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
        if (!space) out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace javaui
