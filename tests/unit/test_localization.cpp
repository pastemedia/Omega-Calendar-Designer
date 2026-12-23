#include "localization/locale.hpp"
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
