// SPDX-License-Identifier: MIT
#pragma once

// The player's language for MEVR's own text (docs/systems/localization.md): gettext .po catalogs, one per language
// (assets/menu/lang/<code>.po, deployed with the menu to ASI\menu\lang), and the lookups the menu and the C++ that builds its text use.
//   - English is the source: a msgid is the English text itself; a missing catalog, entry or empty msgstr shows it.
//   - Tr("Calibrate again"), TrF("The barrel points {0:.0f}° below", pitch) (numbered placeholders, so a translator can
//     move them), TrN(n, "{0} scene", "{0} scenes") (the language's plural rule, ours by code: never Plural-Forms' C).
//   - TranslateMarkup is RmlUi's TranslateString: a text node as the .rml has it (entities and inline tags kept), its
//     whitespace collapsed for the lookup and the outer whitespace put back.
//   - Fuzzy entries ("#, fuzzy") are skipped, as gettext skips them.
// One catalog per module (the host and the mod each link this): Select swaps it whole, any thread may look up.
// Game-independent and unit-tested (tests/I18nTests.cpp).

#include <cstddef>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mevr::i18n {

// The languages MEVR offers, in the menu's order: code (a catalog's file stem) and the name in that language.
struct Language {
    char const* code;
    char const* name;
};
std::vector<Language> const& Languages();
bool Known(std::string_view code);

// The game's language from its command line: LE2's -OVERRIDELANGUAGE=ITA, LE3's -language=ITA, LE1's -OVERRIDELANGUAGE=IT
// (the English-voice variants too: ITE, IE). Empty when there is none or it isn't one of ours.
std::string FromGameCommandLine(std::wstring_view commandLine);
// "ITA", "IE", "POE", "INT" ... as a language code ("it", "pl", "en"); empty when unknown.
std::string FromGameCode(std::string_view code);
// "it-IT", "pt_BR", "zh-Hans-CN" ... as one of ours ("it", "", "zh"); empty when not one of ours.
std::string FromLocaleName(std::string_view locale);
// What [Menu] language asks for: a code, or "auto" / empty for the game's language (the command line), else Windows'.
std::string Resolve(std::string_view setting, std::wstring_view commandLine, std::string_view windowsLocale);

// A parsed catalog.
class Catalog {
public:
    // Parses .po text. Errors (a line it can't read) are counted, the rest is kept.
    static Catalog Parse(std::string_view text, std::string language);
    // Reads <file> (any folder name); an empty catalog when it can't.
    static Catalog Load(std::filesystem::path const& file, std::string language);

    std::string const& LanguageCode() const { return language_; }
    std::size_t Size() const { return entries_.size(); }
    int Errors() const { return errors_; }
    // The translation, or nullptr. `context` empty: an entry without msgctxt.
    std::string const* Find(std::string_view msgid, std::string_view context = {}) const;
    // msgstr[form] of a plural entry, or nullptr.
    std::string const* FindPlural(std::string_view msgid, int form) const;

private:
    std::string language_;
    std::unordered_map<std::string, std::vector<std::string>> entries_;  // key: [context \x04] msgid
    int errors_ = 0;
};

// The plural form index of `n` in `language` (en/de/it/es: n != 1; fr: n > 1; ru, pl: three forms; zh, ja: one).
int PluralForm(std::string_view language, long long n);

// Makes `catalog` the one every lookup uses (an empty one: English). Any thread.
void Select(std::shared_ptr<Catalog const> catalog);
// Loads <dir>\<code>.po and selects it ("en", or a missing file: English). The catalog selected.
std::shared_ptr<Catalog const> SelectFrom(std::filesystem::path const& dir, std::string const& code);
// The selected language's code ("en" when none).
std::string Current();

// UTF-8 text in capitals beyond ASCII (Latin-1, Latin Extended-A, Greek, Cyrillic; ß stays): RmlUi's text-transform:
// uppercase turns only a-z, so the menu applies this to the text of uppercased elements (plugin/menu/MenuUi).
std::string UpperUtf8(std::string_view text);
bool HasNonAscii(std::string_view text);

// Whitespace runs as one space, none at either end: the key a markup text node is looked up by.
std::string Collapse(std::string_view text);

std::string Tr(std::string_view msgid);
std::string TrC(std::string_view context, std::string_view msgid);
// RmlUi's TranslateString: false (and `out` = input) when there is no translation.
bool TranslateMarkup(std::string const& input, std::string& out);

// std::format over the translated pattern; a translation that doesn't format falls back to the English one.
template <class... Args>
std::string TrF(std::string_view pattern, Args const&... args) {
    std::string const translated = Tr(pattern);
    try {
        return std::vformat(translated, std::make_format_args(args...));
    } catch (std::format_error const&) {
        try {
            return std::vformat(pattern, std::make_format_args(args...));
        } catch (std::format_error const&) {
            return std::string(pattern);
        }
    }
}

std::string TrNPattern(long long n, std::string_view singular, std::string_view plural);
// The plural pattern for n, formatted with n as {0} and the rest after it.
template <class... Args>
std::string TrN(long long n, std::string_view singular, std::string_view plural, Args const&... args) {
    std::string const translated = TrNPattern(n, singular, plural);
    std::string_view const english = n == 1 ? singular : plural;
    try {
        return std::vformat(translated, std::make_format_args(n, args...));
    } catch (std::format_error const&) {
        try {
            return std::vformat(english, std::make_format_args(n, args...));
        } catch (std::format_error const&) {
            return std::string(english);
        }
    }
}

} // namespace mevr::i18n
