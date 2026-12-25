#include "localization/mayek_script.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace omega::localization {
namespace {

// Minimal UTF-8 decode/encode helpers (zero external dependencies).
uint32_t nextCodepoint(std::string_view s, size_t& i) {
    unsigned char b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
        ++i;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint32_t cp = ((b0 & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return cp;
    }
    if ((b0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint32_t cp = ((b0 & 0x0F) << 12) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return cp;
    }
    if ((b0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint32_t cp = ((b0 & 0x07) << 18) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                      ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return cp;
    }
    ++i;
    return b0;
}

std::vector<uint32_t> decodeUtf8(std::string_view s) {
    std::vector<uint32_t> cps;
    cps.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        cps.push_back(nextCodepoint(s, i));
    }
    return cps;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string encodeUtf8(const std::vector<uint32_t>& cps) {
    std::string out;
    out.reserve(cps.size() * 3);
    for (uint32_t cp : cps) appendUtf8(out, cp);
    return out;
}

bool isBengaliWordChar(uint32_t cp) {
    return (cp >= 0x0980 && cp <= 0x09E3) || cp == 0x09F0 || cp == 0x09F1;
}

bool isMayekWordChar(uint32_t cp) {
    return (cp >= 0xABC0 && cp <= 0xABEA) || cp == 0xABED;
}

// Normalize decomposed Bengali nukta letters (U+09AF/A1/A2 + U+09BC) and
// precomposed forms (U+09DF/DC/DD) to base letters inside Bengali runs.
std::vector<uint32_t> normalizeBengaliRun(const std::vector<uint32_t>& cps) {
    std::vector<uint32_t> out;
    out.reserve(cps.size());
    for (size_t i = 0; i < cps.size(); ++i) {
        uint32_t c = cps[i];
        uint32_t nxt = (i + 1 < cps.size()) ? cps[i + 1] : 0;
        if (c == 0x09AF && nxt == 0x09BC) { // য় -> য
            out.push_back(0x09AF);
            ++i;
        } else if (c == 0x09DF) { // য় -> য
            out.push_back(0x09AF);
        } else if (c == 0x09A1 && nxt == 0x09BC) { // ড় -> র
            out.push_back(0x09B0);
            ++i;
        } else if (c == 0x09DC) { // ড় -> র
            out.push_back(0x09B0);
        } else if (c == 0x09A2 && nxt == 0x09BC) { // ঢ় -> র
            out.push_back(0x09B0);
            ++i;
        } else if (c == 0x09DD) { // ঢ় -> র
            out.push_back(0x09B0);
        } else {
            out.push_back(c);
        }
    }
    return out;
}

// NFC-equivalent normalization for lookup keys (composes Bengali nukta forms).
std::string normalizeForKey(const std::vector<uint32_t>& cps) {
    std::vector<uint32_t> out;
    out.reserve(cps.size());
    for (size_t i = 0; i < cps.size(); ++i) {
        uint32_t c = cps[i];
        uint32_t nxt = (i + 1 < cps.size()) ? cps[i + 1] : 0;
        if (c == 0x09DF) {
            out.push_back(0x09AF);
            out.push_back(0x09BC);
        } else if (c == 0x09DC) {
            out.push_back(0x09A1);
            out.push_back(0x09BC);
        } else if (c == 0x09DD) {
            out.push_back(0x09A2);
            out.push_back(0x09BC);
        } else {
            (void)nxt;
            out.push_back(c);
        }
    }
    return encodeUtf8(out);
}

const std::unordered_map<uint32_t, std::string>& bengBaseMap() {
    static const std::unordered_map<uint32_t, std::string> m = []() {
        auto src = decodeUtf8("কখগঘঙচছজঝঞটঠডঢণতথদধনপফবভমযরলশষসহৰৱ");
        std::vector<std::string> dst = {
            "ꯀ","ꯈ","ꯒ","ꯘ","ꯉ","ꯆ","ꯆ","ꯖ","ꯓ","ꯅ",
            "ꯇ","ꯊ","ꯗ","ꯙ","ꯅ","ꯇ","ꯊ","ꯗ","ꯙ","ꯅ",
            "ꯄ","ꯐ","ꯕ","ꯚ","ꯃ","ꯌ","ꯔ","ꯂ","ꯁ","ꯁ",
            "ꯁ","ꯍ","ꯔ","ꯋ"
        };
        std::unordered_map<uint32_t, std::string> out;
        for (size_t i = 0; i < src.size() && i < dst.size(); ++i) out[src[i]] = dst[i];
        return out;
    }();
    return m;
}

const std::unordered_map<uint32_t, uint32_t>& bengFinalMap() {
    static const std::unordered_map<uint32_t, uint32_t> m = []() {
        auto src = decodeUtf8("কলমপনতটঙ");
        auto dst = decodeUtf8("ꯛꯜꯝꯞꯟꯠꯠꯡ");
        std::unordered_map<uint32_t, uint32_t> out;
        for (size_t i = 0; i < src.size() && i < dst.size(); ++i) out[src[i]] = dst[i];
        return out;
    }();
    return m;
}

const std::unordered_set<uint32_t>& finalValues() {
    static const std::unordered_set<uint32_t> s = []() {
        auto dst = decodeUtf8("ꯛꯜꯝꯞꯟꯠꯡ");
        return std::unordered_set<uint32_t>(dst.begin(), dst.end());
    }();
    return s;
}

const std::unordered_set<std::string>& bengSuffixes() {
    static const std::unordered_set<std::string> s = {
        "বা", "পা", "দা", "গী", "কি", "না", "গি", "খি", "লখি", "লে", "লি", "কনি"
    };
    return s;
}

const std::unordered_map<uint32_t, std::string>& bengSignMap() {
    static const std::unordered_map<uint32_t, std::string> m = {
        {0x09BE, "ꯥ"}, // া
        {0x09BF, "ꯤ"}, // ি
        {0x09C0, "ꯤ"}, // ী
        {0x09C1, "ꯨ"}, // ু
        {0x09C2, "ꯨ"}, // ূ
        {0x09C7, "ꯦ"}, // ে
        {0x09C8, "ꯩ"}, // ৈ
        {0x09CB, "ꯣ"}, // ো
        {0x09CC, "ꯧ"}, // ৌ
        {0x09C3, "꯭ꯔꯤ"} // ৃ
    };
    return m;
}

const std::unordered_map<uint32_t, std::string>& bengOtherMap() {
    static const std::unordered_map<uint32_t, std::string> m = {
        {0x0985, "ꯑ"},   // অ
        {0x0986, "ꯑꯥ"},  // আ
        {0x0987, "ꯏ"},   // ই
        {0x0988, "ꯏ"},   // ঈ
        {0x0989, "ꯎ"},   // উ
        {0x098A, "ꯎ"},   // ঊ
        {0x098B, "ꯔꯤ"},  // ঋ
        {0x098F, "ꯑꯦ"},  // এ
        {0x0990, "ꯑꯩ"},  // ঐ
        {0x0993, "ꯑꯣ"},  // ও
        {0x0994, "ꯑꯧ"},  // ঔ
        {0x09CE, "ꯠ"},   // ৎ
        {0x0982, "ꯡ"}    // ং
    };
    return m;
}

const std::unordered_map<uint32_t, uint32_t>& mayekBaseMap() {
    static const std::unordered_map<uint32_t, uint32_t> m = []() {
        auto src = decodeUtf8("ꯀꯁꯂꯃꯄꯅꯆꯇꯈꯉꯊꯋꯌꯍꯎꯏꯐꯑꯒꯓꯔꯕꯖꯗꯘꯙꯚ");
        auto dst = decodeUtf8("কসলমপনচতখঙথৱযহউইফঅগঝরবজদঘধভ");
        std::unordered_map<uint32_t, uint32_t> out;
        for (size_t i = 0; i < src.size() && i < dst.size(); ++i) out[src[i]] = dst[i];
        return out;
    }();
    return m;
}

const std::unordered_map<uint32_t, uint32_t>& mayekFinalMap() {
    static const std::unordered_map<uint32_t, uint32_t> m = []() {
        auto src = decodeUtf8("ꯛꯜꯝꯞꯟꯠꯡꯢ");
        auto dst = decodeUtf8("কলমপনতংই");
        std::unordered_map<uint32_t, uint32_t> out;
        for (size_t i = 0; i < src.size() && i < dst.size(); ++i) out[src[i]] = dst[i];
        return out;
    }();
    return m;
}

const std::unordered_map<uint32_t, uint32_t>& mayekSignMap() {
    static const std::unordered_map<uint32_t, uint32_t> m = []() {
        auto src = decodeUtf8("ꯣꯤꯥꯦꯧꯨꯩꯪ");
        auto dst = decodeUtf8("োিােৌুৈং");
        std::unordered_map<uint32_t, uint32_t> out;
        for (size_t i = 0; i < src.size() && i < dst.size(); ++i) out[src[i]] = dst[i];
        return out;
    }();
    return m;
}

const std::unordered_map<uint32_t, uint32_t>& mayekAtiyaMap() {
    static const std::unordered_map<uint32_t, uint32_t> m = {
        {0xABE5, 0x0986}, // ꯥ -> আ
        {0xABE6, 0x098F}, // ꯦ -> এ
        {0xABE9, 0x0990}, // ꯩ -> ঐ
        {0xABE3, 0x0993}, // ꯣ -> ও
        {0xABE7, 0x0994}  // ꯧ -> ঔ
    };
    return m;
}

bool needsViramaCluster(uint32_t prevFinal, uint32_t nextCp) {
    switch (prevFinal) {
        case 0xABDB: // ꯛ
            return nextCp == 0xABC0; // ꯀ
        case 0xABDC: // ꯜ
            return nextCp == 0xABC2; // ꯂ
        case 0xABDD: // ꯝ
            return nextCp == 0xABC4 || nextCp == 0xABD0 || nextCp == 0xABD5 ||
                   nextCp == 0xABDA || nextCp == 0xABC3; // ꯄꯐꯕꯚꯃ
        case 0xABDE: // ꯞ
            return nextCp == 0xABC4; // ꯄ
        case 0xABDF: // ꯟ
            return nextCp == 0xABC7 || nextCp == 0xABCA || nextCp == 0xABD7 ||
                   nextCp == 0xABD9 || nextCp == 0xABC5; // ꯇꯊꯗꯙꯅ
        case 0xABE0: // ꯠ
            return nextCp == 0xABC7; // ꯇ
        default:
            return false;
    }
}

uint32_t mapBengPunctToMayek(uint32_t cp) {
    if (cp >= 0x09E6 && cp <= 0x09EF) return 0xABF0 + (cp - 0x09E6); // ০-৯ -> ꯰-꯹
    if (cp == 0x0964) return 0xABEB; // । -> ꯫
    if (cp == 0x0965) return 0xABEC; // ॥ -> ꯬
    return cp;
}

uint32_t mapMayekPunctToBeng(uint32_t cp) {
    if (cp >= 0xABF0 && cp <= 0xABF9) return 0x09E6 + (cp - 0xABF0); // ꯰-꯹ -> ০-৯
    if (cp == 0xABEB) return 0x0964; // ꯫ -> ।
    if (cp == 0xABEC) return 0x0965; // ꯬ -> ॥
    return cp;
}

const std::vector<std::pair<std::string, std::string>>& baseLexiconPairs() {
    static const std::vector<std::pair<std::string, std::string>> pairs = {
        {"ডাঃ", "ꯗꯥ."},
        {"অমগী", "ꯑꯃꯒꯤ"},
        {"অমনা", "ꯑꯃꯅꯥ"},
        {"অমদা", "ꯑꯃꯗꯥ"},
        {"অমনি", "ꯑꯃꯅꯤ"},
        {"মনিপুরগী", "ꯃꯅꯤꯄꯨꯔꯒꯤ"},
        {"ঐ", "ꯑꯩ"},
        {"সিস্তেম", "ꯁꯤꯁ꯭ꯇꯦꯝ"},
        {"মৈতৈলোন", "ꯃꯩꯇꯩꯂꯣꯟ"},
        {"মণিপুর", "ꯃꯅꯤꯄꯨꯔ"},
        {"মনিপুর", "ꯃꯅꯤꯄꯨꯔ"},
        {"হায়খি", "ꯍꯥꯏꯈꯤ"},
        {"খংবা", "ꯈꯪꯕꯥ"},
        {"নং", "ꯅꯪ"},
        {"ফীদবেক", "ꯐꯤꯗꯕꯦꯛ"}
    };
    return pairs;
}

const std::unordered_map<std::string, std::string>& bengToMayekLexicon() {
    static const std::unordered_map<std::string, std::string> lex = []() {
        std::unordered_map<std::string, std::string> out;
        for (const auto& [b, m] : baseLexiconPairs()) {
            out[normalizeForKey(decodeUtf8(b))] = m;
        }
        return out;
    }();
    return lex;
}

const std::unordered_map<std::string, std::string>& mayekToBengLexicon() {
    static const std::unordered_map<std::string, std::string> lex = []() {
        std::unordered_map<std::string, std::string> out;
        for (const auto& [b, m] : baseLexiconPairs()) {
            auto mCps = decodeUtf8(m);
            bool allMayek = !mCps.empty() && std::all_of(mCps.begin(), mCps.end(), isMayekWordChar);
            if (allMayek && out.find(m) == out.end()) {
                out[m] = normalizeForKey(decodeUtf8(b));
            }
        }
        return out;
    }();
    return lex;
}

std::string wordDraftBengToMayek(const std::vector<uint32_t>& rawWord, std::set<std::string>& flags) {
    auto word = normalizeBengaliRun(rawWord);
    const auto& base = bengBaseMap();
    const auto& fin = bengFinalMap();
    const auto& finVals = finalValues();
    const auto& suffixes = bengSuffixes();
    const auto& signs = bengSignMap();
    const auto& other = bengOtherMap();

    std::string out;
    uint32_t lastOutCp = 0;
    for (size_t i = 0; i < word.size(); ++i) {
        uint32_t c = word[i];
        std::string afterStr = (i + 1 < word.size())
                                   ? encodeUtf8(std::vector<uint32_t>(word.begin() + static_cast<ptrdiff_t>(i + 1), word.end()))
                                   : std::string{};
        uint32_t afterFirst = (i + 1 < word.size()) ? word[i + 1] : 0;
        uint32_t prev = (i > 0) ? word[i - 1] : 0;

        auto bi = base.find(c);
        if (bi != base.end()) {
            auto fi = fin.find(c);
            if (fi != fin.end() && i > 0 && (afterStr.empty() || afterFirst == 0x09CD)) {
                appendUtf8(out, fi->second);
                lastOutCp = fi->second;
            } else if (fi != fin.end() && i > 0 && prev != 0x09CD && suffixes.count(afterStr) > 0) {
                appendUtf8(out, fi->second);
                lastOutCp = fi->second;
                flags.insert("possible-suffix");
            } else {
                out += bi->second;
                auto dc = decodeUtf8(bi->second);
                lastOutCp = dc.empty() ? 0 : dc.back();
            }
        } else if (c == 0x09CD && i > 0 && base.count(prev) > 0) {
            if (finVals.count(lastOutCp) == 0) {
                appendUtf8(out, 0xABED); // ꯭
                lastOutCp = 0xABED;
            }
        } else if (i > 0 && base.count(prev) > 0 && signs.count(c) > 0) {
            const std::string& rep = signs.at(c);
            out += rep;
            auto dc = decodeUtf8(rep);
            lastOutCp = dc.empty() ? 0 : dc.back();
        } else if (other.count(c) > 0) {
            if (c == 0x0982) flags.insert("nasal");
            const std::string& rep = other.at(c);
            out += rep;
            auto dc = decodeUtf8(rep);
            lastOutCp = dc.empty() ? 0 : dc.back();
        } else {
            flags.insert("unresolved");
            appendUtf8(out, c);
            lastOutCp = c;
        }
    }
    return out;
}

std::string wordDraftMayekToBeng(const std::vector<uint32_t>& word, std::set<std::string>& flags) {
    const auto& base = mayekBaseMap();
    const auto& fin = mayekFinalMap();
    const auto& signs = mayekSignMap();
    const auto& atiya = mayekAtiyaMap();

    std::string out;
    for (size_t i = 0; i < word.size(); ++i) {
        uint32_t c = word[i];
        uint32_t nxt = (i + 1 < word.size()) ? word[i + 1] : 0;
        if (c == 0xABD1 && atiya.count(nxt) > 0) { // ꯑ + sign
            appendUtf8(out, atiya.at(nxt));
            ++i;
            continue;
        }
        auto bi = base.find(c);
        if (bi != base.end()) {
            appendUtf8(out, bi->second);
        } else if (auto fi = fin.find(c); fi != fin.end()) {
            if (c == 0xABE0 && nxt == 0) { // ꯠ word-final -> ৎ
                appendUtf8(out, 0x09CE);
            } else if (nxt != 0 && needsViramaCluster(c, nxt)) {
                appendUtf8(out, fi->second);
                appendUtf8(out, 0x09CD);
            } else {
                appendUtf8(out, fi->second);
            }
        } else if (auto si = signs.find(c); si != signs.end()) {
            appendUtf8(out, si->second);
        } else if (c == 0xABED) { // ꯭ -> ্
            appendUtf8(out, 0x09CD);
        } else {
            flags.insert("unresolved");
            appendUtf8(out, c);
        }
    }
    return out;
}

// Latin -> Meitei Mayek transliteration spec (from Manipuri-AI mayekscript.py).
struct LatinSpec {
    bool isVowel;
    const char* asVowel;
    const char* asConsonant;
    bool canLon;
    const char* asLon;
};

const std::unordered_map<std::string, LatinSpec>& latinPhonemes() {
    static const std::unordered_map<std::string, LatinSpec> m = {
        {"a",   {true,  "",     "ꯑ",   false, ""}},
        {"aa",  {true,  "ꯥ",   "ꯑꯥ",  false, ""}},
        {"b",   {false, "",     "ꯕ",   false, ""}},
        {"bh",  {false, "",     "ꯚ",   false, ""}},
        {"c",   {false, "",     "ꯆ",   false, ""}},
        {"ch",  {false, "",     "ꯆ",   false, ""}},
        {"chh", {false, "",     "ꯆ",   false, ""}},
        {"d",   {false, "",     "ꯗ",   false, ""}},
        {"dh",  {false, "",     "ꯙ",   false, ""}},
        {"e",   {true,  "ꯦ",   "ꯑꯦ",  false, ""}},
        {"ee",  {true,  "ꯤ",   "ꯏ",   false, ""}},
        {"ei",  {true,  "ꯩ",   "ꯑꯩ",  false, ""}},
        {"f",   {false, "",     "ꯐ",   false, ""}},
        {"g",   {false, "",     "ꯒ",   false, ""}},
        {"gh",  {false, "",     "ꯘ",   false, ""}},
        {"h",   {false, "",     "ꯍ",   false, ""}},
        {"i",   {true,  "ꯤ",   "ꯏ",   false, ""}},
        {"j",   {false, "",     "ꯖ",   false, ""}},
        {"jh",  {false, "",     "ꯓ",   false, ""}},
        {"k",   {false, "",     "ꯀ",   true,  "ꯛ"}},
        {"kh",  {false, "",     "ꯈ",   false, ""}},
        {"l",   {false, "",     "ꯂ",   true,  "ꯜ"}},
        {"m",   {false, "",     "ꯃ",   true,  "ꯝ"}},
        {"n",   {false, "",     "ꯅ",   true,  "ꯟ"}},
        {"ng",  {false, "ꯪ",   "ꯉ",   true,  "ꯡ"}},
        {"o",   {true,  "ꯣ",   "ꯑꯣ",  false, ""}},
        {"oo",  {true,  "ꯨ",   "ꯎ",   false, ""}},
        {"ou",  {true,  "ꯧ",   "ꯑꯧ",  false, ""}},
        {"p",   {false, "",     "ꯄ",   true,  "ꯞ"}},
        {"ph",  {false, "",     "ꯐ",   false, ""}},
        {"q",   {false, "",     "ꯀ꯭ꯋ", false, ""}},
        {"qu",  {false, "",     "ꯀ꯭ꯋ", false, ""}},
        {"r",   {false, "",     "ꯔ",   false, ""}},
        {"s",   {false, "",     "ꯁ",   false, ""}},
        {"sh",  {false, "",     "ꯁ",   false, ""}},
        {"t",   {false, "",     "ꯇ",   true,  "ꯠ"}},
        {"th",  {false, "",     "ꯊ",   false, ""}},
        {"u",   {true,  "ꯨ",   "ꯎ",   false, ""}},
        {"v",   {false, "",     "ꯚ",   false, ""}},
        {"w",   {false, "",     "ꯋ",   false, ""}},
        {"x",   {false, "",     "ꯀ꯭ꯁ", false, ""}},
        {"y",   {false, "",     "ꯌ",   false, ""}},
        {"z",   {false, "",     "ꯖ",   false, ""}},
        {".",   {false, "",     "꯫",   false, ""}}
    };
    return m;
}

bool isAnapBeforeVowel(const std::string& key) {
    return key == "i" || key == "ee" || key == "o" || key == "u" || key == "oo";
}

bool isApunCombo(const std::string& prev, const std::string& cur) {
    static const std::unordered_set<std::string> combos = {
        "b+r","dh+r","dh+y","f+r","g+r","g+y","j+r","j+y","k+w","k+y",
        "kh+r","kh+w","n+y","p+r","p+y","ph+r","s+w","s+y","sh+w","sh+y",
        "t+r","th+r","v+y"
    };
    return combos.count(prev + "+" + cur) > 0;
}

bool shouldConvertPeriod(const std::vector<uint32_t>& norm, size_t idx) {
    uint32_t prevC = (idx > 0) ? norm[idx - 1] : 0;
    uint32_t nextC = (idx + 1 < norm.size()) ? norm[idx + 1] : 0;
    if (prevC == '.' || nextC == '.') return false;
    return !((nextC >= 'a' && nextC <= 'z') || (nextC >= '0' && nextC <= '9'));
}

} // namespace

ScriptKind detectScript(std::string_view utf8) {
    auto cps = decodeUtf8(utf8);
    bool hasBeng = false;
    bool hasMayek = false;
    for (uint32_t cp : cps) {
        if (isBengaliWordChar(cp)) hasBeng = true;
        if (isMayekWordChar(cp)) hasMayek = true;
        if (hasBeng && hasMayek) return ScriptKind::Mixed;
    }
    if (hasBeng) return ScriptKind::Bengali;
    if (hasMayek) return ScriptKind::MeiteiMayek;
    return ScriptKind::Other;
}

ScriptConvertResult bengaliToMayek(std::string_view utf8) {
    ScriptConvertResult res;
    if (utf8.empty()) return res;
    auto cps = decodeUtf8(utf8);
    const auto& lex = bengToMayekLexicon();
    std::set<std::string> flags;

    size_t i = 0;
    while (i < cps.size()) {
        if (isBengaliWordChar(cps[i])) {
            size_t j = i;
            while (j < cps.size() && isBengaliWordChar(cps[j])) ++j;
            std::vector<uint32_t> word(cps.begin() + static_cast<ptrdiff_t>(i),
                                       cps.begin() + static_cast<ptrdiff_t>(j));
            std::string key = normalizeForKey(word);
            auto li = lex.find(key);
            if (li != lex.end()) {
                res.text += li->second;
            } else {
                res.text += wordDraftBengToMayek(word, flags);
            }
            i = j;
        } else {
            appendUtf8(res.text, mapBengPunctToMayek(cps[i]));
            ++i;
        }
    }
    res.flags.assign(flags.begin(), flags.end());
    return res;
}

ScriptConvertResult mayekToBengali(std::string_view utf8) {
    ScriptConvertResult res;
    if (utf8.empty()) return res;
    auto cps = decodeUtf8(utf8);
    const auto& lex = mayekToBengLexicon();
    std::set<std::string> flags;

    size_t i = 0;
    while (i < cps.size()) {
        if (isMayekWordChar(cps[i])) {
            size_t j = i;
            while (j < cps.size() && isMayekWordChar(cps[j])) ++j;
            std::vector<uint32_t> word(cps.begin() + static_cast<ptrdiff_t>(i),
                                       cps.begin() + static_cast<ptrdiff_t>(j));
            std::string key = encodeUtf8(word);
            auto li = lex.find(key);
            if (li != lex.end()) {
                res.text += li->second;
            } else {
                res.text += wordDraftMayekToBeng(word, flags);
            }
            i = j;
        } else {
            appendUtf8(res.text, mapMayekPunctToBeng(cps[i]));
            ++i;
        }
    }
    res.flags.assign(flags.begin(), flags.end());
    return res;
}

std::string latinToMayek(std::string_view utf8, bool convertDigits, bool convertPeriod) {
    if (utf8.empty()) return {};
    auto norm = decodeUtf8(utf8);
    for (uint32_t& cp : norm) {
        if (cp >= 'A' && cp <= 'Z') cp += ('a' - 'A');
    }

    struct Tok {
        std::string key;
        bool isVowel = false;
        std::string asV;
        std::string asC;
        bool canLon = false;
        std::string asLon;
        bool isNum = false;
        bool isUnk = false;
    };

    const auto& phonemes = latinPhonemes();
    std::vector<Tok> tokens;
    tokens.reserve(norm.size());
    std::string prevKey;

    for (size_t i = 0; i < norm.size(); ++i) {
        uint32_t ch = norm[i];
        if (ch == '.') {
            if (convertPeriod && shouldConvertPeriod(norm, i)) {
                tokens.push_back({".", false, "", "꯫", false, "", false, true});
            } else {
                tokens.push_back({".", false, "", ".", false, "", false, true});
            }
            prevKey = ".";
            continue;
        }
        if (ch >= '0' && ch <= '9') {
            std::string digitUtf8;
            if (convertDigits) {
                appendUtf8(digitUtf8, 0xABF0 + (ch - '0'));
                tokens.push_back({std::string(1, static_cast<char>(ch)), false, "", digitUtf8, false, "", true, false});
            } else {
                digitUtf8.push_back(static_cast<char>(ch));
                tokens.push_back({digitUtf8, false, "", digitUtf8, false, "", false, true});
            }
            prevKey.assign(1, static_cast<char>(ch));
            continue;
        }
        if (!(ch >= 'a' && ch <= 'z')) {
            std::string chUtf8;
            appendUtf8(chUtf8, ch);
            tokens.push_back({chUtf8, false, "", chUtf8, false, "", false, true});
            prevKey = chUtf8;
            continue;
        }
        std::string chStr(1, static_cast<char>(ch));
        std::string combo = prevKey + chStr;
        auto ci = (!prevKey.empty()) ? phonemes.find(combo) : phonemes.end();
        if (ci != phonemes.end()) {
            const auto& sp = ci->second;
            tokens.back() = {combo, sp.isVowel, sp.asVowel, sp.asConsonant, sp.canLon, sp.asLon, false, false};
            prevKey = combo;
        } else if (auto si = phonemes.find(chStr); si != phonemes.end()) {
            const auto& sp = si->second;
            tokens.push_back({chStr, sp.isVowel, sp.asVowel, sp.asConsonant, sp.canLon, sp.asLon, false, false});
            prevKey = chStr;
        } else {
            tokens.push_back({chStr, false, "", chStr, false, "", false, true});
            prevKey = chStr;
        }
    }

    // State machine: 0=NONE, 1=CONSONANT, 2=VOWEL, 3=NUNG
    // Output mode:   0=VOWEL, 1=CONSONANT, 2=LONSUM
    struct OutItem { Tok tok; int mode; };
    std::vector<OutItem> out;
    out.reserve(tokens.size() + 8);
    int state = 0;
    int prevIdx = -1;
    const Tok anapTok = {"ꯥ", false, "", "ꯥ", false, "", false, false};
    const Tok apunTok = {"꯭", false, "", "꯭", false, "", false, false};

    for (const auto& tok : tokens) {
        if (tok.isUnk) {
            out.push_back({tok, 1});
            state = 0;
            prevIdx = -1;
            continue;
        }
        if (tok.isNum) {
            out.push_back({tok, 1});
            state = 0;
            prevIdx = static_cast<int>(out.size()) - 1;
            continue;
        }
        if (state == 0) {
            out.push_back({tok, 1});
            state = tok.isVowel ? 2 : 1;
            prevIdx = static_cast<int>(out.size()) - 1;
        } else if (state == 3) { // NUNG
            if (tok.isVowel) {
                if (prevIdx >= 0) out[static_cast<size_t>(prevIdx)].mode = 1;
                out.push_back({tok, 0});
                state = 2;
                prevIdx = static_cast<int>(out.size()) - 1;
            } else {
                out.push_back({tok, 1});
                state = 1;
                prevIdx = static_cast<int>(out.size()) - 1;
            }
        } else if (state == 1) { // CONSONANT
            if (tok.isVowel) {
                if (prevIdx >= 0 && out[static_cast<size_t>(prevIdx)].mode == 2) {
                    out[static_cast<size_t>(prevIdx)].mode = 1;
                }
                out.push_back({tok, 0});
                state = 2;
                prevIdx = static_cast<int>(out.size()) - 1;
            } else if (tok.key == "ng") {
                out.push_back({tok, 0});
                state = 3;
                prevIdx = static_cast<int>(out.size()) - 1;
            } else if (prevIdx >= 0 && isApunCombo(out[static_cast<size_t>(prevIdx)].tok.key, tok.key)) {
                if (out[static_cast<size_t>(prevIdx)].mode == 2) {
                    out[static_cast<size_t>(prevIdx)].mode = 1;
                }
                out.push_back({apunTok, 1});
                out.push_back({tok, 1});
                state = 1;
                prevIdx = static_cast<int>(out.size()) - 1;
            } else {
                bool prevWasLon = (prevIdx >= 0 && out[static_cast<size_t>(prevIdx)].mode == 2);
                int mode = (tok.canLon && !prevWasLon) ? 2 : 1;
                out.push_back({tok, mode});
                state = 1;
                prevIdx = static_cast<int>(out.size()) - 1;
            }
        } else { // VOWEL
            if (tok.isVowel) {
                if (prevIdx >= 0 &&
                    out[static_cast<size_t>(prevIdx)].tok.key == "a" &&
                    out[static_cast<size_t>(prevIdx)].mode == 0 &&
                    isAnapBeforeVowel(tok.key)) {
                    out.push_back({anapTok, 1});
                }
                out.push_back({tok, 1});
                state = 1;
                prevIdx = static_cast<int>(out.size()) - 1;
            } else if (tok.key == "ng" && prevIdx >= 0 && out[static_cast<size_t>(prevIdx)].tok.key == "a") {
                out.push_back({tok, 0});
                state = 3;
                prevIdx = static_cast<int>(out.size()) - 1;
            } else {
                out.push_back({tok, tok.canLon ? 2 : 1});
                state = 1;
                prevIdx = static_cast<int>(out.size()) - 1;
            }
        }
    }

    std::string result;
    for (const auto& item : out) {
        if (item.mode == 0) result += item.tok.asV;
        else if (item.mode == 2) result += item.tok.asLon;
        else result += item.tok.asC;
    }
    return result;
}

ScriptConvertResult autoConvertScript(std::string_view utf8) {
    if (utf8.empty()) return {};
    ScriptKind k = detectScript(utf8);
    if (k == ScriptKind::Other) {
        bool hasAsciiLetter = std::any_of(utf8.begin(), utf8.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        });
        if (hasAsciiLetter) {
            return {latinToMayek(utf8), {}};
        }
    }
    if (k == ScriptKind::MeiteiMayek) return mayekToBengali(utf8);
    return bengaliToMayek(utf8);
}

ScriptConvertResult swapScripts(std::string_view utf8) {
    ScriptConvertResult res;
    if (utf8.empty()) return res;
    auto cps = decodeUtf8(utf8);
    const auto& lexM = bengToMayekLexicon();
    const auto& lexB = mayekToBengLexicon();
    std::set<std::string> flags;

    size_t i = 0;
    while (i < cps.size()) {
        if (isMayekWordChar(cps[i])) {
            size_t j = i;
            while (j < cps.size() && isMayekWordChar(cps[j])) ++j;
            std::vector<uint32_t> word(cps.begin() + static_cast<ptrdiff_t>(i),
                                       cps.begin() + static_cast<ptrdiff_t>(j));
            std::string key = encodeUtf8(word);
            auto li = lexB.find(key);
            res.text += (li != lexB.end()) ? li->second : wordDraftMayekToBeng(word, flags);
            i = j;
        } else if (isBengaliWordChar(cps[i])) {
            size_t j = i;
            while (j < cps.size() && isBengaliWordChar(cps[j])) ++j;
            std::vector<uint32_t> word(cps.begin() + static_cast<ptrdiff_t>(i),
                                       cps.begin() + static_cast<ptrdiff_t>(j));
            std::string key = normalizeForKey(word);
            auto li = lexM.find(key);
            res.text += (li != lexM.end()) ? li->second : wordDraftBengToMayek(word, flags);
            i = j;
        } else {
            appendUtf8(res.text, cps[i]);
            ++i;
        }
    }
    res.flags.assign(flags.begin(), flags.end());
    return res;
}

namespace {

bool isMayekDependentVowel(uint32_t cp) {
    return (cp >= 0xABE3u && cp <= 0xABE9u);
}

const char* mayekDependentVowelLatin(uint32_t cp) {
    switch (cp) {
        case 0xABE3u: return "o";
        case 0xABE4u: return "i";
        case 0xABE5u: return "a";
        case 0xABE6u: return "e";
        case 0xABE7u: return "ou";
        case 0xABE8u: return "u";
        case 0xABE9u: return "ei";
        default: return "";
    }
}

bool mayekBaseLetterLatin(uint32_t cp, const char*& onsetOut, bool& hasInherentAOut) {
    hasInherentAOut = true;
    switch (cp) {
        case 0xABC0u: onsetOut = "k";  return true;
        case 0xABC1u: onsetOut = "s";  return true;
        case 0xABC2u: onsetOut = "l";  return true;
        case 0xABC3u: onsetOut = "m";  return true;
        case 0xABC4u: onsetOut = "p";  return true;
        case 0xABC5u: onsetOut = "n";  return true;
        case 0xABC6u: onsetOut = "ch"; return true;
        case 0xABC7u: onsetOut = "t";  return true;
        case 0xABC8u: onsetOut = "kh"; return true;
        case 0xABC9u: onsetOut = "ng"; return true;
        case 0xABCAu: onsetOut = "th"; return true;
        case 0xABCBu: onsetOut = "w";  return true;
        case 0xABCCu: onsetOut = "y";  return true;
        case 0xABCDu: onsetOut = "h";  return true;
        case 0xABCEu: onsetOut = "u";  hasInherentAOut = false; return true;
        case 0xABCFu: onsetOut = "i";  hasInherentAOut = false; return true;
        case 0xABD0u: onsetOut = "ph"; return true;
        case 0xABD1u: onsetOut = "";   hasInherentAOut = true;  return true; // Atiya 'ꯑ'
        case 0xABD2u: onsetOut = "g";  return true;
        case 0xABD3u: onsetOut = "jh"; return true;
        case 0xABD4u: onsetOut = "r";  return true;
        case 0xABD5u: onsetOut = "b";  return true;
        case 0xABD6u: onsetOut = "j";  return true;
        case 0xABD7u: onsetOut = "d";  return true;
        case 0xABD8u: onsetOut = "gh"; return true;
        case 0xABD9u: onsetOut = "dh"; return true;
        case 0xABDAu: onsetOut = "bh"; return true;
        // Lonsum final consonants
        case 0xABDBu: onsetOut = "k";  hasInherentAOut = false; return true;
        case 0xABDCu: onsetOut = "l";  hasInherentAOut = false; return true;
        case 0xABDDu: onsetOut = "m";  hasInherentAOut = false; return true;
        case 0xABDEu: onsetOut = "p";  hasInherentAOut = false; return true;
        case 0xABDFu: onsetOut = "n";  hasInherentAOut = false; return true;
        case 0xABE0u: onsetOut = "t";  hasInherentAOut = false; return true;
        case 0xABE1u: onsetOut = "ng"; hasInherentAOut = false; return true;
        case 0xABE2u: onsetOut = "i";  hasInherentAOut = false; return true;
        default: return false;
    }
}

struct TriTerm {
    const char* en;
    const char* mtei;
    const char* beng;
};

const std::vector<TriTerm>& calendarTriTerms() {
    static const std::vector<TriTerm> kTerms = {
        // 12 Manipuri Lunar Months (Thaban) + common spelling variants
        {"Sajibu",    "ꯁꯖꯤꯕꯨ",       "শজিবু"},
        {"Kalen",     "ꯀꯥꯂꯦꯟ",      "কালেন"},
        {"Kalel",     "ꯀꯥꯂꯦꯜ",      "কালেল"},
        {"Inga",      "ꯏꯉꯥ",        "ইঙা"},
        {"Ingen",     "ꯏꯉꯦꯟ",       "ইঙেন"},
        {"Thawan",    "ꯊꯋꯥꯟ",       "থৱান"},
        {"Thawan",    "ꯊꯋꯥꯟ",       "থওয়ান"},
        {"Langban",   "ꯂꯥꯡꯕꯟ",      "লাংবন"},
        {"Mera",      "ꯃꯦꯔꯥ",       "মেরা"},
        {"Hiyangei",  "ꯍꯤꯌꯥꯡꯒꯩ",    "হিয়াঙ্গৈ"},
        {"Hiyangei",  "ꯍꯤꯌꯥꯡꯒꯩ",    "হিয়াংগৈ"},
        {"Hiyanggei", "ꯍꯤꯌꯥꯡꯒꯩ",    "হিয়াঙ্গৈ"},
        {"Poinu",     "ꯄꯣꯏꯅꯨ",       "পোইনু"},
        {"Wakching",  "ꯋꯥꯛꯆꯤꯡ",     "ৱাকচিং"},
        {"Wakching",  "ꯋꯥꯛꯆꯤꯡ",     "ওয়াকচিং"},
        {"Phairen",   "ꯐꯥꯏꯔꯦꯟ",     "ফাইরেন"},
        {"Fairen",    "ꯐꯥꯏꯔꯦꯟ",     "ফাইরেন"},
        {"Lamta",     "ꯂꯝꯇꯥ",       "লমতা"},
        {"Lamda",     "ꯂꯝꯗꯥ",       "লমদা"},
        {"Anisuba",   "ꯑꯅꯤꯁꯨꯕ",     "অনিশুবা"},
        // Lunar phases / observances
        {"Thashi",    "ꯊꯥꯁꯤ",       "থাশি"},
        {"Thanil",    "ꯊꯥꯅꯤꯜ",      "থানিল"},
        {"Purnima",   "ꯄꯨꯔꯅꯤꯃꯥ",    "পূর্ণিমা"},
        {"Amavasya",  "ꯑꯃꯥꯕꯁ꯭ꯌꯥ",   "অমাবস্যা"},
        {"Ekadashi",  "ꯑꯦꯀꯥꯗꯁꯤ",    "একাদশী"},
        // 7 Manipuri Weekdays
        {"Nongmaijing", "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "নোংমাইজিং"},
        {"Ningthoukaba","ꯅꯤꯡꯊꯧꯀꯥꯕ",  "নিংথৌকাবা"},
        {"Leipakpokpa", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "লৈপাকপোকপা"},
        {"Yumsakeisa",  "ꯌꯨꯝꯁꯀꯩꯁ",   "য়ুমশকৈশা"},
        {"Sagolsen",    "ꯁꯒꯣꯜꯁꯦꯜ",   "শগোলশেল"},
        {"Irai",        "ꯏꯔꯥꯏ",      "ইরাই"},
        {"Thangja",     "ꯊꯥꯡꯖ",      "থাংজ"},
        // 12 Gregorian Months
        {"January",   "ꯖꯥꯅꯨꯋꯥꯔꯤ",    "জানুয়ারী"},
        {"February",  "ꯐꯦꯕ꯭ꯔꯨꯋꯥꯔꯤ",  "ফেব্রুয়ারী"},
        {"March",     "ꯃꯥꯔ꯭ꯆ",       "মার্চ"},
        {"April",     "ꯑꯦꯄ꯭ꯔꯤꯜ",     "এপ্রিল"},
        {"May",       "ꯃꯦ",         "মে"},
        {"June",      "ꯖꯨꯟ",        "জুন"},
        {"July",      "ꯖꯨꯂꯥꯏ",      "জুলাই"},
        {"August",    "ꯑꯣꯒꯁ꯭ꯠ",     "আগস্ট"},
        {"September", "ꯁꯦꯞꯇꯦꯝꯕꯔ",   "সেপ্টেম্বর"},
        {"October",   "ꯑꯣꯛꯇꯣꯕꯔ",    "অক্টোবর"},
        {"November",  "ꯅꯚꯦꯝꯕꯔ",     "নভেম্বর"},
        {"December",  "ꯗꯤꯁꯦꯝꯕꯔ",    "ডিসেম্বর"}
    };
    return kTerms;
}

std::string toLowerAsciiKey(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

int parseAnyDigit(uint32_t cp) {
    if (cp >= '0' && cp <= '9') return static_cast<int>(cp - '0');
    if (cp >= 0xABF0u && cp <= 0xABF9u) return static_cast<int>(cp - 0xABF0u); // Meitei Mayek
    if (cp >= 0x09E6u && cp <= 0x09EFu) return static_cast<int>(cp - 0x09E6u); // Bengali
    if (cp >= 0x0966u && cp <= 0x096Fu) return static_cast<int>(cp - 0x0966u); // Devanagari
    return -1;
}

uint32_t digitForLocale(int d, LocaleId loc) {
    int clamped = std::clamp(d, 0, 9);
    if (loc == LocaleId::MniMtei) return 0xABF0u + static_cast<uint32_t>(clamped);
    if (loc == LocaleId::MniBeng) return 0x09E6u + static_cast<uint32_t>(clamped);
    if (loc == LocaleId::HiDeva)  return 0x0966u + static_cast<uint32_t>(clamped);
    return static_cast<uint32_t>('0' + clamped);
}

bool isAsciiAlpha(uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

std::string capitalizeAsciiWord(std::string w) {
    if (!w.empty() && w[0] >= 'a' && w[0] <= 'z') {
        w[0] = static_cast<char>(w[0] - 'a' + 'A');
    }
    return w;
}

} // namespace

std::string mayekToLatin(std::string_view utf8) {
    if (utf8.empty()) return {};
    auto cps = decodeUtf8(utf8);
    std::string out;
    bool atWordStart = true;
    size_t i = 0;
    while (i < cps.size()) {
        uint32_t cp = cps[i];
        int dig = parseAnyDigit(cp);
        if (dig >= 0) {
            out.push_back(static_cast<char>('0' + dig));
            atWordStart = false;
            ++i;
            continue;
        }
        if (cp == 0xABEBu) { // Cheikhei ꯫
            out.push_back('.');
            atWordStart = true;
            ++i;
            continue;
        }
        if (cp == 0x0964u) { // Bengali danda । used as day/month separator in Thaban
            out.push_back('/');
            atWordStart = true;
            ++i;
            continue;
        }
        const char* onset = nullptr;
        bool inherentA = false;
        if (mayekBaseLetterLatin(cp, onset, inherentA)) {
            std::string chunk = onset;
            ++i;
            bool suppressedA = false;
            bool explicitVowel = false;
            while (i < cps.size()) {
                uint32_t nxt = cps[i];
                if (nxt == 0xABECu) { // Lum Iyek tone mark
                    ++i;
                } else if (nxt == 0xABEDu) { // Apun Iyek virama
                    suppressedA = true;
                    ++i;
                    break;
                } else if (isMayekDependentVowel(nxt)) {
                    chunk += mayekDependentVowelLatin(nxt);
                    explicitVowel = true;
                    ++i;
                } else if (nxt == 0xABEAu) { // Nung ꯪ (-ng)
                    if (inherentA && !explicitVowel && !suppressedA) {
                        chunk += "a";
                        explicitVowel = true;
                    }
                    chunk += "ng";
                    suppressedA = true;
                    ++i;
                } else {
                    break;
                }
            }
            if (inherentA && !explicitVowel && !suppressedA) {
                chunk += "a";
            }
            if (atWordStart && !chunk.empty() && chunk[0] >= 'a' && chunk[0] <= 'z') {
                chunk[0] = static_cast<char>(chunk[0] - 'a' + 'A');
            }
            out += chunk;
            atWordStart = false;
            continue;
        }
        appendUtf8(out, cp);
        if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '/' || cp == '-' || cp == '|') {
            atWordStart = true;
        } else {
            atWordStart = false;
        }
        ++i;
    }
    return out;
}

std::string convertManipuriScript(std::string_view utf8, LocaleId targetScript) {
    if (utf8.empty()) return {};
    const auto& tri = calendarTriTerms();
    auto lookupTri = [&](const std::string& token, ScriptKind srcKind) -> std::string {
        if (srcKind == ScriptKind::Other) {
            std::string lk = toLowerAsciiKey(token);
            for (const auto& t : tri) {
                if (toLowerAsciiKey(t.en) == lk) {
                    if (targetScript == LocaleId::MniMtei) return t.mtei;
                    if (targetScript == LocaleId::MniBeng) return t.beng;
                    return t.en;
                }
            }
        } else if (srcKind == ScriptKind::MeiteiMayek) {
            for (const auto& t : tri) {
                if (token == t.mtei) {
                    if (targetScript == LocaleId::MniMtei) return t.mtei;
                    if (targetScript == LocaleId::MniBeng) return t.beng;
                    return t.en;
                }
            }
        } else if (srcKind == ScriptKind::Bengali) {
            std::string normTok = normalizeForKey(decodeUtf8(token));
            for (const auto& t : tri) {
                if (token == t.beng || normalizeForKey(decodeUtf8(t.beng)) == normTok) {
                    if (targetScript == LocaleId::MniMtei) return t.mtei;
                    if (targetScript == LocaleId::MniBeng) return t.beng;
                    return t.en;
                }
            }
        }
        return {};
    };

    auto cps = decodeUtf8(utf8);
    std::string out;
    size_t i = 0;
    while (i < cps.size()) {
        uint32_t cp = cps[i];
        int dig = parseAnyDigit(cp);
        if (dig >= 0) {
            appendUtf8(out, digitForLocale(dig, targetScript));
            ++i;
            continue;
        }
        // Bengali danda '।' (U+0964) used in Bengali Thaban ("১১।১২", "লমতা ৩০।শজিবু ১")
        if (cp == 0x0964u) {
            if (targetScript == LocaleId::MniBeng) appendUtf8(out, 0x0964u);
            else out.push_back('/');
            ++i;
            continue;
        }
        if (isMayekWordChar(cp)) {
            size_t j = i;
            while (j < cps.size() && isMayekWordChar(cps[j])) ++j;
            std::string word = encodeUtf8(std::vector<uint32_t>(
                cps.begin() + static_cast<ptrdiff_t>(i),
                cps.begin() + static_cast<ptrdiff_t>(j)));
            std::string hit = lookupTri(word, ScriptKind::MeiteiMayek);
            if (!hit.empty()) {
                out += hit;
            } else if (targetScript == LocaleId::MniMtei) {
                out += word;
            } else if (targetScript == LocaleId::MniBeng) {
                out += mayekToBengali(word).text;
            } else {
                out += capitalizeAsciiWord(mayekToLatin(word));
            }
            i = j;
            continue;
        }
        if (isBengaliWordChar(cp)) {
            size_t j = i;
            while (j < cps.size() && isBengaliWordChar(cps[j])) ++j;
            std::string word = encodeUtf8(std::vector<uint32_t>(
                cps.begin() + static_cast<ptrdiff_t>(i),
                cps.begin() + static_cast<ptrdiff_t>(j)));
            std::string hit = lookupTri(word, ScriptKind::Bengali);
            if (!hit.empty()) {
                out += hit;
            } else if (targetScript == LocaleId::MniBeng) {
                out += word;
            } else if (targetScript == LocaleId::MniMtei) {
                out += bengaliToMayek(word).text;
            } else {
                std::string viaMayek = bengaliToMayek(word).text;
                std::string hit2 = lookupTri(viaMayek, ScriptKind::MeiteiMayek);
                out += !hit2.empty() ? hit2 : capitalizeAsciiWord(mayekToLatin(viaMayek));
            }
            i = j;
            continue;
        }
        if (isAsciiAlpha(cp)) {
            size_t j = i;
            while (j < cps.size() && isAsciiAlpha(cps[j])) ++j;
            std::string word = encodeUtf8(std::vector<uint32_t>(
                cps.begin() + static_cast<ptrdiff_t>(i),
                cps.begin() + static_cast<ptrdiff_t>(j)));
            std::string hit = lookupTri(word, ScriptKind::Other);
            if (!hit.empty()) {
                out += hit;
            } else if (targetScript == LocaleId::En) {
                out += word;
            } else if (targetScript == LocaleId::MniMtei) {
                out += latinToMayek(word, false, false);
            } else if (targetScript == LocaleId::MniBeng) {
                std::string m = latinToMayek(word, false, false);
                std::string hit2 = lookupTri(m, ScriptKind::MeiteiMayek);
                out += !hit2.empty() ? hit2 : mayekToBengali(m).text;
            } else {
                out += word;
            }
            i = j;
            continue;
        }
        appendUtf8(out, cp);
        ++i;
    }
    return out;
}

} // namespace omega::localization
