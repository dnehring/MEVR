// SPDX-License-Identifier: MIT
// Offline tests for the language catalogs (core/I18n, docs/systems/localization.md): .po parsing (continuations,
// escapes, contexts, plurals, fuzzy and empty entries), the plural rules, the game's language from its command line,
// the markup lookup's whitespace and the formatting fallbacks.

#include "core/I18n.hpp"

#include <cstdio>
#include <memory>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/I18nTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace i18n = mevr::i18n;

constexpr char kPo[] =
    "\xEF\xBB\xBF# A comment\n"
    "msgid \"\"\n"
    "msgstr \"\"\n"
    "\"Language: it\\n\"\n"
    "\n"
    "msgid \"Calibrate again\"\n"
    "msgstr \"Calibra di nuovo\"\n"
    "\n"
    "#: assets/menu/main.rml:12\n"
    "msgid \"\"\n"
    "\"Body &amp; \"\n"
    "\"calibration\"\n"
    "msgstr \"Corpo &amp; calibrazione\"\n"
    "\n"
    "msgctxt \"switch\"\n"
    "msgid \"On\"\n"
    "msgstr \"Attivo\"\n"
    "\n"
    "msgid \"Quote \\\"me\\\"\\n\"\n"
    "msgstr \"Cita \\\"me\\\"\\n\"\n"
    "\n"
    "#, fuzzy\n"
    "msgid \"Resume\"\n"
    "msgstr \"Riprendi\"\n"
    "\n"
    "msgid \"Untranslated\"\n"
    "msgstr \"\"\n"
    "\n"
    "msgid \"The barrel points {0:.0f}\xC2\xB0 below\"\n"
    "msgstr \"La canna punta {0:.0f}\xC2\xB0 sotto\"\n"
    "\n"
    "msgid \"Broken {0}\"\n"
    "msgstr \"Rotto {0\"\n"
    "\n"
    "msgid \"{0} scene\"\n"
    "msgid_plural \"{0} scenes\"\n"
    "msgstr[0] \"{0} scena\"\n"
    "msgstr[1] \"{0} scene\"\n";

void TestParse() {
    i18n::Catalog const c = i18n::Catalog::Parse(kPo, "it");
    CHECK(c.Errors() == 0);
    CHECK(c.Size() == 7);  // the header, the fuzzy and the untranslated entry are left out
    CHECK(c.Find("Calibrate again") && *c.Find("Calibrate again") == "Calibra di nuovo");
    CHECK(c.Find("Body &amp; calibration") && *c.Find("Body &amp; calibration") == "Corpo &amp; calibrazione");
    CHECK(c.Find("On") == nullptr && c.Find("On", "switch") && *c.Find("On", "switch") == "Attivo");
    CHECK(c.Find("Quote \"me\"\n") && *c.Find("Quote \"me\"\n") == "Cita \"me\"\n");
    CHECK(c.Find("Resume") == nullptr);
    CHECK(c.Find("Untranslated") == nullptr);
    CHECK(c.FindPlural("{0} scene", 1) && *c.FindPlural("{0} scene", 1) == "{0} scene");
    CHECK(c.FindPlural("{0} scene", 2) == nullptr);
    CHECK(i18n::Catalog::Parse("msgid \"a\"\nbogus line\nmsgstr \"b\"\n", "it").Errors() == 1);
}

void TestLookups() {
    i18n::Select(std::make_shared<i18n::Catalog const>(i18n::Catalog::Parse(kPo, "it")));
    CHECK(i18n::Current() == "it");
    CHECK(i18n::Tr("Calibrate again") == "Calibra di nuovo");
    CHECK(i18n::Tr("Not in it") == "Not in it");
    CHECK(i18n::TrC("switch", "On") == "Attivo" && i18n::Tr("On") == "On");
    CHECK(i18n::TrF("The barrel points {0:.0f}\xC2\xB0 below", 12.4f) == "La canna punta 12\xC2\xB0 sotto");
    CHECK(i18n::TrF("Broken {0}", 3) == "Broken 3");  // a translation that doesn't format: the English one
    CHECK(i18n::TrN(1, "{0} scene", "{0} scenes") == "1 scena");
    CHECK(i18n::TrN(4, "{0} scene", "{0} scenes") == "4 scene");

    std::string out;
    CHECK(i18n::TranslateMarkup("\n\t\tBody &amp;\n\t\tcalibration ", out) && out == " Corpo &amp; calibrazione ");
    CHECK(i18n::TranslateMarkup("Calibrate again", out) && out == "Calibra di nuovo");
    CHECK(!i18n::TranslateMarkup("{{chip_headset}}", out) && out == "{{chip_headset}}");
    CHECK(!i18n::TranslateMarkup("   ", out) && out == "   ");

    i18n::Select(nullptr);
    CHECK(i18n::Current() == "en");
    CHECK(i18n::Tr("Calibrate again") == "Calibrate again");
    CHECK(i18n::TrN(1, "{0} scene", "{0} scenes") == "1 scene" && i18n::TrN(2, "{0} scene", "{0} scenes") == "2 scenes");
    CHECK(!i18n::TranslateMarkup("Calibrate again", out) && out == "Calibrate again");
}

void TestPlurals() {
    CHECK(i18n::PluralForm("it", 1) == 0 && i18n::PluralForm("it", 0) == 1 && i18n::PluralForm("de", 2) == 1);
    CHECK(i18n::PluralForm("fr", 0) == 0 && i18n::PluralForm("fr", 1) == 0 && i18n::PluralForm("fr", 2) == 1);
    CHECK(i18n::PluralForm("ru", 1) == 0 && i18n::PluralForm("ru", 3) == 1 && i18n::PluralForm("ru", 5) == 2);
    CHECK(i18n::PluralForm("ru", 11) == 2 && i18n::PluralForm("ru", 21) == 0 && i18n::PluralForm("ru", 22) == 1);
    CHECK(i18n::PluralForm("pl", 1) == 0 && i18n::PluralForm("pl", 2) == 1 && i18n::PluralForm("pl", 12) == 2);
    CHECK(i18n::PluralForm("pl", 21) == 2 && i18n::PluralForm("pl", 22) == 1);
    CHECK(i18n::PluralForm("zh", 5) == 0);
}

void TestLanguage() {
    CHECK(i18n::FromGameCode("ITA") == "it" && i18n::FromGameCode("ite") == "it" && i18n::FromGameCode("IE") == "it");
    CHECK(i18n::FromGameCode("ESN") == "es" && i18n::FromGameCode("FE") == "fr" && i18n::FromGameCode("GE") == "de");
    CHECK(i18n::FromGameCode("INT") == "en" && i18n::FromGameCode("XYZ").empty());
    CHECK(i18n::FromGameCode("RUS").empty());  // not offered (yet)
    CHECK(i18n::FromGameCommandLine(L"\"C:\\ME2\\MassEffect2.exe\" -NoHomeDir -locale {locale} -Subtitles 20 -OVERRIDELANGUAGE=ITA") == "it");
    CHECK(i18n::FromGameCommandLine(L"MassEffect3.exe -Subtitles 20 -language=DEE") == "de");
    CHECK(i18n::FromGameCommandLine(L"MassEffect1.exe -OVERRIDELANGUAGE=IE -foo") == "it");
    CHECK(i18n::FromGameCommandLine(L"MassEffect1.exe -NoHomeDir").empty());
    CHECK(i18n::FromLocaleName("it-IT") == "it" && i18n::FromLocaleName("es_MX") == "es" && i18n::FromLocaleName("pt-BR").empty());
    CHECK(i18n::Resolve("auto", L"x.exe -OVERRIDELANGUAGE=FRA", "de-DE") == "fr");
    CHECK(i18n::Resolve("", L"x.exe", "de-DE") == "de");
    CHECK(i18n::Resolve("auto", L"x.exe", "ko-KR") == "en");
    CHECK(i18n::Resolve("IT", L"x.exe -OVERRIDELANGUAGE=FRA", "de-DE") == "it");
    CHECK(i18n::Resolve("klingon", L"x.exe", "de-DE") == "en");
    CHECK(i18n::Collapse("  a \n b\t") == "a b");
    // RmlUi's uppercase is ASCII-only: ours for the rest (umlauts, accents, œ, ł, Cyrillic; ß stays, × too).
    CHECK(i18n::UpperUtf8("Spielmen\xC3\xBC") == "SPIELMEN\xC3\x9C");
    CHECK(i18n::UpperUtf8("cos\xC3\xAC \xC3\xA8 \xC3\xA7" "a \xC5\x93uvre") == "COS\xC3\x8C \xC3\x88 \xC3\x87" "A \xC5\x92UVRE");
    CHECK(i18n::UpperUtf8("\xC5\x82\xC3\xB3\xC5\xBA") == "\xC5\x81\xC3\x93\xC5\xB9");
    CHECK(i18n::UpperUtf8("\xD0\xBC\xD0\xB5\xD0\xBD\xD1\x8E") == "\xD0\x9C\xD0\x95\xD0\x9D\xD0\xAE");
    CHECK(i18n::UpperUtf8("Stra\xC3\x9F" "e 3\xC3\x97" "4") == "STRA\xC3\x9F" "E 3\xC3\x97" "4");
    CHECK(i18n::HasNonAscii("caf\xC3\xA9") && !i18n::HasNonAscii("cafe"));
}

} // namespace

int RunI18nTests() {
    TestParse();
    TestLookups();
    TestPlurals();
    TestLanguage();
    return gFailures;
}
