#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace omega::richtext {

// Character-range override stored in DocObject::metadata["richRuns"].
// Indices are Unicode codepoint offsets (matching Qt BMP UTF-16 positions).
struct TextSpan {
    int start = 0;
    int len = 0;
    std::string colorHex;      // empty = inherit
    std::string fontFamily;    // empty = inherit
    double sizePt = 0.0;       // <= 0.0 = inherit
    double baselineShiftPt = 0.0; // 0.0 = inherit
    int bold = -1;             // -1 = inherit, 0 = normal, 1 = bold
    int italic = -1;           // -1 = inherit, 0 = upright, 1 = italic
    int underline = -1;        // -1 = inherit, 0 = none, 1 = underline
    int superSub = -1;         // -1 = inherit, 0 = normal, 1 = super, 2 = sub
    int smallCaps = -1;        // -1 = inherit, 0 = off, 1 = on

    bool isEmptyOverride() const {
        return colorHex.empty() && fontFamily.empty() && sizePt <= 0.0 &&
               baselineShiftPt == 0.0 && bold < 0 && italic < 0 &&
               underline < 0 && superSub < 0 && smallCaps < 0;
    }

    bool sameStyle(const TextSpan& o) const {
        return colorHex == o.colorHex &&
               fontFamily == o.fontFamily &&
               sizePt == o.sizePt &&
               baselineShiftPt == o.baselineShiftPt &&
               bold == o.bold &&
               italic == o.italic &&
               underline == o.underline &&
               superSub == o.superSub &&
               smallCaps == o.smallCaps;
    }
};

struct ResolvedRun {
    std::string text;
    std::string colorHex;
    std::string fontFamily;
    double sizePt = 0.0;
    double baselineShiftPt = 0.0;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    int superSub = 0;
    bool smallCaps = false;
};

int utf8CodepointLength(std::string_view utf8);

std::vector<TextSpan> parseSpans(std::string_view jsonStr);
std::string serializeSpans(const std::vector<TextSpan>& spans);

// Apply a style patch over [selStart, selStart + selLen) using non-overlapping
// sorted coalesced spans. Only non-default fields in patch are overwritten.
std::vector<TextSpan> applySpanStyle(
    const std::vector<TextSpan>& existing,
    int totalCodepoints,
    int selStart,
    int selLen,
    const TextSpan& patch
);

// Clear specific override fields from all spans (e.g. when setting whole-box style).
std::vector<TextSpan> clearSpanProperty(
    const std::vector<TextSpan>& existing,
    bool clearColor,
    bool clearSize,
    bool clearBold,
    bool clearItalic,
    bool clearUnderline,
    bool clearFont = false,
    bool clearBaseline = false,
    bool clearSuperSub = false,
    bool clearSmallCaps = false
);

// Split a single line (starting at lineCpOffset in the full text) into styled runs.
std::vector<ResolvedRun> resolveLineRuns(
    std::string_view lineUtf8,
    int lineCpOffset,
    const std::vector<TextSpan>& spans,
    const std::string& defColorHex,
    double defSizePt,
    bool defBold,
    bool defItalic,
    bool defUnderline,
    const std::string& defFontFamily = "",
    double defBaselineShiftPt = 0.0,
    int defSuperSub = 0,
    bool defSmallCaps = false
);

} // namespace omega::richtext
