// SPDX-License-Identifier: MIT
#include "install/LaunchArgs.hpp"

#include <Windows.h>
#include <ShlObj.h>

#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <fstream>
#include <map>
#include <sstream>

namespace mevr::install::launch {
namespace {

namespace fs = std::filesystem;

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    std::size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
        ++start;
    }
    return s.substr(start);
}

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

// A whole decimal number 1..9, else nullopt.
std::optional<int> GameNumber(std::wstring const& text) {
    if (text.size() != 1 || text[0] < L'1' || text[0] > L'9') {
        return std::nullopt;
    }
    return text[0] - L'0';
}

} // namespace

LauncherConfig ParseLauncherConfig(std::string_view text) {
    LauncherConfig c;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        line = Trim(line);
        std::size_t const eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string const key = Trim(line.substr(0, eq));
        std::string const value = Trim(line.substr(eq + 1));
        if (key == "Language" && !value.empty()) {
            c.language = value;
            c.languageSet = true;
        } else if (key == "EnglishVOEnabled") {
            c.englishVoices = value == "true";
        } else if (key == "SubtitleSize") {
            int const n = std::atoi(value.c_str());
            if (n > 0 && n < 100) {
                c.subtitleSize = n;
            }
        }
    }
    return c;
}

fs::path LauncherConfigPath() {
    PWSTR documents = nullptr;
    fs::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents))) {
        path = fs::path(documents) / L"BioWare" / L"Mass Effect Legendary Edition" / L"LauncherConfig.cfg";
    }
    CoTaskMemFree(documents);
    return path;
}

std::optional<std::string> SteamLanguageLocale(std::string_view text) {
    static std::map<std::string, char const*> const kLocales = {
        {"english", "en_US"}, {"french", "fr_FR"}, {"german", "de_DE"}, {"italian", "it_IT"}, {"japanese", "ja_JP"},
        {"spanish", "es_ES"}, {"latam", "es_ES"}, {"russian", "ru_RU"}, {"polish", "pl_PL"},
    };
    constexpr std::string_view kKey = "\"language\"";
    for (std::string_view const block : {std::string_view("\"UserConfig\""), std::string_view("\"MountedConfig\"")}) {
        std::size_t const at = text.find(block);
        if (at == std::string_view::npos) {
            continue;
        }
        // The block's own text, `"UserConfig" { ... }`: its "language" "value".
        std::string_view const body = text.substr(at, text.find('}', at) - at);
        std::size_t const key = body.find(kKey);
        std::size_t const open = key == std::string_view::npos ? key : body.find('"', key + kKey.size());
        std::size_t const close = open == std::string_view::npos ? open : body.find('"', open + 1);
        if (close == std::string_view::npos) {
            continue;
        }
        std::string language(body.substr(open + 1, close - open - 1));
        for (char& ch : language) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        if (auto const it = kLocales.find(language); it != kLocales.end()) {
            return std::string(it->second);
        }
    }
    return std::nullopt;
}

fs::path SteamManifestPath(fs::path const& gameRoot) {
    return gameRoot.parent_path().parent_path() / L"appmanifest_1328670.acf";
}

namespace {
std::optional<std::string> ReadText(fs::path const& path) {
    if (path.empty()) {
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

LauncherConfig ReadLauncherConfig(fs::path const& gameRoot) {
    std::optional<std::string> const text = ReadText(LauncherConfigPath());
    LauncherConfig config = text ? ParseLauncherConfig(*text) : LauncherConfig{};
    if (!config.languageSet && !gameRoot.empty()) {
        fs::path root = gameRoot;
        while (!root.empty() && !root.has_filename()) {
            root = root.parent_path();  // a trailing separator
        }
        if (std::optional<std::string> const manifest = ReadText(SteamManifestPath(root))) {
            if (std::optional<std::string> const locale = SteamLanguageLocale(*manifest)) {
                config.language = *locale;
            }
        }
    }
    return config;
}

std::string Le1Language(LauncherConfig const& c) {
    // {local voices, English voices}.
    static std::map<std::string, std::pair<char const*, char const*>> const kCodes = {
        {"en_US", {"INT", "INT"}}, {"fr_FR", {"FR", "FE"}}, {"de_DE", {"DE", "GE"}}, {"it_IT", {"IT", "IE"}},
        {"ja_JP", {"JA", "JA"}}, {"es_ES", {"ES", "ES"}}, {"ru_RU", {"RA", "RU"}}, {"pl_PL", {"PLPC", "PL"}},
    };
    auto const it = kCodes.find(c.language);
    if (it == kCodes.end()) {
        return "INT";
    }
    return c.englishVoices ? it->second.second : it->second.first;
}

std::wstring Le1Arguments(LauncherConfig const& c) {
    std::string const language = Le1Language(c);  // ASCII codes only
    return L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles " + std::to_wstring(c.subtitleSize) + L" -OVERRIDELANGUAGE=" +
        std::wstring(language.begin(), language.end());
}

std::string GameLanguage(int game, LauncherConfig const& c) {
    if (game != 2 && game != 3) {
        return Le1Language(c);
    }
    // {local voices, English voices}; Polish with English voices is POE in LE2 and POL in LE3.
    static std::map<std::string, std::pair<char const*, char const*>> const kCodes = {
        {"en_US", {"INT", "INT"}}, {"fr_FR", {"FRA", "FRE"}}, {"de_DE", {"DEU", "DEE"}}, {"it_IT", {"ITA", "ITE"}},
        {"ja_JP", {"JPN", "JPN"}}, {"es_ES", {"ESN", "ESN"}}, {"ru_RU", {"RUS", "RUS"}}, {"pl_PL", {"POL", "POE"}},
    };
    auto const it = kCodes.find(c.language);
    if (it == kCodes.end()) {
        return "INT";
    }
    if (game == 3 && c.language == "pl_PL") {
        return "POL";
    }
    return c.englishVoices ? it->second.second : it->second.first;
}

std::wstring GameArguments(int game, LauncherConfig const& c) {
    if (game != 2 && game != 3) {
        return Le1Arguments(c);
    }
    std::string const language = GameLanguage(game, c);  // ASCII codes only
    return L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles " + std::to_wstring(c.subtitleSize) +
        (game == 3 ? L" -language=" : L" -OVERRIDELANGUAGE=") + std::wstring(language.begin(), language.end());
}

wchar_t const* GameFolderName(int game) {
    return game == 2 ? L"ME2" : game == 3 ? L"ME3" : L"ME1";
}

wchar_t const* GameExeName(int game) {
    return game == 2 ? L"MassEffect2.exe" : game == 3 ? L"MassEffect3.exe" : L"MassEffect1.exe";
}

std::wstring SteamBootArgs(int game) {
    return L"-applaunch 1328670 -game " + std::to_wstring(game == 2 || game == 3 ? game : 1) + L" -autoterminate";
}

LauncherBoot ParseLauncherArgs(std::vector<std::wstring> const& args) {
    LauncherBoot boot;
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::wstring const a = Lower(args[i]);
        if (a == L"-autoterminate") {
            boot.autoTerminate = true;
        } else if (a == L"-game" && i + 1 < args.size()) {
            if (auto const n = GameNumber(args[i + 1]); n && *n <= 3) {
                boot.game = n;
                ++i;
            }
        } else if (a.rfind(L"-game=", 0) == 0) {
            if (auto const n = GameNumber(a.substr(6)); n && *n <= 3) {
                boot.game = n;
            }
        }
    }
    return boot;
}

} // namespace mevr::install::launch
