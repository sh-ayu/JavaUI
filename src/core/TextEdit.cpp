#include "core/TextEdit.h"

#include <algorithm>

namespace javaui::textedit {
namespace {

bool isContinuation(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0u) == 0x80u; }

size_t onBoundary(std::string_view text, size_t pos) noexcept {
    pos = std::min(pos, text.size());
    while (pos > 0 && pos < text.size() && isContinuation(text[pos])) --pos;
    return pos;
}

bool isSpaceAt(std::string_view text, size_t pos) noexcept { return pos < text.size() && text[pos] == ' '; }

} // namespace

size_t codepointCount(std::string_view text) noexcept {
    size_t n = 0;
    for (char c : text) {
        if (!isContinuation(c)) ++n;
    }
    return n;
}

size_t prevBoundary(std::string_view text, size_t pos) noexcept {
    pos = onBoundary(text, pos);
    if (pos == 0) return 0;
    --pos;
    while (pos > 0 && isContinuation(text[pos])) --pos;
    return pos;
}

size_t nextBoundary(std::string_view text, size_t pos) noexcept {
    pos = onBoundary(text, pos);
    if (pos >= text.size()) return text.size();
    ++pos;
    while (pos < text.size() && isContinuation(text[pos])) ++pos;
    return pos;
}

size_t prevWord(std::string_view text, size_t pos) noexcept {
    pos = onBoundary(text, pos);
    while (pos > 0 && isSpaceAt(text, prevBoundary(text, pos))) pos = prevBoundary(text, pos);
    while (pos > 0 && !isSpaceAt(text, prevBoundary(text, pos))) pos = prevBoundary(text, pos);
    return pos;
}

size_t nextWord(std::string_view text, size_t pos) noexcept {
    pos = onBoundary(text, pos);
    while (pos < text.size() && !isSpaceAt(text, pos)) pos = nextBoundary(text, pos);
    while (pos < text.size() && isSpaceAt(text, pos)) pos = nextBoundary(text, pos);
    return pos;
}

void clamp(std::string_view text, TextEditState& st) noexcept {
    st.cursor = onBoundary(text, st.cursor);
    st.anchor = onBoundary(text, st.anchor);
}

void moveTo(std::string_view text, TextEditState& st, size_t pos, bool extend) noexcept {
    st.cursor = onBoundary(text, pos);
    if (!extend) st.anchor = st.cursor;
}

void selectAll(std::string_view text, TextEditState& st) noexcept {
    st.anchor = 0;
    st.cursor = text.size();
}

std::string selectedText(std::string_view text, TextEditState const& st) {
    size_t const a = std::min(st.selStart(), text.size());
    size_t const b = std::min(st.selEnd(), text.size());
    return std::string(text.substr(a, b - a));
}

void deleteSelection(std::string& text, TextEditState& st) {
    clamp(text, st);
    if (!st.hasSelection()) return;
    size_t const a = st.selStart();
    text.erase(a, st.selEnd() - a);
    st.cursor = st.anchor = a;
}

void insert(std::string& text, TextEditState& st, std::string_view input, size_t maxCodepoints) {
    clamp(text, st);
    std::string clean;
    clean.reserve(input.size());
    for (char c : input) {
        auto const u = static_cast<unsigned char>(c);
        if (u < 0x20u || u == 0x7Fu) continue; // Java SharedConstants#isAllowedChatCharacter drops controls
        clean.push_back(c);
    }
    size_t const kept = codepointCount(text) - codepointCount(selectedText(text, st));
    if (maxCodepoints > 0) {
        size_t const room = (kept >= maxCodepoints) ? 0 : maxCodepoints - kept;
        size_t       end  = 0;
        for (size_t n = 0; n < room && end < clean.size(); ++n) end = nextBoundary(clean, end);
        clean.resize(end);
    }
    deleteSelection(text, st);
    text.insert(st.cursor, clean);
    st.cursor += clean.size();
    st.anchor = st.cursor;
}

void backspace(std::string& text, TextEditState& st, bool word) {
    clamp(text, st);
    if (st.hasSelection()) {
        deleteSelection(text, st);
        return;
    }
    size_t const from = word ? prevWord(text, st.cursor) : prevBoundary(text, st.cursor);
    text.erase(from, st.cursor - from);
    st.cursor = st.anchor = from;
}

void deleteForward(std::string& text, TextEditState& st, bool word) {
    clamp(text, st);
    if (st.hasSelection()) {
        deleteSelection(text, st);
        return;
    }
    size_t const to = word ? nextWord(text, st.cursor) : nextBoundary(text, st.cursor);
    text.erase(st.cursor, to - st.cursor);
    st.anchor = st.cursor;
}

} // namespace javaui::textedit
