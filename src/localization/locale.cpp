#include "localization/locale.hpp"

#include "core/json.hpp"

namespace omega::localization {

std::string toBcp47(LocaleId id) {
    switch (id) {
        case LocaleId::En: return "en";
        case LocaleId::MniMtei: return "mni-Mtei";
        case LocaleId::MniBeng: return "mni-Beng";
        case LocaleId::HiDeva: return "hi-Deva";
    }
    return "en";
}

std::string formatNumerals(std::string_view input, NumeralScript script) {
    if (script == NumeralScript::Latin) {
        return std::string(input);
    }

    static constexpr const char* kMtei[10] = {
        "\xEA\xAF\xB0", "\xEA\xAF\xB1", "\xEA\xAF\xB2", "\xEA\xAF\xB3", "\xEA\xAF\xB4",
        "\xEA\xAF\xB5", "\xEA\xAF\xB6", "\xEA\xAF\xB7", "\xEA\xAF\xB8", "\xEA\xAF\xB9"
    }; // U+ABF0..U+ABF9
    static constexpr const char* kBeng[10] = {
        "\xE0\xA7\xA6", "\xE0\xA7\xA7", "\xE0\xA7\xA8", "\xE0\xA7\xA9", "\xE0\xA7\xAA",
        "\xE0\xA7\xAB", "\xE0\xA7\xAC", "\xE0\xA7\xAD", "\xE0\xA7\xAE", "\xE0\xA7\xAF"
    }; // U+09E6..U+09EF
    static constexpr const char* kDeva[10] = {
        "\xE0\xA5\xA6", "\xE0\xA5\xA7", "\xE0\xA5\xA8", "\xE0\xA5\xA9", "\xE0\xA5\xAA",
        "\xE0\xA5\xAB", "\xE0\xA5\xAC", "\xE0\xA5\xAD", "\xE0\xA5\xAE", "\xE0\xA5\xAF"
    }; // U+0966..U+096F

    const char* const* table = kMtei;
    if (script == NumeralScript::Bengali) table = kBeng;
    else if (script == NumeralScript::Devanagari) table = kDeva;

    std::string out;
    out.reserve(input.size() * 3);
    for (char c : input) {
        if (c >= '0' && c <= '9') {
            out += table[c - '0'];
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string formatInt(int value, NumeralScript script) {
    return formatNumerals(std::to_string(value), script);
}

bool Dictionary::loadFromJsonString(std::string_view jsonText, std::string& errorOut) {
    auto res = core::parseJson(jsonText);
    if (!res.ok() || !res.value->isObject()) {
        errorOut = res.ok() ? "Dictionary root must be a JSON object" : res.error;
        return false;
    }
    const auto& root = res.value->asObject();
    if (auto it = root.find("locale"); it != root.end() && it->second.isString()) {
        locale = it->second.asString();
    }
    entries.clear();
    if (auto it = root.find("entries"); it != root.end() && it->second.isObject()) {
        for (const auto& [k, v] : it->second.asObject()) {
            if (v.isString()) entries[k] = v.asString();
        }
    } else {
        for (const auto& [k, v] : root) {
            if (k != "locale" && v.isString()) entries[k] = v.asString();
        }
    }
    return true;
}

std::string Dictionary::lookup(const std::string& key, const std::string& fallback) const {
    auto it = entries.find(key);
    return it != entries.end() ? it->second : fallback;
}

bool Dictionary::hasKey(const std::string& key) const {
    return entries.find(key) != entries.end();
}

std::vector<std::string> Dictionary::missingKeys(const std::vector<std::string>& requiredKeys) const {
    std::vector<std::string> missing;
    for (const auto& k : requiredKeys) {
        if (!hasKey(k)) missing.push_back(k);
    }
    return missing;
}

} // namespace omega::localization
