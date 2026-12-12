#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace javaui {

// Cursor / selection editing for one-line text fields, modelled on Java's EditBox (26.3): Ctrl+A selects all,
// Shift extends the selection, Ctrl+Left/Right and Ctrl+Backspace/Delete work on words, typing or pasting
// replaces the selection. Positions are byte offsets that always sit on UTF-8 code point boundaries.
struct TextEditState {
    size_t cursor = 0;
    size_t anchor = 0; // selection is [min(cursor, anchor), max(cursor, anchor))

    bool   hasSelection() const noexcept { return cursor != anchor; }
    size_t selStart() const noexcept { return cursor < anchor ? cursor : anchor; }
    size_t selEnd() const noexcept { return cursor < anchor ? anchor : cursor; }
};

namespace textedit {

size_t codepointCount(std::string_view text) noexcept;
size_t prevBoundary(std::string_view text, size_t pos) noexcept;
size_t nextBoundary(std::string_view text, size_t pos) noexcept;
// Java EditBox#getWordPosition: skip spaces, then the word (backwards: the reverse).
size_t prevWord(std::string_view text, size_t pos) noexcept;
size_t nextWord(std::string_view text, size_t pos) noexcept;

// Keeps both positions inside the text and on code point boundaries (the text may change elsewhere).
void clamp(std::string_view text, TextEditState& st) noexcept;
void moveTo(std::string_view text, TextEditState& st, size_t pos, bool extend) noexcept;
void selectAll(std::string_view text, TextEditState& st) noexcept;
std::string selectedText(std::string_view text, TextEditState const& st);
void deleteSelection(std::string& text, TextEditState& st);
// Replaces the selection with `input`, cut to fit `maxCodepoints` (0 = unlimited). Control characters are dropped.
void insert(std::string& text, TextEditState& st, std::string_view input, size_t maxCodepoints);
void backspace(std::string& text, TextEditState& st, bool word);
void deleteForward(std::string& text, TextEditState& st, bool word);

} // namespace textedit
} // namespace javaui
