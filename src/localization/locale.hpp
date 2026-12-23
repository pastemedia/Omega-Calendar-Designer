#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace omega::localization {

enum class LocaleId {
    En,
    MniMtei,
    MniBeng,
    HiDeva
};

enum class NumeralScript {
    Latin,       // 0-9
    MeiteiMayek, // ꯰-꯹
    Bengali,     // ০-৯
    Devanagari   // ०-९
};

std::string toBcp47(LocaleId id);
std::string formatNumerals(std::string_view asciiDigits, NumeralScript script);
std::string formatInt(int value, NumeralScript script);

class Dictionary {
public:
    bool loadFromJsonString(std::string_view jsonText, std::string& errorOut);
    std::string lookup(const std::string& key, const std::string& fallback = "") const;
    bool hasKey(const std::string& key) const;
    std::vector<std::string> missingKeys(const std::vector<std::string>& requiredKeys) const;

    std::string locale;
    std::map<std::string, std::string> entries;
};

} // namespace omega::localization
