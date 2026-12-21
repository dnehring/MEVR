// SPDX-License-Identifier: MIT
#include "core/I18n.hpp"

#include "core/Ini.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace mevr::i18n {

namespace {

constexpr char kContextSeparator = '\x04';  // gettext's: msgctxt EOT msgid

std::string Key(std::string_view context, std::string_view msgid) {
    if (context.empty()) {
        return std::string(msgid);
    }
    std::string key(context);
    key += kContextSeparator;
    key += msgid;
    return key;
}

std::string Upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

// The text of a "quoted" .po string, unescaped; false if `line` isn't one.
bool Quoted(std::string_view line, std::string& out) {
    std::size_t const open = line.find('"');
    std::size_t const close = line.rfind('"');
    if (open == std::string_view::npos || close == open) {
        return false;
    }
    for (std::size_t i = open + 1; i < close; ++i) {
        char const c = line[i];
        if (c != '\\' || i + 1 >= close) {
            out += c;
            continue;
        }
        char const e = line[++i];
        switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        default: out += '\\'; out += e; break;
        }
    }
    return true;
}

// The one catalog every lookup reads (C++20's atomic shared_ptr: Select swaps it whole while lookups run).
std::atomic<std::shared_ptr<Catalog const>> gCatalog;

} // namespace

std::vector<Language> const& Languages() {
    static std::vector<Language> const kLanguages = {
        {"en", "English"},
        {"it", "Italiano"},
        {"es", "Espa\xC3\xB1ol"},
        {"fr", "Fran\xC3\xA7" "ais"},
        {"de", "Deutsch"},
    };
    return kLanguages;
}

bool Known(std::string_view code) {
    for (Language const& l : Languages()) {
        if (code == l.code) {
            return true;
        }
    }
    return false;
}

std::string FromGameCode(std::string_view code) {
    // LE2 and LE3 (local / English voices), then LE1's (src/install/LaunchArgs.cpp's tables).
    struct Pair {
        char const* game;
        char const* code;
    };
    static constexpr Pair kCodes[] = {
        {"INT", "en"}, {"FRA", "fr"}, {"FRE", "fr"}, {"DEU", "de"}, {"DEE", "de"}, {"ITA", "it"}, {"ITE", "it"},
        {"ESN", "es"}, {"RUS", "ru"}, {"POL", "pl"}, {"POE", "pl"}, {"JPN", "ja"},
        {"FR", "fr"}, {"FE", "fr"}, {"DE", "de"}, {"GE", "de"}, {"IT", "it"}, {"IE", "it"}, {"ES", "es"},
        {"RA", "ru"}, {"RU", "ru"}, {"PLPC", "pl"}, {"PL", "pl"}, {"JA", "ja"},
    };
    std::string const upper = Upper(ini::Trim(code));
    for (Pair const& p : kCodes) {
        if (upper == p.game) {
            return Known(p.code) ? p.code : std::string();
        }
    }
    return {};
}

std::string FromGameCommandLine(std::wstring_view commandLine) {
    std::string narrow;
    narrow.reserve(commandLine.size());
    for (wchar_t const c : commandLine) {
        narrow += c < 128 ? static_cast<char>(c) : '?';
    }
    std::string const upper = Upper(narrow);
    for (std::string_view const sw : {std::string_view("-OVERRIDELANGUAGE="), std::string_view("-LANGUAGE=")}) {
        std::size_t at = upper.find(sw);
        while (at != std::string::npos && at != 0 && !IsSpace(upper[at - 1])) {
            at = upper.find(sw, at + 1);  // "-OVERRIDELANGUAGE=" contains "LANGUAGE=", never "-LANGUAGE=" after a space
        }
        if (at == std::string::npos) {
            continue;
        }
        std::size_t const start = at + sw.size();
        std::size_t end = start;
        while (end < upper.size() && !IsSpace(upper[end]) && upper[end] != '"') {
            ++end;
        }
        std::string const code = FromGameCode(std::string_view(upper).substr(start, end - start));
        if (!code.empty()) {
            return code;
        }
    }
    return {};
}

std::string FromLocaleName(std::string_view locale) {
    std::string lower = ini::Lower(ini::Trim(locale));
    std::size_t const cut = lower.find_first_of("-_");
    if (cut != std::string::npos) {
        lower.resize(cut);
    }
    return Known(lower) ? lower : std::string();
}

std::string Resolve(std::string_view setting, std::wstring_view commandLine, std::string_view windowsLocale) {
    std::string const asked = ini::Lower(ini::Trim(setting));
    if (!asked.empty() && asked != "auto") {
        return Known(asked) ? asked : std::string("en");
    }
    if (std::string const game = FromGameCommandLine(commandLine); !game.empty()) {
        return game;
    }
    if (std::string const windows = FromLocaleName(windowsLocale); !windows.empty()) {
        return windows;
    }
    return "en";
}

int PluralForm(std::string_view language, long long n) {
    if (n < 0) {
        n = -n;
    }
    if (language == "zh" || language == "ja") {
        return 0;
    }
    if (language == "fr") {
        return n > 1 ? 1 : 0;
    }
    if (language == "ru") {
        long long const m10 = n % 10, m100 = n % 100;
        return m10 == 1 && m100 != 11 ? 0 : m10 >= 2 && m10 <= 4 && (m100 < 10 || m100 >= 20) ? 1 : 2;
    }
    if (language == "pl") {
        long long const m10 = n % 10, m100 = n % 100;
        return n == 1 ? 0 : m10 >= 2 && m10 <= 4 && (m100 < 10 || m100 >= 20) ? 1 : 2;
    }
    return n != 1 ? 1 : 0;
}

Catalog Catalog::Parse(std::string_view text, std::string language) {
    Catalog c;
    c.language_ = std::move(language);
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    struct Entry {
        std::string context, id, plural;
        std::vector<std::string> strs;
        bool fuzzy = false;
        bool hasId = false;
    } e;
    enum class Field { None, Context, Id, Plural, Str } field = Field::None;
    int strIndex = 0;

    auto flush = [&] {
        if (e.hasId && !e.id.empty() && !e.fuzzy) {
            bool any = false;
            for (std::string const& s : e.strs) {
                any = any || !s.empty();
            }
            if (any) {
                c.entries_[Key(e.context, e.id)] = e.strs;
            }
        }
        e = Entry{};
        field = Field::None;
    };
    auto target = [&]() -> std::string* {
        switch (field) {
        case Field::Context: return &e.context;
        case Field::Id: return &e.id;
        case Field::Plural: return &e.plural;
        case Field::Str: return &e.strs[static_cast<std::size_t>(strIndex)];
        default: return nullptr;
        }
    };

    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t const nl = text.find('\n', pos);
        std::string_view line = text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        while (!line.empty() && IsSpace(line.back())) {
            line.remove_suffix(1);
        }
        while (!line.empty() && IsSpace(line.front())) {
            line.remove_prefix(1);
        }
        if (line.empty()) {
            if (field == Field::Str) {
                flush();
            }
            continue;
        }
        if (line.front() == '#') {
            if (field == Field::Str) {
                flush();
            }
            if (line.starts_with("#,") && line.find("fuzzy") != std::string_view::npos) {
                e.fuzzy = true;
            }
            continue;
        }
        std::string value;
        if (line.front() == '"') {
            std::string* t = target();
            if (t == nullptr || !Quoted(line, value)) {
                ++c.errors_;
                continue;
            }
            *t += value;
            continue;
        }
        if (line.starts_with("msgctxt")) {
            if (field == Field::Str) {
                flush();
            }
            field = Field::Context;
        } else if (line.starts_with("msgid_plural")) {
            field = Field::Plural;
        } else if (line.starts_with("msgid")) {
            if (field == Field::Str) {
                flush();
            }
            field = Field::Id;
            e.hasId = true;
        } else if (line.starts_with("msgstr")) {
            field = Field::Str;
            strIndex = 0;
            if (line.size() > 6 && line[6] == '[') {
                strIndex = std::clamp(std::atoi(std::string(line.substr(7)).c_str()), 0, 15);
            }
            if (e.strs.size() <= static_cast<std::size_t>(strIndex)) {
                e.strs.resize(static_cast<std::size_t>(strIndex) + 1);
            }
        } else {
            ++c.errors_;
            continue;
        }
        if (!Quoted(line, value)) {
            ++c.errors_;
            continue;
        }
        if (std::string* t = target()) {
            *t = value;
        }
    }
    if (field == Field::Str) {
        flush();
    }
    return c;
}

Catalog Catalog::Load(std::filesystem::path const& file, std::string language) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        Catalog c;
        c.language_ = std::move(language);
        return c;
    }
    std::string const text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return Parse(text, std::move(language));
}

std::string const* Catalog::Find(std::string_view msgid, std::string_view context) const {
    auto const it = entries_.find(Key(context, msgid));
    if (it == entries_.end() || it->second.empty() || it->second[0].empty()) {
        return nullptr;
    }
    return &it->second[0];
}

std::string const* Catalog::FindPlural(std::string_view msgid, int form) const {
    auto const it = entries_.find(std::string(msgid));
    if (it == entries_.end() || form < 0 || static_cast<std::size_t>(form) >= it->second.size() ||
        it->second[static_cast<std::size_t>(form)].empty()) {
        return nullptr;
    }
    return &it->second[static_cast<std::size_t>(form)];
}

void Select(std::shared_ptr<Catalog const> catalog) {
    gCatalog.store(std::move(catalog));
}

std::shared_ptr<Catalog const> SelectFrom(std::filesystem::path const& dir, std::string const& code) {
    std::shared_ptr<Catalog const> catalog;
    if (code != "en" && Known(code)) {
        catalog = std::make_shared<Catalog const>(Catalog::Load(dir / (code + ".po"), code));
    }
    Select(catalog);
    return catalog;
}

std::string Current() {
    std::shared_ptr<Catalog const> const c = gCatalog.load();
    return c && c->Size() != 0 ? c->LanguageCode() : std::string("en");
}

bool HasNonAscii(std::string_view text) {
    for (char const c : text) {
        if (static_cast<unsigned char>(c) >= 0x80) {
            return true;
        }
    }
    return false;
}

std::string UpperUtf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    auto put = [&out](char32_t c) {
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    };
    std::size_t i = 0;
    while (i < text.size()) {
        unsigned char const b = static_cast<unsigned char>(text[i]);
        char32_t c = 0;
        std::size_t len = 1;
        if (b < 0x80) {
            c = b;
        } else if ((b & 0xE0) == 0xC0 && i + 1 < text.size()) {
            c = (char32_t(b & 0x1F) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3F);
            len = 2;
        } else if ((b & 0xF0) == 0xE0 && i + 2 < text.size()) {
            c = (char32_t(b & 0x0F) << 12) | (char32_t(static_cast<unsigned char>(text[i + 1]) & 0x3F) << 6) |
                (static_cast<unsigned char>(text[i + 2]) & 0x3F);
            len = 3;
        } else {
            // 4-byte sequences and broken bytes pass through untouched.
            std::size_t n = (b & 0xF8) == 0xF0 ? 4 : 1;
            out.append(text.substr(i, std::min(n, text.size() - i)));
            i += n;
            continue;
        }
        if (c >= 'a' && c <= 'z') {
            c -= 0x20;
        } else if ((c >= 0xE0 && c <= 0xFE && c != 0xF7)) {
            c -= 0x20;                                   // à..þ (not ÷)
        } else if (c == 0xFF) {
            c = 0x178;                                   // ÿ
        } else if (c >= 0x100 && c <= 0x17F) {
            // Latin Extended-A: pairs, capital first, except 0x139-0x148 and 0x179-0x17E (capital odd); ı and ĸ stay.
            bool const oddCapitals = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
            if (c != 0x131 && c != 0x138 && c != 0x149 && c != 0x17F) {
                if (oddCapitals ? (c % 2 == 0) : (c % 2 == 1)) {
                    c -= 1;
                }
            }
        } else if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) {
            c -= 0x20;                                   // Greek
        } else if (c >= 0x430 && c <= 0x44F) {
            c -= 0x20;                                   // Cyrillic а..я
        } else if (c >= 0x450 && c <= 0x45F) {
            c -= 0x50;                                   // ѐ..џ
        }
        put(c);
        i += len;
    }
    return out;
}

std::string Collapse(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    bool space = false;
    for (char const ch : text) {
        if (IsSpace(ch)) {
            space = !out.empty();
            continue;
        }
        if (space) {
            out += ' ';
            space = false;
        }
        out += ch;
    }
    return out;
}

std::string Tr(std::string_view msgid) {
    std::shared_ptr<Catalog const> const c = gCatalog.load();
    if (c) {
        if (std::string const* t = c->Find(msgid)) {
            return *t;
        }
    }
    return std::string(msgid);
}

std::string TrC(std::string_view context, std::string_view msgid) {
    std::shared_ptr<Catalog const> const c = gCatalog.load();
    if (c) {
        if (std::string const* t = c->Find(msgid, context)) {
            return *t;
        }
    }
    return std::string(msgid);
}

std::string TrNPattern(long long n, std::string_view singular, std::string_view plural) {
    std::shared_ptr<Catalog const> const c = gCatalog.load();
    if (c) {
        if (std::string const* t = c->FindPlural(singular, PluralForm(c->LanguageCode(), n))) {
            return *t;
        }
    }
    return std::string(n == 1 ? singular : plural);
}

bool TranslateMarkup(std::string const& input, std::string& out) {
    std::shared_ptr<Catalog const> const c = gCatalog.load();
    if (!c || c->Size() == 0) {
        out = input;
        return false;
    }
    std::string const key = Collapse(input);
    std::string const* t = key.empty() ? nullptr : c->Find(key);
    if (t == nullptr) {
        out = input;
        return false;
    }
    // The outer whitespace stays: it separates the text from its neighbours ("<b>A</b> text").
    out.clear();
    if (!input.empty() && IsSpace(input.front())) {
        out += ' ';
    }
    out += *t;
    if (!input.empty() && IsSpace(input.back())) {
        out += ' ';
    }
    return true;
}

} // namespace mevr::i18n
