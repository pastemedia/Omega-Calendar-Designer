#pragma once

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
ScriptConvertResult autoConvertScript(std::string_view utf8);
ScriptConvertResult swapScripts(std::string_view utf8);

} // namespace omega::localization
