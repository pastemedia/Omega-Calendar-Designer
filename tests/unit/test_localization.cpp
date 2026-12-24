#include "localization/locale.hpp"
#include "localization/mayek_script.hpp"
#include "test_harness.hpp"

using namespace omega::localization;

OMEGA_TEST(LANG_02_numeral_scripts) {
    CHECK(formatNumerals("0123456789", NumeralScript::Latin) == "0123456789");
    CHECK(formatNumerals("2027", NumeralScript::MeiteiMayek) == "\xEA\xAF\xB2\xEA\xAF\xB0\xEA\xAF\xB2\xEA\xAF\xB7");
    CHECK(formatNumerals("2027", NumeralScript::Bengali) == "\xE0\xA7\xA8\xE0\xA7\xA6\xE0\xA7\xA8\xE0\xA7\xAD");
    CHECK(formatNumerals("2027", NumeralScript::Devanagari) == "\xE0\xA5\xA8\xE0\xA5\xA6\xE0\xA5\xA8\xE0\xA5\xAD");
}

OMEGA_TEST(LANG_dictionary_missing_keys) {
    Dictionary dict;
    std::string err;
    CHECK(dict.loadFromJsonString(R"({"locale":"en","entries":{"month.1":"January"}})", err));
    CHECK(dict.lookup("month.1") == "January");
    auto missing = dict.missingKeys({"month.1", "month.2"});
    CHECK(missing.size() == 1);
    CHECK(missing[0] == "month.2");
}

OMEGA_TEST(LOC_mayek_script_bidirectional_and_latin) {
    // Common Bengali -> Meitei Mayek vectors (from Manipuri-AI/training/test_mayekscript.py)
    CHECK(bengaliToMayek("অহিংগী মমি").text == "ꯑꯍꯤꯡꯒꯤ ꯃꯃꯤ");
    CHECK(bengaliToMayek("ঐ অমসুং নং").text == "ꯑꯩ ꯑꯃꯁꯨꯡ ꯅꯪ");
    CHECK(bengaliToMayek("ইম্ফাল তোম্বা মহাক্কী").text == "ꯏꯝꯐꯥꯜ ꯇꯣꯝꯕꯥ ꯃꯍꯥꯛꯀꯤ");
    CHECK(bengaliToMayek("খুৎ লৈবা ময়েক").text == "ꯈꯨꯠ ꯂꯩꯕꯥ ꯃꯌꯦꯛ");
    CHECK(bengaliToMayek("কন্নবা লাকখি").text == "ꯀꯟꯅꯕꯥ ꯂꯥꯛꯈꯤ");
    CHECK(bengaliToMayek("A5 ১২।\nꯀ?").text == "A5 ꯱꯲꯫\nꯀ?");

    // Vocalic r matra
    CHECK(bengaliToMayek("বৃটিশ").text == "ꯕ꯭ꯔꯤꯇꯤꯁ");
    CHECK(bengaliToMayek("পৃথিবী").text == "ꯄ꯭ꯔꯤꯊꯤꯕꯤ");
    CHECK(bengaliToMayek("কৃষ্টি").text == "ꯀ꯭ꯔꯤꯁ꯭ꯇꯤ");

    // Meitei Mayek -> Bengali + round-trip
    struct Pair { const char* mayek; const char* beng; };
    const Pair roundTrips[] = {
        {"ꯑꯩ ꯑꯃꯁꯨꯡ ꯅꯪ", "ঐ অমসুং নং"},
        {"ꯏꯝꯐꯥꯜ ꯇꯣꯝꯕꯥ", "ইম্ফাল তোম্বা"},
        {"ꯀꯟꯅꯕꯥ ꯂꯥꯛꯈꯤ", "কন্নবা লাকখি"},
        {"ꯈꯨꯠ ꯂꯩꯕꯥ", "খুৎ লৈবা"},
        {"ꯃꯅꯤꯄꯨꯔ ꯃꯩꯇꯩꯂꯣꯟ", "মণিপুর মৈতৈলোন"},
        {"ꯁꯤꯁ꯭ꯇꯦꯝ ꯱꯲꯫", "সিস্তেম ১২।"},
        {"ꯑꯥ ꯑꯦ ꯑꯩ ꯑꯣ ꯑꯧ", "আ এ ঐ ও ঔ"}
    };
    for (const auto& p : roundTrips) {
        auto got = mayekToBengali(p.mayek);
        CHECK(got.text == p.beng);
        CHECK(got.flags.empty());
        CHECK(bengaliToMayek(got.text).text == p.mayek);
    }

    // Detection, auto, and swap
    CHECK(detectScript("ঐ অমসুং নং") == ScriptKind::Bengali);
    CHECK(detectScript("ꯑꯩ ꯑꯃꯁꯨꯡ ꯅꯪ") == ScriptKind::MeiteiMayek);
    CHECK(detectScript("ঐ ꯑꯩ") == ScriptKind::Mixed);
    CHECK(detectScript("Hello 123") == ScriptKind::Other);
    CHECK(autoConvertScript("ঐ অমসুং নং").text == "ꯑꯩ ꯑꯃꯁꯨꯡ ꯅꯪ");
    CHECK(autoConvertScript("ꯑꯩ ꯑꯃꯁꯨꯡ ꯅꯪ").text == "ঐ অমসুং নং");
    CHECK(swapScripts("ঐ = ꯑꯩ").text == "ꯑꯩ = ঐ");

    // Latin -> Meitei Mayek vectors
    CHECK(latinToMayek("meiteilon") == "ꯃꯩꯇꯩꯂꯣꯟ");
    CHECK(latinToMayek("meitei mayek") == "ꯃꯩꯇꯩ ꯃꯌꯦꯛ");
    CHECK(latinToMayek("imphaal") == "ꯏꯝꯐꯥꯜ");
    CHECK(latinToMayek("kangleipaak") == "ꯀꯪꯂꯩꯄꯥꯛ");
    CHECK(latinToMayek("eikhoigi") == "ꯑꯩꯈꯣꯏꯒꯤ");
    CHECK(latinToMayek("khwaidagi") == "ꯈ꯭ꯋꯥꯏꯗꯒꯤ");
    CHECK(latinToMayek("khurumjari") == "ꯈꯨꯔꯨꯝꯖꯔꯤ");
    CHECK(latinToMayek("paatra") == "ꯄꯥꯇ꯭ꯔ");
    CHECK(latinToMayek("baakya") == "ꯕꯥꯀ꯭ꯌ");
    CHECK(latinToMayek("chakkouba") == "ꯆꯛꯀꯧꯕ");
    CHECK(latinToMayek("chaakkouba") == "ꯆꯥꯛꯀꯧꯕ");
    CHECK(latinToMayek("3.14") == "꯳.꯱꯴");
    CHECK(latinToMayek("meiteilon.org") == "ꯃꯩꯇꯩꯂꯣꯟ.ꯑꯣꯔꯒ");
    CHECK(latinToMayek("wait...") == "ꯋꯥꯏꯠ...");
    CHECK(latinToMayek("eikhoigi. nanggi.") == "ꯑꯩꯈꯣꯏꯒꯤ꯫ ꯅꯪꯒꯤ꯫");
    CHECK(latinToMayek("manipur 1992.", false, true) == "ꯃꯅꯤꯄꯨꯔ 1992꯫");
    CHECK(latinToMayek("eikhoigi.", true, false) == "ꯑꯩꯈꯣꯏꯒꯤ.");
    CHECK(autoConvertScript("khurumjari.").text == "ꯈꯨꯔꯨꯝꯖꯔꯤ꯫");
}
