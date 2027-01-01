#include "core/JavaUIConfig.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

namespace javaui {
namespace {

// Minimal, zero-dependency, strict-safe JSON tokenizer & parser (handles UTF-8, escapes, nested objects/arrays).
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type                                         type   = Type::Null;
    bool                                         bVal   = false;
    double                                       nVal   = 0.0;
    std::string                                  sVal;
    std::vector<JsonValue>                       aVal;
    std::vector<std::pair<std::string, JsonValue>> oVal;

    JsonValue const* find(std::string_view key) const noexcept {
        if (type != Type::Object) return nullptr;
        for (auto const& [k, v] : oVal) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    bool asBool(bool fallback) const noexcept {
        if (type == Type::Bool) return bVal;
        if (type == Type::Number) return nVal != 0.0;
        return fallback;
    }

    int asInt(int fallback) const noexcept {
        if (type == Type::Number && std::isfinite(nVal)) return static_cast<int>(std::llround(nVal));
        return fallback;
    }

    int64_t asInt64(int64_t fallback) const noexcept {
        if (type == Type::Number && std::isfinite(nVal)) return static_cast<int64_t>(std::llround(nVal));
        return fallback;
    }

    float asFloat(float fallback) const noexcept {
        if (type == Type::Number && std::isfinite(nVal)) return static_cast<float>(nVal);
        return fallback;
    }

    std::string asString(std::string fallback) const {
        if (type == Type::String) return sVal;
        return fallback;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) noexcept : mSrc(src) {}

    bool parse(JsonValue& out) {
        skipWs();
        if (!parseValue(out, 0)) return false;
        skipWs();
        return true;
    }

private:
    static constexpr int kMaxDepth = 32;

    void skipWs() noexcept {
        while (mPos < mSrc.size()) {
            unsigned char c = static_cast<unsigned char>(mSrc[mPos]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++mPos;
            } else if (mPos + 1 < mSrc.size() && mSrc[mPos] == '/' && mSrc[mPos + 1] == '/') {
                mPos += 2;
                while (mPos < mSrc.size() && mSrc[mPos] != '\n') ++mPos;
            } else {
                break;
            }
        }
    }

    bool parseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return false;
        skipWs();
        if (mPos >= mSrc.size()) return false;
        char c = mSrc[mPos];
        if (c == '{') return parseObject(out, depth + 1);
        if (c == '[') return parseArray(out, depth + 1);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return parseString(out.sVal);
        }
        if (c == 't' && mSrc.substr(mPos, 4) == "true") {
            mPos += 4;
            out.type = JsonValue::Type::Bool;
            out.bVal = true;
            return true;
        }
        if (c == 'f' && mSrc.substr(mPos, 5) == "false") {
            mPos += 5;
            out.type = JsonValue::Type::Bool;
            out.bVal = false;
            return true;
        }
        if (c == 'n' && mSrc.substr(mPos, 4) == "null") {
            mPos += 4;
            out.type = JsonValue::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return false;
    }

    bool parseObject(JsonValue& out, int depth) {
        ++mPos; // '{'
        out.type = JsonValue::Type::Object;
        out.oVal.clear();
        skipWs();
        if (mPos < mSrc.size() && mSrc[mPos] == '}') {
            ++mPos;
            return true;
        }
        while (mPos < mSrc.size()) {
            skipWs();
            if (mPos >= mSrc.size() || mSrc[mPos] != '"') return false;
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (mPos >= mSrc.size() || mSrc[mPos] != ':') return false;
            ++mPos;
            JsonValue val;
            if (!parseValue(val, depth)) return false;
            out.oVal.emplace_back(std::move(key), std::move(val));
            skipWs();
            if (mPos < mSrc.size() && mSrc[mPos] == ',') {
                ++mPos;
                continue;
            }
            if (mPos < mSrc.size() && mSrc[mPos] == '}') {
                ++mPos;
                return true;
            }
            return false;
        }
        return false;
    }

    bool parseArray(JsonValue& out, int depth) {
        ++mPos; // '['
        out.type = JsonValue::Type::Array;
        out.aVal.clear();
        skipWs();
        if (mPos < mSrc.size() && mSrc[mPos] == ']') {
            ++mPos;
            return true;
        }
        while (mPos < mSrc.size()) {
            JsonValue val;
            if (!parseValue(val, depth)) return false;
            out.aVal.push_back(std::move(val));
            skipWs();
            if (mPos < mSrc.size() && mSrc[mPos] == ',') {
                ++mPos;
                continue;
            }
            if (mPos < mSrc.size() && mSrc[mPos] == ']') {
                ++mPos;
                return true;
            }
            return false;
        }
        return false;
    }

    static void appendUtf8(std::string& dst, uint32_t cp) {
        if (cp < 0x80) {
            dst.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            dst.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            dst.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            dst.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parseHex4(uint32_t& out) {
        if (mPos + 4 > mSrc.size()) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = mSrc[mPos++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        out = v;
        return true;
    }

    bool parseString(std::string& out) {
        ++mPos; // '"'
        out.clear();
        while (mPos < mSrc.size()) {
            char c = mSrc[mPos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (mPos >= mSrc.size()) return false;
                char e = mSrc[mPos++];
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && mPos + 2 <= mSrc.size() && mSrc[mPos] == '\\' && mSrc[mPos + 1] == 'u') {
                        mPos += 2;
                        uint32_t low = 0;
                        if (!parseHex4(low)) return false;
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    appendUtf8(out, cp);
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

    bool parseNumber(JsonValue& out) {
        size_t start = mPos;
        if (mPos < mSrc.size() && mSrc[mPos] == '-') ++mPos;
        while (mPos < mSrc.size() && std::isdigit(static_cast<unsigned char>(mSrc[mPos]))) ++mPos;
        if (mPos < mSrc.size() && mSrc[mPos] == '.') {
            ++mPos;
            while (mPos < mSrc.size() && std::isdigit(static_cast<unsigned char>(mSrc[mPos]))) ++mPos;
        }
        if (mPos < mSrc.size() && (mSrc[mPos] == 'e' || mSrc[mPos] == 'E')) {
            ++mPos;
            if (mPos < mSrc.size() && (mSrc[mPos] == '+' || mSrc[mPos] == '-')) ++mPos;
            while (mPos < mSrc.size() && std::isdigit(static_cast<unsigned char>(mSrc[mPos]))) ++mPos;
        }
        try {
            std::string tok(mSrc.substr(start, mPos - start));
            out.type = JsonValue::Type::Number;
            out.nVal = std::stod(tok);
            return std::isfinite(out.nVal);
        } catch (...) {
            return false;
        }
    }

    std::string_view mSrc;
    size_t           mPos = 0;
};

std::string escapeJson(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

std::string boolStr(bool v) { return v ? "true" : "false"; }

} // namespace

std::string toString(UiStyle style) {
    switch (style) {
    case UiStyle::Classic_1_20_4: return "classic_1_20_4";
    case UiStyle::Modern_1_20_5:
    default: return "modern_1_20_5";
    }
}

UiStyle parseUiStyle(std::string_view s) noexcept {
    if (s == "classic_1_20_4" || s == "1.20.4" || s == "classic") {
        return UiStyle::Classic_1_20_4;
    }
    return UiStyle::Modern_1_20_5;
}

float JavaUIConfig::effectiveScale(int percent, float width, float height) noexcept {
    // Keep the two-column options accessible without changing the original 100% layout.
    float const limit = std::max(1.0f, std::min(width / 320.0f, height / 240.0f));
    return std::min(std::clamp(percent, 50, 150) / 100.0f, limit);
}

float JavaUIConfig::automaticGuiScale(float clientWidth, float clientHeight) noexcept {
    // GuiData::calculateOptimalGuiScaleIndex (1.26.60, desktop).
    float const fit = std::min(std::floor(clientWidth / 376.0f), std::floor(clientHeight / 250.0f));
    return std::clamp(fit, 1.0f, 8.0f);
}

float JavaUIConfig::effectiveScale(int percent, float width, float height, float clientWidth, float clientHeight) noexcept {
    if (!(std::isfinite(clientWidth) && std::isfinite(clientHeight) && clientWidth >= 64.0f && clientHeight >= 64.0f)) {
        return effectiveScale(percent, width, height);
    }
    float const automatic = automaticGuiScale(clientWidth, clientHeight);
    float const current   = clientWidth / width; // pixels per Bedrock UI unit
    return effectiveScale(percent, clientWidth / automatic, clientHeight / automatic) * automatic / current;
}

static std::string serverKey(SavedServer const& s) { return s.host + ":" + std::to_string(s.port); }

void JavaUIConfig::rememberRemovedServer(SavedServer const& server) {
    if (!isServerRemoved(server)) removedServers.push_back(serverKey(server));
}

bool JavaUIConfig::isServerRemoved(SavedServer const& server) const {
    return std::find(removedServers.begin(), removedServers.end(), serverKey(server)) != removedServers.end();
}

JavaUIConfig JavaUIConfig::defaults() {
    return JavaUIConfig{};
}

JavaUIConfig JavaUIConfig::parseJson(std::string_view jsonText, bool* parsed) {
    constexpr std::string_view kUtf8Bom("\357\273\277", 3); // EF BB BF
    JavaUIConfig cfg = defaults();
    if (parsed) *parsed = true;
    if (jsonText.starts_with(kUtf8Bom)) jsonText.remove_prefix(3); // Notepad's UTF-8 BOM
    JsonValue    root;
    JsonParser   parser(jsonText);
    if (!parser.parse(root) || root.type != JsonValue::Type::Object) {
        if (parsed) *parsed = false;
        return cfg;
    }

    int loadedSchema = 1;
    if (auto* v = root.find("schemaVersion")) loadedSchema = v->asInt(1);
    cfg.schemaVersion = 2;
    if (auto* v = root.find("enabled")) cfg.enabled = v->asBool(cfg.enabled);
    if (auto* v = root.find("guiScalePercent")) cfg.guiScalePercent = std::clamp(v->asInt(100), 50, 150);
    if (auto* v = root.find("embeddedPpo")) cfg.embeddedPpo = v->asBool(false);
    if (auto* v = root.find("lastPackPage")) cfg.lastPackPage = v->asString("");
    if (auto* v = root.find("uiStyle")) cfg.uiStyle = parseUiStyle(v->asString("modern_1_20_5"));
    if (auto* v = root.find("vanillaToggleKeyVk")) {
        cfg.vanillaToggleKeyVk = std::clamp(v->asInt(cfg.vanillaToggleKeyVk), 0, 255);
    }
    if (auto* v = root.find("verboseLog")) cfg.verboseLog = v->asBool(cfg.verboseLog);

    if (auto* m = root.find("menu"); m && m->type == JsonValue::Type::Object) {
        if (auto* v = m->find("enabled")) cfg.menu.enabled = v->asBool(cfg.menu.enabled);
        if (auto* v = m->find("replaceTitleScreen")) cfg.menu.replaceTitleScreen = v->asBool(cfg.menu.replaceTitleScreen);
        if (auto* v = m->find("replacePauseScreen")) cfg.menu.replacePauseScreen = v->asBool(cfg.menu.replacePauseScreen);
        if (auto* v = m->find("replaceLoadingScreen")) cfg.menu.replaceLoadingScreen = v->asBool(cfg.menu.replaceLoadingScreen);
        if (auto* v = m->find("replaceDeathScreen")) cfg.menu.replaceDeathScreen = v->asBool(cfg.menu.replaceDeathScreen);
        if (auto* v = m->find("replaceDisconnect")) cfg.menu.replaceDisconnect = v->asBool(cfg.menu.replaceDisconnect);
        if (auto* v = m->find("allowGraphicsSwitch")) cfg.menu.allowGraphicsSwitch = v->asBool(cfg.menu.allowGraphicsSwitch);
        if (auto* v = m->find("showJavaSplash")) cfg.menu.showJavaSplash = v->asBool(cfg.menu.showJavaSplash);
        if (auto* v = m->find("showVersionFooter")) cfg.menu.showVersionFooter = v->asBool(cfg.menu.showVersionFooter);
        if (auto* v = m->find("autoImportServersTxt")) cfg.menu.autoImportServersTxt = v->asBool(cfg.menu.autoImportServersTxt);
        if (auto* v = m->find("deferToMercuryUI")) cfg.menu.deferToMercuryUI = v->asBool(cfg.menu.deferToMercuryUI);
    }

    if (auto* t = root.find("tab"); t && t->type == JsonValue::Type::Object) {
        if (auto* v = t->find("enabled")) cfg.tab.enabled = v->asBool(cfg.tab.enabled);
        if (auto* v = t->find("holdMode")) cfg.tab.holdMode = v->asBool(cfg.tab.holdMode);
        if (auto* v = t->find("tabKeyVk")) cfg.tab.tabKeyVk = std::clamp(v->asInt(cfg.tab.tabKeyVk), 0, 255);
        if (auto* v = t->find("showPlayerHeads")) cfg.tab.showPlayerHeads = v->asBool(cfg.tab.showPlayerHeads);
        if (auto* v = t->find("showPingBars")) cfg.tab.showPingBars = v->asBool(cfg.tab.showPingBars);
        if (auto* v = t->find("showHeaderFooter")) cfg.tab.showHeaderFooter = v->asBool(cfg.tab.showHeaderFooter);
        if (auto* v = t->find("maxRowsPerColumn")) cfg.tab.maxRowsPerColumn = std::clamp(v->asInt(cfg.tab.maxRowsPerColumn), 5, 20);
        if (auto* v = t->find("maxColumns")) cfg.tab.maxColumns = std::clamp(v->asInt(cfg.tab.maxColumns), 1, 4);
    }

    if (auto* h = root.find("hud"); h && h->type == JsonValue::Type::Object) {
        if (auto* v = h->find("enabled")) cfg.hud.enabled = v->asBool(cfg.hud.enabled);
        if (auto* v = h->find("cacheControls")) cfg.hud.cacheControls = v->asBool(cfg.hud.cacheControls);
        // Migrate schema v1 HUD defaults so overlapping hotbar/vitals/xp overlays don't stay doubled.
        if (loadedSchema >= 2) {
            if (auto* v = h->find("javaHotbar")) cfg.hud.javaHotbar = v->asBool(cfg.hud.javaHotbar);
            if (auto* v = h->find("javaStatusBars")) cfg.hud.javaStatusBars = v->asBool(cfg.hud.javaStatusBars);
            if (auto* v = h->find("javaXpBar")) cfg.hud.javaXpBar = v->asBool(cfg.hud.javaXpBar);
            if (auto* v = h->find("javaHeldItemName")) cfg.hud.javaHeldItemName = v->asBool(cfg.hud.javaHeldItemName);
        }
        if (auto* v = h->find("javaBossBar")) cfg.hud.javaBossBar = v->asBool(cfg.hud.javaBossBar);
        if (auto* v = h->find("javaStatusEffects")) cfg.hud.javaStatusEffects = v->asBool(cfg.hud.javaStatusEffects);
        if (auto* v = h->find("javaScoreboard")) cfg.hud.javaScoreboard = v->asBool(cfg.hud.javaScoreboard);
        if (auto* v = h->find("javaOffhandSlot")) cfg.hud.javaOffhandSlot = v->asBool(cfg.hud.javaOffhandSlot);
        if (auto* v = h->find("hudOpacity")) cfg.hud.hudOpacity = std::clamp(v->asFloat(cfg.hud.hudOpacity), 0.1f, 1.0f);
    }

    if (auto* c = root.find("container"); c && c->type == JsonValue::Type::Object) {
        if (auto* v = c->find("enabled")) cfg.container.enabled = v->asBool(cfg.container.enabled);
        if (auto* v = c->find("javaLayoutPack")) cfg.container.javaLayoutPack = v->asBool(cfg.container.javaLayoutPack);
        if (auto* v = c->find("javaTooltip")) cfg.container.javaTooltip = v->asBool(cfg.container.javaTooltip);
        if (auto* v = c->find("showAdvancedTooltips")) cfg.container.showAdvancedTooltips = v->asBool(cfg.container.showAdvancedTooltips);
        if (auto* v = c->find("shortcutsEnabled")) cfg.container.shortcutsEnabled = v->asBool(cfg.container.shortcutsEnabled);
        if (auto* v = c->find("shortcutHotbarSwap")) cfg.container.shortcutHotbarSwap = v->asBool(cfg.container.shortcutHotbarSwap);
        if (auto* v = c->find("shortcutOffhandSwap")) cfg.container.shortcutOffhandSwap = v->asBool(cfg.container.shortcutOffhandSwap);
        if (auto* v = c->find("offhandSwapKeyVk")) cfg.container.offhandSwapKeyVk = std::clamp(v->asInt(cfg.container.offhandSwapKeyVk), 0, 255);
        if (auto* v = c->find("shortcutHoverDrop")) cfg.container.shortcutHoverDrop = v->asBool(cfg.container.shortcutHoverDrop);
        if (auto* v = c->find("shortcutDoubleClick")) cfg.container.shortcutDoubleClick = v->asBool(cfg.container.shortcutDoubleClick);
    }

    if (auto* s = root.find("servers"); s && s->type == JsonValue::Type::Array) {
        cfg.servers.clear();
        for (auto const& item : s->aVal) {
            if (item.type != JsonValue::Type::Object) continue;
            SavedServer sv;
            if (auto* v = item.find("name")) sv.name = v->asString("");
            if (auto* v = item.find("host")) sv.host = v->asString("");
            if (auto* v = item.find("port")) sv.port = static_cast<uint16_t>(std::clamp(v->asInt(19132), 1, 65535));
            if (auto* v = item.find("favorite")) sv.favorite = v->asBool(false);
            if (auto* v = item.find("lastJoinedUnix")) sv.lastJoinedUnix = v->asInt64(0);
            if (!sv.host.empty()) {
                if (sv.name.empty()) sv.name = sv.host;
                cfg.servers.push_back(std::move(sv));
            }
        }
    }

    if (auto* s = root.find("removedServers"); s && s->type == JsonValue::Type::Array) {
        for (auto const& item : s->aVal) {
            if (auto key = item.asString(""); !key.empty()) cfg.removedServers.push_back(std::move(key));
        }
    }

    if (auto* lw = root.find("lastWorld"); lw && lw->type == JsonValue::Type::Object) {
        RecentWorld rw;
        if (auto* v = lw->find("levelId")) rw.levelId = v->asString("");
        if (auto* v = lw->find("name")) rw.name = v->asString("");
        if (auto* v = lw->find("lastPlayedUnix")) rw.lastPlayedUnix = v->asInt64(0);
        if (!rw.levelId.empty()) {
            cfg.lastWorld = std::move(rw);
        }
    }

    return cfg;
}

JavaUIConfig JavaUIConfig::loadFromFile(std::filesystem::path const& path, bool* parsed) {
    if (parsed) *parsed = true;
    std::ifstream f(path, std::ios::binary);
    if (!f) return defaults();
    std::ostringstream ss;
    ss << f.rdbuf();
    return parseJson(ss.str(), parsed);
}

std::string JavaUIConfig::toJson() const {
    std::ostringstream os;
    os << "{\n";
    os << "  \"schemaVersion\": " << schemaVersion << ",\n";
    os << "  \"enabled\": " << boolStr(enabled) << ",\n";
    os << "  \"guiScalePercent\": " << guiScalePercent << ",\n";
    os << "  \"embeddedPpo\": " << boolStr(embeddedPpo) << ",\n";
    os << "  \"lastPackPage\": " << escapeJson(lastPackPage) << ",\n";
    os << "  \"uiStyle\": " << escapeJson(toString(uiStyle)) << ",\n";
    os << "  \"vanillaToggleKeyVk\": " << vanillaToggleKeyVk << ",\n";
    os << "  \"verboseLog\": " << boolStr(verboseLog) << ",\n";

    os << "  \"menu\": {\n";
    os << "    \"enabled\": " << boolStr(menu.enabled) << ",\n";
    os << "    \"replaceTitleScreen\": " << boolStr(menu.replaceTitleScreen) << ",\n";
    os << "    \"replacePauseScreen\": " << boolStr(menu.replacePauseScreen) << ",\n";
    os << "    \"replaceLoadingScreen\": " << boolStr(menu.replaceLoadingScreen) << ",\n";
    os << "    \"replaceDeathScreen\": " << boolStr(menu.replaceDeathScreen) << ",\n";
    os << "    \"replaceDisconnect\": " << boolStr(menu.replaceDisconnect) << ",\n";
    os << "    \"allowGraphicsSwitch\": " << boolStr(menu.allowGraphicsSwitch) << ",\n";
    os << "    \"showJavaSplash\": " << boolStr(menu.showJavaSplash) << ",\n";
    os << "    \"showVersionFooter\": " << boolStr(menu.showVersionFooter) << ",\n";
    os << "    \"autoImportServersTxt\": " << boolStr(menu.autoImportServersTxt) << ",\n";
    os << "    \"deferToMercuryUI\": " << boolStr(menu.deferToMercuryUI) << "\n";
    os << "  },\n";

    os << "  \"tab\": {\n";
    os << "    \"enabled\": " << boolStr(tab.enabled) << ",\n";
    os << "    \"holdMode\": " << boolStr(tab.holdMode) << ",\n";
    os << "    \"tabKeyVk\": " << tab.tabKeyVk << ",\n";
    os << "    \"showPlayerHeads\": " << boolStr(tab.showPlayerHeads) << ",\n";
    os << "    \"showPingBars\": " << boolStr(tab.showPingBars) << ",\n";
    os << "    \"showHeaderFooter\": " << boolStr(tab.showHeaderFooter) << ",\n";
    os << "    \"maxRowsPerColumn\": " << tab.maxRowsPerColumn << ",\n";
    os << "    \"maxColumns\": " << tab.maxColumns << "\n";
    os << "  },\n";

    os << "  \"hud\": {\n";
    os << "    \"enabled\": " << boolStr(hud.enabled) << ",\n";
    os << "    \"javaHotbar\": " << boolStr(hud.javaHotbar) << ",\n";
    os << "    \"javaStatusBars\": " << boolStr(hud.javaStatusBars) << ",\n";
    os << "    \"cacheControls\": " << boolStr(hud.cacheControls) << ",\n";
    os << "    \"javaXpBar\": " << boolStr(hud.javaXpBar) << ",\n";
    os << "    \"javaBossBar\": " << boolStr(hud.javaBossBar) << ",\n";
    os << "    \"javaStatusEffects\": " << boolStr(hud.javaStatusEffects) << ",\n";
    os << "    \"javaScoreboard\": " << boolStr(hud.javaScoreboard) << ",\n";
    os << "    \"javaHeldItemName\": " << boolStr(hud.javaHeldItemName) << ",\n";
    os << "    \"javaOffhandSlot\": " << boolStr(hud.javaOffhandSlot) << ",\n";
    os << "    \"hudOpacity\": " << hud.hudOpacity << "\n";
    os << "  },\n";

    os << "  \"container\": {\n";
    os << "    \"enabled\": " << boolStr(container.enabled) << ",\n";
    os << "    \"javaLayoutPack\": " << boolStr(container.javaLayoutPack) << ",\n";
    os << "    \"javaTooltip\": " << boolStr(container.javaTooltip) << ",\n";
    os << "    \"showAdvancedTooltips\": " << boolStr(container.showAdvancedTooltips) << ",\n";
    os << "    \"shortcutsEnabled\": " << boolStr(container.shortcutsEnabled) << ",\n";
    os << "    \"shortcutHotbarSwap\": " << boolStr(container.shortcutHotbarSwap) << ",\n";
    os << "    \"shortcutOffhandSwap\": " << boolStr(container.shortcutOffhandSwap) << ",\n";
    os << "    \"offhandSwapKeyVk\": " << container.offhandSwapKeyVk << ",\n";
    os << "    \"shortcutHoverDrop\": " << boolStr(container.shortcutHoverDrop) << ",\n";
    os << "    \"shortcutDoubleClick\": " << boolStr(container.shortcutDoubleClick) << "\n";
    os << "  },\n";

    os << "  \"servers\": [";
    for (size_t i = 0; i < servers.size(); ++i) {
        auto const& s = servers[i];
        if (i == 0) os << "\n";
        os << "    { \"name\": " << escapeJson(s.name)
           << ", \"host\": " << escapeJson(s.host)
           << ", \"port\": " << s.port
           << ", \"favorite\": " << boolStr(s.favorite)
           << ", \"lastJoinedUnix\": " << s.lastJoinedUnix << " }";
        os << (i + 1 < servers.size() ? ",\n" : "\n  ");
    }
    os << "],\n";

    os << "  \"removedServers\": [";
    for (size_t i = 0; i < removedServers.size(); ++i) os << (i ? ", " : "") << escapeJson(removedServers[i]);
    os << "],\n";

    if (lastWorld.has_value()) {
        os << "  \"lastWorld\": { \"levelId\": " << escapeJson(lastWorld->levelId)
           << ", \"name\": " << escapeJson(lastWorld->name)
           << ", \"lastPlayedUnix\": " << lastWorld->lastPlayedUnix << " }\n";
    } else {
        os << "  \"lastWorld\": null\n";
    }
    os << "}\n";
    return os.str();
}

bool JavaUIConfig::saveToFile(std::filesystem::path const& path) const {
    try {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        auto tmp = path;
        tmp += ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) return false;
            std::string json = toJson();
            f.write(json.data(), static_cast<std::streamsize>(json.size()));
            f.close(); // a full disk may only show here
            if (!f) {
                std::filesystem::remove(tmp, ec);
                return false;
            }
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec) { // keep the old file whole
            std::filesystem::remove(tmp, ec);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace javaui
