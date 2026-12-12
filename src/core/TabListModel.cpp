#include "core/TabListModel.h"

#include <algorithm>
#include <cmath>

namespace javaui {
namespace {

bool isSectionSignAt(std::string_view s, size_t i) noexcept {
    return i + 1 < s.size() && static_cast<unsigned char>(s[i]) == 0xC2 && static_cast<unsigned char>(s[i + 1]) == 0xA7;
}

// Byte length of the UTF-8 code point starting at s[i] (1 for malformed lead bytes).
size_t utf8Len(std::string_view s, size_t i) noexcept {
    unsigned char const c = static_cast<unsigned char>(s[i]);
    size_t              n = 1;
    if (c >= 0xF0) n = 4;
    else if (c >= 0xE0) n = 3;
    else if (c >= 0xC0) n = 2;
    return std::min(n, s.size() - i);
}

char asciiLower(char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool isColorCode(char c) noexcept {
    c = asciiLower(c);
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

// Formatting codes still active at the end of s (color resets styles, §r resets everything).
std::string activeFormatting(std::string_view s) {
    std::string active;
    for (size_t i = 0; i < s.size();) {
        if (isSectionSignAt(s, i) && i + 2 < s.size()) {
            char const code = asciiLower(s[i + 2]);
            if (isColorCode(code)) {
                active.assign("\xC2\xA7");
                active.push_back(code);
            } else if (code == 'r') {
                active.clear();
            } else if (code >= 'k' && code <= 'o') {
                active.append("\xC2\xA7");
                active.push_back(code);
            }
            i += 3;
            continue;
        }
        i += utf8Len(s, i);
    }
    return active;
}

float textWidth(ui::IRenderer& r, std::string_view s) {
    std::string const plain = stripTabFormatting(s);
    if (plain.empty()) return 0.0f;
    return std::ceil(r.measureText(plain, 1.0f));
}

int floorInt(float v) noexcept { return static_cast<int>(std::floor(v)); }

} // namespace

std::string stripTabFormatting(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (isSectionSignAt(s, i)) {
            i += (i + 2 < s.size()) ? 3 : 2; // drop the sign and its code character
            continue;
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

std::vector<std::string> wrapTabText(std::string_view text, float maxWidth, ui::IRenderer& r) {
    std::vector<std::string> lines;
    std::string              carry; // formatting that continues across line breaks
    size_t                   start = 0;
    while (start <= text.size()) {
        size_t const     nl   = text.find('\n', start);
        std::string_view para = text.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);

        std::string cur        = carry;
        bool        curHasText = false;
        size_t      lastSpace  = std::string::npos; // byte offset of the last space inside cur
        for (size_t i = 0; i < para.size();) {
            if (isSectionSignAt(para, i)) {
                size_t const n = (i + 2 < para.size()) ? 3 : 2;
                cur.append(para.substr(i, n));
                i += n;
                continue;
            }
            size_t const     n  = utf8Len(para, i);
            std::string_view cp = para.substr(i, n);
            i += n;

            std::string candidate = cur;
            candidate.append(cp);
            if (curHasText && textWidth(r, candidate) > maxWidth) {
                if (cp == " ") {
                    // Break exactly at this space; Font#split drops it.
                    lines.push_back(cur);
                    cur        = activeFormatting(cur);
                    curHasText = false;
                    lastSpace  = std::string::npos;
                    continue;
                }
                if (lastSpace != std::string::npos) {
                    std::string const head = cur.substr(0, lastSpace);
                    std::string const tail = cur.substr(lastSpace + 1);
                    lines.push_back(head);
                    cur = activeFormatting(head) + tail;
                } else {
                    lines.push_back(cur);
                    cur = activeFormatting(cur);
                }
                lastSpace  = std::string::npos;
                curHasText = !stripTabFormatting(cur).empty();
                candidate  = cur;
                candidate.append(cp);
            }
            if (cp == " ") lastSpace = cur.size();
            cur        = std::move(candidate);
            curHasText = true;
        }
        lines.push_back(cur);
        carry = activeFormatting(cur);
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    return lines;
}

bool shouldShowTabList(TabListSnapshot const& snap) noexcept {
    // Java Gui#renderTabList: !isLocalServer() || listedPlayers > 1 || objective != null
    if (snap.players.empty()) return false;
    return snap.isRemoteServer || snap.players.size() > 1 || snap.hasListObjective;
}

void sortTabPlayers(std::vector<TabPlayerEntry>& players) {
    std::stable_sort(players.begin(), players.end(), [](TabPlayerEntry const& a, TabPlayerEntry const& b) {
        if (a.isSpectator != b.isSpectator) return !a.isSpectator;
        // Team names do not exist on Bedrock, so every player compares as team "".
        std::string const la = stripTabFormatting(a.name);
        std::string const lb = stripTabFormatting(b.name);
        size_t const      n  = std::min(la.size(), lb.size());
        for (size_t i = 0; i < n; ++i) {
            char const ca = asciiLower(la[i]);
            char const cb = asciiLower(lb[i]);
            if (ca != cb) return static_cast<unsigned char>(ca) < static_cast<unsigned char>(cb);
        }
        if (la.size() != lb.size()) return la.size() < lb.size();
        return a.uuidKey < b.uuidKey;
    });
}

TabListLayout computeTabListLayout(
    TabListSnapshot const& snap,
    TabModuleConfig const& cfg,
    ui::IRenderer&         r,
    float                  screenW,
    float                  /*screenH*/
) {
    TabListLayout lay{};
    if (snap.players.empty()) return lay;

    int const maxRows = std::clamp(cfg.maxRowsPerColumn, 5, kTabMaxRows);
    int const maxCols = std::clamp(cfg.maxColumns, 1, kTabMaxPlayers / kTabMaxRows);
    int const m       = std::min({static_cast<int>(snap.players.size()), kTabMaxPlayers, maxRows * maxCols});
    lay.visibleCount  = m;
    if (m <= 0) return lay;

    // Java: for (o = 1; n > 20; n = (m + o - 1) / o) ++o;
    int n = m;
    int o = 1;
    while (n > maxRows) {
        ++o;
        n = (m + o - 1) / o;
    }
    lay.columns    = o;
    lay.rowsPerCol = n;

    float const spaceW = std::ceil(r.measureText(" ", 1.0f));
    float       j      = 0.0f;
    float       k      = 0.0f;
    for (int i = 0; i < m; ++i) {
        auto const& p = snap.players[static_cast<size_t>(i)];
        j             = std::max(j, textWidth(r, p.name));
        if (p.hasScore) {
            float const l = textWidth(r, std::to_string(p.scoreVal));
            k             = std::max(k, l > 0.0f ? spaceW + l : 0.0f);
        }
    }
    lay.maxNameW  = j;
    lay.scoreColW = snap.hasListObjective ? k : 0.0f;

    int const width   = floorInt(screenW);
    int const headAdv = cfg.showPlayerHeads ? kTabHeadAdvance : 0;
    int const pingRes = cfg.showPingBars ? kTabPingReserve : 0;
    int const perCol  = headAdv + static_cast<int>(j) + static_cast<int>(lay.scoreColW) + pingRes;
    int const q       = std::max(0, std::min(o * perCol, width - kTabSideMargin)) / o;
    int const gridW   = q * o + (o - 1) * kTabColumnGap;
    lay.colWidth      = static_cast<float>(q);
    lay.gridX         = static_cast<float>(width / 2 - gridW / 2);

    int t = gridW;
    if (cfg.showHeaderFooter) {
        float const wrapW = static_cast<float>(std::max(1, width - kTabSideMargin));
        if (!snap.header.empty()) lay.headerLines = wrapTabText(snap.header, wrapW, r);
        if (!snap.footer.empty()) lay.footerLines = wrapTabText(snap.footer, wrapW, r);
        for (auto const& l : lay.headerLines) t = std::max(t, static_cast<int>(textWidth(r, l)));
        for (auto const& l : lay.footerLines) t = std::max(t, static_cast<int>(textWidth(r, l)));
    }
    lay.contentWidth = static_cast<float>(t);

    int s       = kTabTopY;
    lay.headerY = static_cast<float>(s);
    if (!lay.headerLines.empty()) {
        s += static_cast<int>(lay.headerLines.size()) * kTabRowStride;
        ++s;
    }
    lay.rowsY   = static_cast<float>(s);
    lay.footerY = static_cast<float>(s + n * kTabRowStride + 1);
    return lay;
}

} // namespace javaui
