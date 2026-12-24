#include "core/rich_text.hpp"

#include "core/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace omega::richtext {
namespace {

size_t utf8CharBytes(unsigned char b0) {
    if (b0 < 0x80) return 1;
    if ((b0 & 0xE0) == 0xC0) return 2;
    if ((b0 & 0xF0) == 0xE0) return 3;
    if ((b0 & 0xF8) == 0xF0) return 4;
    return 1;
}

std::vector<std::string> splitUtf8Codepoints(std::string_view utf8) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < utf8.size()) {
        size_t step = std::min(utf8CharBytes(static_cast<unsigned char>(utf8[i])), utf8.size() - i);
        out.emplace_back(utf8.substr(i, step));
        i += step;
    }
    return out;
}

std::string jsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string formatNum1(double v) {
    double r = std::round(v * 10.0) / 10.0;
    if (std::abs(r) < 0.05) return "0";
    bool neg = (r < 0.0);
    double ar = std::abs(r);
    if (std::abs(ar - std::round(ar)) < 0.05) {
        return (neg ? "-" : "") + std::to_string(static_cast<int>(std::round(ar)));
    }
    int whole = static_cast<int>(std::floor(ar));
    int tenths = static_cast<int>(std::lround((ar - whole) * 10.0));
    if (tenths == 10) { ++whole; tenths = 0; }
    return (neg ? "-" : "") + std::to_string(whole) + "." + std::to_string(tenths);
}

} // namespace

int utf8CodepointLength(std::string_view utf8) {
    int count = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        i += std::min(utf8CharBytes(static_cast<unsigned char>(utf8[i])), utf8.size() - i);
        ++count;
    }
    return count;
}

std::vector<TextSpan> parseSpans(std::string_view jsonStr) {
    std::vector<TextSpan> out;
    if (jsonStr.empty()) return out;
    core::JsonParseResult parsed = core::parseJson(jsonStr);
    if (!parsed.ok() || !parsed.value->isArray()) {
        return out;
    }
    const auto& arr = parsed.value->asArray();
    out.reserve(arr.size());
    for (const auto& item : arr) {
        if (!item.isObject()) continue;
        TextSpan sp;
        auto getInt = [&](const char* k, int def) {
            if (item.contains(k) && item.at(k).isNumber()) return static_cast<int>(item.at(k).asInt(def));
            return def;
        };
        auto getDouble = [&](const char* k, double def) {
            if (item.contains(k) && item.at(k).isNumber()) return item.at(k).asDouble(def);
            return def;
        };
        auto getStr = [&](const char* k) -> std::string {
            if (item.contains(k) && item.at(k).isString()) return item.at(k).asStringOr("");
            return "";
        };
        sp.start = getInt("s", 0);
        sp.len = getInt("l", 0);
        sp.colorHex = getStr("c");
        sp.fontFamily = getStr("f");
        sp.sizePt = getDouble("p", 0.0);
        sp.baselineShiftPt = getDouble("bs", 0.0);
        sp.bold = getInt("b", -1);
        sp.italic = getInt("i", -1);
        sp.underline = getInt("u", -1);
        sp.superSub = getInt("ss", -1);
        sp.smallCaps = getInt("sc", -1);
        if (sp.len > 0 && sp.start >= 0 && !sp.isEmptyOverride()) {
            out.push_back(std::move(sp));
        }
    }
    std::sort(out.begin(), out.end(), [](const TextSpan& a, const TextSpan& b) {
        return a.start < b.start;
    });
    return out;
}

std::string serializeSpans(const std::vector<TextSpan>& spans) {
    std::string out;
    bool first = true;
    for (const auto& sp : spans) {
        if (sp.len <= 0 || sp.start < 0 || sp.isEmptyOverride()) continue;
        if (first) {
            out.push_back('[');
            first = false;
        } else {
            out.push_back(',');
        }
        out += "{\"s\":" + std::to_string(sp.start) + ",\"l\":" + std::to_string(sp.len);
        if (!sp.colorHex.empty()) out += ",\"c\":\"" + jsonEscape(sp.colorHex) + "\"";
        if (!sp.fontFamily.empty()) out += ",\"f\":\"" + jsonEscape(sp.fontFamily) + "\"";
        if (sp.sizePt > 0.0) out += ",\"p\":" + formatNum1(sp.sizePt);
        if (std::abs(sp.baselineShiftPt) >= 0.05) out += ",\"bs\":" + formatNum1(sp.baselineShiftPt);
        if (sp.bold >= 0) out += ",\"b\":" + std::to_string(sp.bold ? 1 : 0);
        if (sp.italic >= 0) out += ",\"i\":" + std::to_string(sp.italic ? 1 : 0);
        if (sp.underline >= 0) out += ",\"u\":" + std::to_string(sp.underline ? 1 : 0);
        if (sp.superSub >= 0) out += ",\"ss\":" + std::to_string(std::clamp(sp.superSub, 0, 2));
        if (sp.smallCaps >= 0) out += ",\"sc\":" + std::to_string(sp.smallCaps ? 1 : 0);
        out.push_back('}');
    }
    if (!first) out.push_back(']');
    return out;
}

std::vector<TextSpan> applySpanStyle(
    const std::vector<TextSpan>& existing,
    int totalCodepoints,
    int selStart,
    int selLen,
    const TextSpan& patch
) {
    if (totalCodepoints <= 0 || selLen <= 0 || patch.isEmptyOverride()) {
        return existing;
    }
    int maxLen = totalCodepoints;
    for (const auto& sp : existing) {
        maxLen = std::max(maxLen, sp.start + sp.len);
    }
    maxLen = std::clamp(maxLen, 1, 4096);
    int s0 = std::clamp(selStart, 0, maxLen);
    int s1 = std::clamp(selStart + selLen, s0, maxLen);
    if (s1 <= s0) return existing;

    std::vector<TextSpan> grid(static_cast<size_t>(maxLen));
    for (const auto& sp : existing) {
        int a = std::clamp(sp.start, 0, maxLen);
        int b = std::clamp(sp.start + sp.len, a, maxLen);
        for (int idx = a; idx < b; ++idx) {
            auto& cell = grid[static_cast<size_t>(idx)];
            if (!sp.colorHex.empty()) cell.colorHex = sp.colorHex;
            if (!sp.fontFamily.empty()) cell.fontFamily = sp.fontFamily;
            if (sp.sizePt > 0.0) cell.sizePt = sp.sizePt;
            if (std::abs(sp.baselineShiftPt) >= 0.05) cell.baselineShiftPt = sp.baselineShiftPt;
            if (sp.bold >= 0) cell.bold = sp.bold;
            if (sp.italic >= 0) cell.italic = sp.italic;
            if (sp.underline >= 0) cell.underline = sp.underline;
            if (sp.superSub >= 0) cell.superSub = sp.superSub;
            if (sp.smallCaps >= 0) cell.smallCaps = sp.smallCaps;
        }
    }
    for (int idx = s0; idx < s1; ++idx) {
        auto& cell = grid[static_cast<size_t>(idx)];
        if (!patch.colorHex.empty()) cell.colorHex = patch.colorHex;
        if (!patch.fontFamily.empty()) cell.fontFamily = patch.fontFamily;
        if (patch.sizePt > 0.0) cell.sizePt = patch.sizePt;
        if (std::abs(patch.baselineShiftPt) >= 0.05) cell.baselineShiftPt = patch.baselineShiftPt;
        if (patch.bold >= 0) cell.bold = patch.bold;
        if (patch.italic >= 0) cell.italic = patch.italic;
        if (patch.underline >= 0) cell.underline = patch.underline;
        if (patch.superSub >= 0) cell.superSub = patch.superSub;
        if (patch.smallCaps >= 0) cell.smallCaps = patch.smallCaps;
    }

    std::vector<TextSpan> result;
    int i = 0;
    while (i < maxLen) {
        const auto& cur = grid[static_cast<size_t>(i)];
        if (cur.isEmptyOverride()) {
            ++i;
            continue;
        }
        int j = i + 1;
        while (j < maxLen && grid[static_cast<size_t>(j)].sameStyle(cur)) {
            ++j;
        }
        TextSpan run = cur;
        run.start = i;
        run.len = j - i;
        result.push_back(std::move(run));
        i = j;
    }
    return result;
}

std::vector<TextSpan> clearSpanProperty(
    const std::vector<TextSpan>& existing,
    bool clearColor,
    bool clearSize,
    bool clearBold,
    bool clearItalic,
    bool clearUnderline,
    bool clearFont,
    bool clearBaseline,
    bool clearSuperSub,
    bool clearSmallCaps
) {
    std::vector<TextSpan> out;
    for (auto sp : existing) {
        if (clearColor) sp.colorHex.clear();
        if (clearFont) sp.fontFamily.clear();
        if (clearSize) sp.sizePt = 0.0;
        if (clearBaseline) sp.baselineShiftPt = 0.0;
        if (clearBold) sp.bold = -1;
        if (clearItalic) sp.italic = -1;
        if (clearUnderline) sp.underline = -1;
        if (clearSuperSub) sp.superSub = -1;
        if (clearSmallCaps) sp.smallCaps = -1;
        if (!sp.isEmptyOverride() && sp.len > 0) {
            if (!out.empty() && out.back().start + out.back().len == sp.start && out.back().sameStyle(sp)) {
                out.back().len += sp.len;
            } else {
                out.push_back(std::move(sp));
            }
        }
    }
    return out;
}

std::vector<ResolvedRun> resolveLineRuns(
    std::string_view lineUtf8,
    int lineCpOffset,
    const std::vector<TextSpan>& spans,
    const std::string& defColorHex,
    double defSizePt,
    bool defBold,
    bool defItalic,
    bool defUnderline,
    const std::string& defFontFamily,
    double defBaselineShiftPt,
    int defSuperSub,
    bool defSmallCaps
) {
    std::vector<ResolvedRun> runs;
    if (lineUtf8.empty()) return runs;
    if (spans.empty()) {
        runs.push_back({std::string(lineUtf8), defColorHex, defFontFamily, defSizePt,
                        defBaselineShiftPt, defBold, defItalic, defUnderline, defSuperSub, defSmallCaps});
        return runs;
    }

    auto cps = splitUtf8Codepoints(lineUtf8);
    auto styleAt = [&](int globalIdx) -> ResolvedRun {
        ResolvedRun r;
        r.colorHex = defColorHex;
        r.fontFamily = defFontFamily;
        r.sizePt = defSizePt;
        r.baselineShiftPt = defBaselineShiftPt;
        r.bold = defBold;
        r.italic = defItalic;
        r.underline = defUnderline;
        r.superSub = defSuperSub;
        r.smallCaps = defSmallCaps;
        for (const auto& sp : spans) {
            if (globalIdx >= sp.start && globalIdx < sp.start + sp.len) {
                if (!sp.colorHex.empty()) r.colorHex = sp.colorHex;
                if (!sp.fontFamily.empty()) r.fontFamily = sp.fontFamily;
                if (sp.sizePt > 0.0) r.sizePt = sp.sizePt;
                if (std::abs(sp.baselineShiftPt) >= 0.05) r.baselineShiftPt = sp.baselineShiftPt;
                if (sp.bold >= 0) r.bold = (sp.bold != 0);
                if (sp.italic >= 0) r.italic = (sp.italic != 0);
                if (sp.underline >= 0) r.underline = (sp.underline != 0);
                if (sp.superSub >= 0) r.superSub = sp.superSub;
                if (sp.smallCaps >= 0) r.smallCaps = (sp.smallCaps != 0);
            }
        }
        return r;
    };

    for (size_t i = 0; i < cps.size(); ++i) {
        ResolvedRun st = styleAt(lineCpOffset + static_cast<int>(i));
        if (!runs.empty() &&
            runs.back().colorHex == st.colorHex &&
            runs.back().fontFamily == st.fontFamily &&
            runs.back().sizePt == st.sizePt &&
            runs.back().baselineShiftPt == st.baselineShiftPt &&
            runs.back().bold == st.bold &&
            runs.back().italic == st.italic &&
            runs.back().underline == st.underline &&
            runs.back().superSub == st.superSub &&
            runs.back().smallCaps == st.smallCaps) {
            runs.back().text += cps[i];
        } else {
            st.text = cps[i];
            runs.push_back(std::move(st));
        }
    }
    return runs;
}

} // namespace omega::richtext
