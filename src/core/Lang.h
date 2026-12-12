#pragma once

#include <initializer_list>
#include <string>
#include <string_view>

namespace javaui {

// UI language of JavaUI's own screens. Follows Bedrock's in-game language (Localization code such as "ja_JP");
// anything without a translation stays English.
enum class UiLang : unsigned char {
    En,
    Ja,     // ja_JP
    ZhHans, // zh_CN
    ZhHant, // zh_TW (also used for zh_HK)
};

UiLang uiLangFromCode(std::string_view code) noexcept;
void   setUiLang(UiLang lang) noexcept;
UiLang uiLang() noexcept;

// Translated text for `key` in the current language. Vanilla screens use Java's own keys and its official
// translations (Java 26.3 lang files); JavaUI's own labels use "javaui.*" keys. Falls back to English, and to
// the key itself when the key is unknown.
std::string_view tr(std::string_view key) noexcept;
std::string_view tr(std::string_view key, UiLang lang) noexcept;

// tr(key) with each "%s" replaced by the next argument (Java String.format style; "%%" -> "%").
std::string trf(std::string_view key, std::initializer_list<std::string_view> args);

} // namespace javaui
