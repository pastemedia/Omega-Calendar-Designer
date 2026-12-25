#pragma once

#include "localization/locale.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace omega::localization {

enum class ScriptKind {
    Other,
    Bengali,
    MeiteiMayek,
    Mixed
};

struct ScriptConvertResult {
    std::string text;
    std::vector<std::string> flags;
};

ScriptKind detectScript(std::string_view utf8);
ScriptConvertResult bengaliToMayek(std::string_view utf8);
ScriptConvertResult mayekToBengali(std::string_view utf8);
std::string latinToMayek(std::string_view utf8, bool convertDigits = true, bool convertPeriod = true);
std::string mayekToLatin(std::string_view utf8);
// Converts Manipuri / Thaban calendar strings (lunar months, days, weekdays, numerals, general words)
// seamlessly in any direction among LocaleId::MniMtei (Meitei Mayek), LocaleId::MniBeng (Bengali), and LocaleId::En (English).
std::string convertManipuriScript(std::string_view utf8, LocaleId targetScript);
ScriptConvertResult autoConvertScript(std::string_view utf8);
ScriptConvertResult swapScripts(std::string_view utf8);

} // namespace omega::localization
