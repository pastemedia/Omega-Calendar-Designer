#include "document/calendar_table_generator.hpp"
#include "localization/mayek_script.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace omega::document {
namespace {

constexpr double kMmPerPt = 25.4 / 72.0;

// Fit wrapped festival names without changing the spelling or splitting UTF-8.
double fitCaption(const DocObject& box, double initialPt, double minimumPt) {
    std::istringstream input(box.text);
    std::vector<int> words;
    for (std::string word; input >> word;) {
        words.push_back(static_cast<int>(std::count_if(word.begin(),word.end(),
            [](unsigned char c) {return (c & 0xc0) != 0x80;})));
    }
    double pt = initialPt;
    while (pt > minimumPt) {
        int columns = std::max(1, int(umToMm(box.bounds.w)/(pt*kMmPerPt*0.58)));
        int lines = 1, used = 0;
        bool fits = true;
        for (auto word : words) {
            if (word > columns) {fits=false; break;}
            if (used && used+1+word > columns) {++lines; used=0;}
            used += (used ? 1 : 0) + word;
        }
        if (fits && lines * pt*kMmPerPt*1.1 <= umToMm(box.bounds.h)) break;
        pt = std::max(minimumPt,pt-0.2);
    }
    return pt;
}


Color makeRgb(uint8_t r, uint8_t g, uint8_t b) {
    return Color{ColorSpace::RGB, 0.0, 0.0, 0.0, 0.0, "", r, g, b, 1.0};
}

std::string fmtDouble(double v, int prec = 1) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

std::string toUpperAscii(std::string s) {
    for (char& ch : s) {
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    }
    return s;
}

const char* monthNameEn(int m) {
    static constexpr const char* kNames[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    if (m >= 1 && m <= 12) return kNames[m - 1];
    return "Month";
}

const char* monthShortEn(int m) {
    static constexpr const char* kShort[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    if (m >= 1 && m <= 12) return kShort[m - 1];
    return "Mon";
}

const char* weekdayShortEn(int wdSun0) {
    static constexpr const char* kNames[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    return kNames[wdSun0 % 7];
}

const char* weekdaySecLabel(int wdSun0, localization::LocaleId loc) {
    static constexpr const char* kBengDow[7] = {
        "নোংমাইজিং", "নিংথৌকাবা", "লৈপাকপোকপা", "য়ুমশকৈশা", "শগোলশেল", "ইরাই", "থাংজ"
    };
    static constexpr const char* kMteiDow[7] = {
        "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "ꯅꯤꯡꯊꯧꯀꯥꯕ", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "ꯌꯨꯝꯁꯀꯩꯁ", "ꯁꯒꯣꯜꯁꯦꯜ", "ꯏꯔꯥꯏ", "ꯊꯥꯡꯖ"
    };
    static constexpr const char* kEnManipuriDow[7] = {
        "Nongmaijing", "Ningthoukaba", "Leipakpokpa", "Yumsakeisa", "Sagolsen", "Irai", "Thangja"
    };
    static constexpr const char* kHiDow[7] = {
        "रवि", "सोम", "मंगल", "बुध", "गुरु", "शुक्र", "शनि"
    };
    int idx = wdSun0 % 7;
    if (loc == localization::LocaleId::MniMtei) return kMteiDow[idx];
    if (loc == localization::LocaleId::En) return kEnManipuriDow[idx];
    if (loc == localization::LocaleId::HiDeva) return kHiDow[idx];
    return kBengDow[idx];
}

const char* monthSecLabel(int month, localization::LocaleId loc) {
    static constexpr const char* kMNamesBeng[12] = {
        "জানুয়ারী","ফেব্রুয়ারী","মার্চ","এপ্রিল","মে","জুন",
        "জুলাই","আগস্ট","সেপ্টেম্বর","অক্টোবর","নভেম্বর","ডিসেম্বর"
    };
    static constexpr const char* kMNamesMtei[12] = {
        "ꯖꯥꯅꯨꯋꯥꯔꯤ","ꯐꯦꯕ꯭ꯔꯨꯋꯥꯔꯤ","ꯃꯥꯔ꯭ꯆ","ꯑꯦꯄ꯭ꯔꯤꯜ","ꯃꯦ","ꯖꯨꯟ",
        "ꯖꯨꯂꯥꯏ","ꯑꯣꯒꯁ꯭ꯠ","ꯁꯦꯞꯇꯦꯝꯕꯔ","ꯑꯣꯛꯇꯣꯕꯔ","ꯅꯚꯦꯝꯕꯔ","ꯗꯤꯁꯦꯝꯕꯔ"
    };
    if (month < 1 || month > 12) return "";
    if (loc == localization::LocaleId::MniMtei) return kMNamesMtei[month - 1];
    if (loc == localization::LocaleId::MniBeng) return kMNamesBeng[month - 1];
    return monthNameEn(month);
}

const char* fontForLocale(localization::LocaleId loc) {
    if (loc == localization::LocaleId::MniMtei) return "Noto Sans Meetei Mayek";
    if (loc == localization::LocaleId::MniBeng) return "Noto Sans Bengali";
    if (loc == localization::LocaleId::HiDeva) return "Noto Sans Devanagari";
    return "Noto Sans";
}

bool isAutoScriptFont(const std::string& f) {
    return f.empty() ||
           f == "Noto Sans" ||
           f == "Noto Sans Meetei Mayek" ||
           f == "Noto Sans Bengali" ||
           f == "Noto Sans Devanagari";
}

std::string pad2(int n) {
    return (n < 10 ? "0" : "") + std::to_string(n);
}

void tagCommon(DocObject& o, const std::string& tableId, const std::string& tableLabel,
               const std::string& role, int monthIdx) {
    o.metadata["tableId"] = tableId;
    o.metadata["tableLabel"] = tableLabel;
    o.metadata["calRole"] = role;
    o.metadata["calMonthIndex"] = std::to_string(monthIdx);
}

std::string resolveThabanText(const calendar::LunarEntry& te, localization::LocaleId script) {
    if (script == localization::LocaleId::MniMtei) {
        if (!te.displayMtei.empty()) return te.displayMtei;
        const std::string& src = !te.displayBeng.empty() ? te.displayBeng : te.rawLabel;
        return localization::convertManipuriScript(src, localization::LocaleId::MniMtei);
    }
    if (script == localization::LocaleId::MniBeng) {
        if (!te.displayBeng.empty()) return te.displayBeng;
        const std::string& src = !te.displayMtei.empty() ? te.displayMtei : te.rawLabel;
        return localization::convertManipuriScript(src, localization::LocaleId::MniBeng);
    }
    if (!te.rawLabel.empty()) {
        return localization::convertManipuriScript(te.rawLabel, localization::LocaleId::En);
    }
    if (!te.lunarMonthId.empty() && !te.lunarDay.empty()) {
        return localization::convertManipuriScript(te.lunarMonthId + " " + te.lunarDay, localization::LocaleId::En);
    }
    const std::string& src = !te.displayMtei.empty() ? te.displayMtei : te.displayBeng;
    return localization::convertManipuriScript(src, localization::LocaleId::En);
}

std::vector<std::string> extractMonthTokensFromLabel(const std::string& label) {
    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i < label.size();) {
        if (label[i] == '/') {
            parts.push_back(cur);
            cur.clear();
            ++i;
        } else if (i + 2 < label.size() &&
                   static_cast<unsigned char>(label[i]) == 0xE0u &&
                   static_cast<unsigned char>(label[i + 1]) == 0xA5u &&
                   static_cast<unsigned char>(label[i + 2]) == 0xA4u) { // Bengali danda '।'
            parts.push_back(cur);
            cur.clear();
            i += 3;
        } else {
            cur.push_back(label[i]);
            ++i;
        }
    }
    parts.push_back(cur);

    auto isTrailingStripCp = [](const std::string& s, size_t pos, size_t& lenOut) -> bool {
        unsigned char b0 = static_cast<unsigned char>(s[pos]);
        if (b0 == ' ' || b0 == '\t' || (b0 >= '0' && b0 <= '9') || b0 == '-' || b0 == '.' || b0 == ',') {
            lenOut = 1;
            return true;
        }
        if (pos + 2 < s.size()) {
            unsigned char b1 = static_cast<unsigned char>(s[pos + 1]);
            unsigned char b2 = static_cast<unsigned char>(s[pos + 2]);
            // Meitei Mayek digits U+ABF0..U+ABF9: EA AF B0..B9
            if (b0 == 0xEAu && b1 == 0xAFu && b2 >= 0xB0u && b2 <= 0xB9u) {
                lenOut = 3;
                return true;
            }
            // Bengali digits U+09E6..U+09EF: E0 A7 A6..AF
            if (b0 == 0xE0u && b1 == 0xA7u && b2 >= 0xA6u && b2 <= 0xAFu) {
                lenOut = 3;
                return true;
            }
            // Devanagari digits U+0966..U+096F: E0 A5 A6..AF
            if (b0 == 0xE0u && b1 == 0xA5u && b2 >= 0xA6u && b2 <= 0xAFu) {
                lenOut = 3;
                return true;
            }
        }
        return false;
    };

    std::vector<std::string> tokens;
    for (const auto& raw : parts) {
        size_t start = 0;
        size_t step = 0;
        while (start < raw.size() && isTrailingStripCp(raw, start, step)) {
            start += step;
        }
        size_t end = raw.size();
        while (end > start) {
            // Check 1-byte or 3-byte trailing digit/space/punct
            if (end >= start + 1) {
                size_t l1 = 0;
                if (isTrailingStripCp(raw, end - 1, l1) && l1 == 1) {
                    --end;
                    continue;
                }
            }
            if (end >= start + 3) {
                size_t l3 = 0;
                if (isTrailingStripCp(raw, end - 3, l3) && l3 == 3) {
                    end -= 3;
                    continue;
                }
            }
            break;
        }
        if (end > start) {
            tokens.push_back(raw.substr(start, end - start));
        }
    }
    return tokens;
}

std::string collectLunarMonthHeader(const calendar::MonthGrid& month,
                                    localization::LocaleId script) {
    std::vector<std::string> seen;
    auto addUnique = [&](std::string tok) {
        if (!tok.empty() && std::find(seen.begin(), seen.end(), tok) == seen.end()) {
            seen.push_back(std::move(tok));
        }
    };
    for (const auto& cell : month.cells) {
        if (cell.isContext || cell.thaban.empty()) continue;
        const auto& te = cell.thaban[0];
        std::string lm;
        if (script == localization::LocaleId::MniMtei) {
            if (!te.lunarMonthMtei.empty()) lm = te.lunarMonthMtei;
            else if (!te.lunarMonthBeng.empty()) lm = localization::convertManipuriScript(te.lunarMonthBeng, script);
            else if (!te.lunarMonthId.empty()) lm = localization::convertManipuriScript(te.lunarMonthId, script);
        } else if (script == localization::LocaleId::MniBeng) {
            if (!te.lunarMonthBeng.empty()) lm = te.lunarMonthBeng;
            else if (!te.lunarMonthMtei.empty()) lm = localization::convertManipuriScript(te.lunarMonthMtei, script);
            else if (!te.lunarMonthId.empty()) lm = localization::convertManipuriScript(te.lunarMonthId, script);
        } else {
            if (!te.lunarMonthId.empty()) lm = localization::convertManipuriScript(te.lunarMonthId, localization::LocaleId::En);
            else if (!te.lunarMonthMtei.empty()) lm = localization::convertManipuriScript(te.lunarMonthMtei, localization::LocaleId::En);
            else if (!te.lunarMonthBeng.empty()) lm = localization::convertManipuriScript(te.lunarMonthBeng, localization::LocaleId::En);
        }
        if (!lm.empty()) {
            addUnique(std::move(lm));
        } else {
            for (auto& tok : extractMonthTokensFromLabel(resolveThabanText(te, script))) {
                addUnique(std::move(tok));
            }
        }
    }
    std::string out;
    for (size_t i = 0; i < seen.size(); ++i) {
        if (i > 0) out += " / ";
        out += seen[i];
    }
    return out;
}

std::pair<int, int> autoGridForCount(int count) {
    if (count <= 1) return {1, 1};
    if (count == 2) return {2, 1};
    if (count == 3) return {3, 1};
    if (count == 4) return {2, 2};
    if (count <= 6) return {3, 2};
    if (count <= 9) return {3, 3};
    return {4, 3};
}

int parseMetaIntLocal(const DocObject& obj, const std::string& key, int def) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return def;
    try { return std::stoi(it->second); } catch (...) { return def; }
}

double parseMetaDoubleLocal(const DocObject& obj, const std::string& key, double def) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return def;
    try { return std::stod(it->second); } catch (...) { return def; }
}

bool isTopPos(CellLabelPlacement p) {
    return p == CellLabelPlacement::TopLeft || p == CellLabelPlacement::TopRight || p == CellLabelPlacement::TopCenter;
}
bool isBottomPos(CellLabelPlacement p) {
    return p == CellLabelPlacement::BottomLeft || p == CellLabelPlacement::BottomRight || p == CellLabelPlacement::BottomCenter;
}
bool isLeftRotPos(CellLabelPlacement p) {
    return p == CellLabelPlacement::LeftRotatedCCW || p == CellLabelPlacement::LeftRotatedCW;
}
bool isRightRotPos(CellLabelPlacement p) {
    return p == CellLabelPlacement::RightRotatedCW || p == CellLabelPlacement::RightRotatedCCW;
}

const char* alignForPlacement(CellLabelPlacement p) {
    switch (p) {
        case CellLabelPlacement::TopLeft:
        case CellLabelPlacement::BottomLeft:
            return "left";
        case CellLabelPlacement::TopRight:
        case CellLabelPlacement::BottomRight:
            return "right";
        default:
            return "center";
    }
}

const char* vAlignForPlacement(CellLabelPlacement p) {
    if (isTopPos(p)) return "top";
    if (isBottomPos(p)) return "bottom";
    return "middle";
}

const std::array<std::string, 33>& preservedStyleMetaKeys() {
    static const std::array<std::string, 33> kKeys = {
        "noFill", "cornerRadiusMm", "shapeVariant", "rotationDeg",
        "fontSizePt", "fontBold", "fontItalic", "fontUnderline", "fontStrike",
        "textUppercase", "textSmallCaps", "textSuperSub",
        "textAlign", "textVAlign",
        "letterSpacing", "lineHeightPct", "baselineShiftPt",
        "textHScale", "textVScale", "textPadMm",
        "textWarp", "textWarpBend",
        "textPathMode", "textPathOffsetPct",
        "textMode", "writingMode", "kOnlyBlack",
        "styleId", "styleOverrides",
        "textStrokeColor", "textStrokeWidthMm",
        "textShadowColor", "textShadowOffsetMm"
    };
    return kKeys;
}

struct StyleSnapshot {
    std::string fontFamily;
    Color fill;
    std::optional<Color> stroke;
    Micrometre strokeWidthUm = 0;
    double opacity = 1.0;
    std::map<std::string, std::string> meta;
};

StyleSnapshot captureStyle(const DocObject& o) {
    StyleSnapshot s;
    s.fontFamily = o.fontFamily;
    s.fill = o.fill;
    s.stroke = o.stroke;
    s.strokeWidthUm = o.strokeWidthUm;
    s.opacity = o.opacity;
    for (const auto& k : preservedStyleMetaKeys()) {
        if (auto it = o.metadata.find(k); it != o.metadata.end()) {
            s.meta[k] = it->second;
        }
    }
    if (o.metadata.count("generatedPt") && o.metadata.count("fontSizePt") &&
        o.metadata.at("fontSizePt")==o.metadata.at("generatedPt")) s.meta.erase("fontSizePt");
    if (auto it = o.metadata.find("textBgColor"); it != o.metadata.end()) {
        s.meta["textBgColor"] = it->second;
    }
    return s;
}

void applyStyle(DocObject& o, const StyleSnapshot& s) {
    if (o.kind == ObjectKind::Text || o.kind == ObjectKind::VariableText) {
        o.fontFamily = s.fontFamily;
    }
    o.fill = s.fill;
    o.stroke = s.stroke;
    o.strokeWidthUm = s.strokeWidthUm;
    o.opacity = s.opacity;
    if (s.meta.find("noFill") == s.meta.end()) {
        o.metadata.erase("noFill");
    }
    for (const auto& [k, v] : s.meta) {
        o.metadata[k] = v;
    }
}

// The print collection uses regular artwork and generated table objects so a
// saved project can still be edited without its template or a network connection.
struct PressPalette { Color ink, accent, pale; };
PressPalette pressPalette(PrintLayout layout) {
    switch (layout) {
    case PrintLayout::Panorama: return {makeRgb(12,54,73),makeRgb(14,112,132),makeRgb(220,240,246)};
    case PrintLayout::Triptych: return {makeRgb(60,31,56),makeRgb(161,53,87),makeRgb(251,231,233)};
    case PrintLayout::Portrait: return {makeRgb(29,52,45),makeRgb(74,103,55),makeRgb(238,242,222)};
    case PrintLayout::Mosaic: return {makeRgb(48,42,89),makeRgb(92,73,156),makeRgb(236,233,253)};
    case PrintLayout::Seasons: return {makeRgb(77,38,28),makeRgb(169,69,30),makeRgb(252,237,214)};
    case PrintLayout::Horizon: return {makeRgb(15,60,68),makeRgb(12,115,111),makeRgb(220,242,236)};
    case PrintLayout::Exhibit: return {makeRgb(19,42,79),makeRgb(37,89,164),makeRgb(224,236,255)};
    case PrintLayout::Filmstrip: return {makeRgb(73,23,35),makeRgb(170,45,59),makeRgb(252,230,227)};
    case PrintLayout::Lunar: return {makeRgb(13,75,58),makeRgb(186,119,39),makeRgb(241,244,222)};
    case PrintLayout::Campus: return {makeRgb(110,24,49),makeRgb(197,129,45),makeRgb(252,241,225)};
    case PrintLayout::Mount: return {makeRgb(19,45,86),makeRgb(0,130,146),makeRgb(223,242,245)};
    default: return {makeRgb(18,56,65),makeRgb(11,128,111),makeRgb(227,243,237)};
    }
}

void composePrintPage(Page& page,const BlankDocumentOptions& opts,CalendarTableOptions& table,
                      const std::string& years) {
    const auto layout=opts.printLayout;
    const auto palette=pressPalette(layout);
    const double w=umToMm(page.boxes.trimBox.w),h=umToMm(page.boxes.trimBox.h);
    const double x=umToMm(page.boxes.safeUm), y=std::max(13.0,x);
    const double width=w-2*x;
    const bool desk=layout==PrintLayout::Campus;
    const bool slim=layout==PrintLayout::Lunar;
    const double head=desk?20:slim?39:62;
    const double gap=desk?3:slim?5:7;
    const double badge=width*(desk?0.21:0.235);
    auto rect=[](double left,double top,double rw,double rh){
        return RectUm{mmToUm(left),mmToUm(top),mmToUm(rw),mmToUm(rh)};
    };
    auto add=[&](std::string name,ObjectKind kind,RectUm box,Color color)->DocObject& {
        DocObject o;
        o.name=name;
        o.kind=kind;
        o.bounds=box;
        o.fill=color;
        o.id=page.id+"-press-"+std::to_string(page.objects.size());
        o.zOrder=kind==ObjectKind::Text?7:5;
        if(kind==ObjectKind::Image) o.metadata["placeholder"]="1";
        page.objects.push_back(std::move(o));
        return page.objects.back();
    };
    auto text=[&](std::string name,std::string value,RectUm box,Color color,double pt)->DocObject& {
        auto& o=add(name,ObjectKind::Text,box,color);
        o.fontFamily="Noto Sans";
        o.text=value;
        o.metadata={{"textAlign","left"},{"textVAlign","middle"},{"textMode","paragraph"},
                    {"fontBold","1"},{"fontSizePt",fmtDouble(fitCaption(o,pt,7))}};
        return o;
    };
    const Color white=makeRgb(255,255,255);
    if (isPhotoLayout(layout)) {
        // The header, picture frames and footer are separate native layers.
        // Only the table owns the date range and the space between the bands.
        const bool side=layout==PrintLayout::Portrait || layout==PrintLayout::Mosaic;
        const bool bottomStrip=layout==PrintLayout::Filmstrip;
        const bool insetHeading=layout==PrintLayout::Seasons || layout==PrintLayout::Exhibit;
        const bool reverse=layout==PrintLayout::Triptych || layout==PrintLayout::Mosaic ||
                           layout==PrintLayout::Horizon;
        const double unit=std::min(w,h)/297;
        const double gutter=3.2*unit;
        const double headH=(opts.subtitle.empty()?27:36)*unit;
        const double footH=(opts.footer.empty() && opts.contact.empty()?5:17)*unit;
        const double footY=h-x-footH;
        const double bodyH=footY-y-headH-2*gutter;
        const double band=bodyH*(layout==PrintLayout::Exhibit?0.29:
            layout==PrintLayout::Horizon?0.54:bottomStrip?0.35:0.51);
        const double headY=y+(insetHeading?band+gutter:0);
        const double badgeW=std::min(width*0.25,unit*71);
        const double pad=unit*5;
        auto linked=[&](std::string key,std::string label,std::string copy,RectUm box,
                        Color col,double size,const char* align) {
            if(copy.empty())return;
            auto& t=text(label,copy,box,col,size);
            t.metadata["masterText"]="1";
            t.metadata["designSource"]="photo-"+key;
            t.metadata["textAlign"]=align;
        };
        const bool dark=reverse || insetHeading;
        if(dark) add("Header band",ObjectKind::Rect,rect(x,headY,width,headH),palette.ink);
        const double badgeX=reverse?x:w-x-badgeW;
        add("Year panel",ObjectKind::Rect,rect(badgeX,headY,badgeW,headH),dark?palette.accent:palette.ink);
        double headingX=reverse?x+badgeW+pad:x+(dark?pad:0);
        double headingW=width-badgeW-2*pad;
        if(!opts.logoData.empty() && !opts.logoPath.empty() && opts.logoWidth>0 && opts.logoHeight>0) {
            const double scale=std::min(headH*0.82/opts.logoHeight,width*0.16/opts.logoWidth);
            const double lw=opts.logoWidth*scale,lh=opts.logoHeight*scale;
            auto& logo=add("Header logo",ObjectKind::Image,rect(headingX,headY+(headH-lh)/2,lw,lh),white);
            logo.metadata.erase("placeholder");
            logo.assetPath=opts.logoPath;
            logo.imagePixelW=opts.logoWidth;
            logo.imagePixelH=opts.logoHeight;
            headingX+=lw+pad;
            headingW-=lw+pad;
        }
        const bool twoLines=!opts.subtitle.empty();
        linked("title","Header",opts.title,rect(headingX,headY+unit,headingW,headH*(twoLines?0.61:0.91)),
               dark?white:palette.ink,unit*39,"left");
        linked("subtitle","Subtitle",opts.subtitle,rect(headingX,headY+headH*0.61,headingW,headH*0.33),
               dark?white:palette.accent,unit*17,"left");
        auto& stamp=text("Calendar year",years,rect(badgeX+unit,headY,badgeW-2*unit,headH),
                         white,unit*(years.size()>4?25:54));
        stamp.metadata["autoYear"]=years;
        stamp.metadata["textMode"]="point";
        stamp.metadata["textAlign"]="center";
        const bool lightFoot=reverse || bottomStrip;
        if(lightFoot) add("Footer rule",ObjectKind::Rect,rect(x,footY,width,unit),palette.accent);
        else add("Footer band",ObjectKind::Rect,rect(x,footY,width,footH),palette.ink);
        const Color footInk=lightFoot?palette.ink:white;
        const double split=opts.contact.empty()?width:width*0.56;
        linked("footer","Footer",opts.footer,rect(x+pad,footY,split-2*pad,footH),footInk,unit*16,"left");
        const double contactW=opts.footer.empty()?width:width-split;
        linked("contact","Contact",opts.contact,rect(w-x-contactW+pad,footY,contactW-2*pad,footH),
               footInk,unit*15,"right");
        auto picture=[&](double px,double py,double pw,double ph){
            auto& frame=add("Photo",ObjectKind::Image,rect(px,py,pw,ph),palette.pale);
            frame.name=pw>ph*1.45?"Wide photo":ph>pw*1.2?"Portrait photo":"Photo";
        };
        const double top=y+headH+gutter;
        const double photoY=insetHeading?y:bottomStrip?footY-gutter-band:top;
        if(side) {
            const double photoW=width*(layout==PrintLayout::Portrait?0.51:0.54);
            if(layout==PrintLayout::Portrait) {
                picture(x,top,photoW,bodyH);
                table.bounds=rect(x+photoW+gutter,top,width-photoW-gutter,bodyH);
            } else {
                const double half=(photoW-gutter)/2;
                const double high=(bodyH-gutter)/2;
                const double start=w-x-photoW;
                for(int k=0;k<4;++k)picture(start+(k%2)*(half+gutter),top+(k/2)*(high+gutter),half,high);
                table.bounds=rect(x,top,width-photoW-gutter,bodyH);
            }
        } else {
            if(layout==PrintLayout::Triptych || layout==PrintLayout::Exhibit) {
                const double wide=(width-gutter)*0.63;
                const double small=width-gutter-wide;
                const double half=(band-gutter)/2;
                picture(x,photoY,wide,band);
                const int across=layout==PrintLayout::Exhibit?2:1;
                const double col=(small-(across-1)*gutter)/across;
                for(int k=0;k<2*across;++k)
                    picture(x+wide+gutter+(k%across)*(col+gutter),photoY+(k/across)*(half+gutter),col,half);
            } else if(bottomStrip) {
                const double col=(width-2*gutter)/3;
                for (int k=0;k<3;++k) picture(x+k*(col+gutter),photoY,col,band);
            } else picture(x,photoY,width,band);
            table.bounds=rect(x,bottomStrip?top:top+band+gutter,width,bodyH-band-gutter);
        }
        table.cols=std::min(3,table.monthCount);
        table.rows=(table.monthCount+table.cols-1)/table.cols;
        table.printLayout=layout;
        return;
    }
    add("Year panel",ObjectKind::Rect,rect(w-x-badge,y,badge,head),palette.ink);
    add("Masthead rule",ObjectKind::Rect,rect(x,y,width-badge-gap,head*0.055),palette.accent);
    const double leftWidth=width-badge-2*gap;
    auto& title=text("Organisation",opts.title,rect(x,y+head*0.12,leftWidth,head*0.83),
                     palette.ink,head*1.33);
    title.metadata["masterText"]="1";
    title.metadata["designSource"]="press-title";
    auto& year=text("Calendar year",years,rect(w-x-badge+1,y,badge-2,head),white,
                    std::min(head*1.55,badge/(years.size()>4?2.15:1.02)));
    year.metadata["textAlign"]="center";
    year.metadata["autoYear"]=years;
    double top=y+head+gap;
    double left=x;
    if (layout==PrintLayout::Mount) {
        const double band=h*0.19;
        const double large=(width-2*gap)*0.50;
        const double small=(width-2*gap-large)/2;
        add("Feature photo",ObjectKind::Image,rect(x,top,large,band),palette.pale);
        for(int i=0;i<2;++i) add("Detail photo "+std::to_string(i+1),ObjectKind::Image,
            rect(x+large+gap+i*(small+gap),top,small,band),palette.pale);
        top+=band+gap;
    } else if(desk) {
        const double photo=width*0.30;
        add("Monthly photo",ObjectKind::Image,rect(x,top,photo,h-top-x-gap),palette.pale);
        left+=photo+gap;
    }
    const double bottom=h-x-gap;
    add("Closing rule",ObjectKind::Rect,rect(x,h-x-gap*0.45,width,gap*0.45),palette.accent);
    table.bounds=rect(left,top,w-x-left,bottom-top);
    table.cols=desk||slim?1:3;
    table.rows=(table.monthCount+table.cols-1)/table.cols;
    table.printLayout=layout;
}

std::string roleStyleKey(const DocObject& o) {
    auto it = o.metadata.find("calRole");
    if (it == o.metadata.end()) return "";
    const std::string& role = it->second;
    if (role == "dateNum") {
        if (o.metadata.count("isContext") && o.metadata.at("isContext") == "1") return "dateNum:context";
        if (o.metadata.count("isHoliday") && o.metadata.at("isHoliday") == "1") return "dateNum:holiday";
        if (o.metadata.count("isSunday") && o.metadata.at("isSunday") == "1") return "dateNum:sunday";
        return "dateNum";
    }
    if (role == "dowText") {
        if (o.metadata.count("isSunday") && o.metadata.at("isSunday") == "1") return "dowText:sunday";
        return "dowText";
    }
    return role;
}

} // namespace

std::vector<DocObject> CalendarTableGenerator::generate(
    const calendar::CalendarModel& calendar,
    const CalendarTableOptions& opts
) {
    std::vector<DocObject> out;
    if (calendar.months.empty()) return out;

    int totalAvail = static_cast<int>(calendar.months.size());
    int startIdx = std::clamp(opts.startMonthIndex, 0, totalAvail - 1);
    int mCount = std::clamp(opts.monthCount, 1, std::min(12, totalAvail - startIdx));

    int cols = opts.cols;
    int rows = opts.rows;
    if (mCount == 1) {
        cols = 1;
        rows = 1;
    } else if (cols < 1 || rows < 1 || cols * rows < mCount) {
        auto [ac, ar] = autoGridForCount(mCount);
        cols = ac;
        rows = ar;
    }

    RectUm target = opts.bounds;
    if (!target.isValid()) {
        target = {mmToUm(20.0), mmToUm(120.0), mmToUm(257.0), mmToUm(250.0)};
    }

    const auto& firstM = calendar.months[static_cast<size_t>(startIdx)];
    std::string tableId = opts.tableId;
    if (tableId.empty()) {
        tableId = "caltbl-" + std::to_string(firstM.year) + "-" + pad2(firstM.month);
        if (mCount > 1) tableId += "-x" + std::to_string(mCount);
    }
    std::string tableLabel;
    if (mCount == 1) {
        tableLabel = std::string(monthNameEn(firstM.month)) + " " + std::to_string(firstM.year);
    } else {
        const auto& lastM = calendar.months[static_cast<size_t>(startIdx + mCount - 1)];
        tableLabel = std::string(monthShortEn(firstM.month)) + " " + std::to_string(firstM.year) +
                     " - " + std::string(monthShortEn(lastM.month)) + " " + std::to_string(lastM.year);
    }

    double baseX = umToMm(target.x);
    double baseY = umToMm(target.y);
    double baseW = umToMm(target.w);
    double baseH = umToMm(target.h);

    double gapMm = (mCount > 1) ? std::max(1.5, opts.monthGapMm) : 0.0;
    double slotW = (baseW - gapMm * (cols - 1)) / static_cast<double>(cols);
    const bool directory=opts.printLayout==PrintLayout::Journal && mCount==12 &&
                         baseW>400 && baseH>500 && !opts.includeLegend;
    const double keyHeight=directory?baseH*0.18:0.0;
    std::vector<DocObject> entries;
    double slotH = (baseH - keyHeight - gapMm * (rows - 1)) / static_cast<double>(rows);
    if (slotW < 10.0 || slotH < 10.0) return out;

    const bool isMini = (mCount > 1);
    const Color borderColor = makeRgb(203, 213, 225);  // #CBD5E1 hairline
    const auto press=opts.printLayout!=PrintLayout::Standard;
    const auto palette=pressPalette(opts.printLayout);
    const Color headerBg    = press?palette.ink:makeRgb(241, 245, 249);  // #F1F5F9 neutral
    const Color dowBgCol    = press?palette.pale:makeRgb(248, 250, 252);  // #F8FAFC neutral
    const Color textDark    = makeRgb(15, 23, 42);     // #0F172A
    const Color textMid     = makeRgb(30, 41, 59);     // #1E293B
    const Color textMuted   = makeRgb(71, 85, 105);    // #475569
    const Color textAdj     = makeRgb(148, 163, 184);  // #94A3B8
    const Color textAccent  = makeRgb(192, 0, 0);      // #C00000 Sunday / Holiday

    const auto primary = opts.primaryDict.locale == "mni-Mtei" ? localization::LocaleId::MniMtei
                       : opts.primaryDict.locale == "mni-Beng" ? localization::LocaleId::MniBeng
                       : opts.primaryDict.locale == "hi-Deva" ? localization::LocaleId::HiDeva
                       : localization::LocaleId::En;
    const auto holidayLanguage=opts.holidayLocale.empty()?primary:
        opts.holidayLocale=="mni-Mtei"?localization::LocaleId::MniMtei:
        opts.holidayLocale=="mni-Beng"?localization::LocaleId::MniBeng:
        opts.holidayLocale=="hi-Deva"?localization::LocaleId::HiDeva:localization::LocaleId::En;
    const auto& weekdayDict=opts.weekdayDict.locale.empty()?opts.primaryDict:opts.weekdayDict;
    const auto weekdayLanguage=weekdayDict.locale=="mni-Mtei"?localization::LocaleId::MniMtei:
        weekdayDict.locale=="mni-Beng"?localization::LocaleId::MniBeng:
        weekdayDict.locale=="hi-Deva"?localization::LocaleId::HiDeva:localization::LocaleId::En;
    auto holidayName = [primary=holidayLanguage](const calendar::HolidayEntry& h) -> const std::string& {
        if (primary == localization::LocaleId::MniMtei && !h.nameMniMtei.empty()) return h.nameMniMtei;
        if (primary == localization::LocaleId::MniBeng && !h.nameMniBeng.empty()) return h.nameMniBeng;
        if (primary == localization::LocaleId::HiDeva && !h.nameHi.empty()) return h.nameHi;
        if (!h.nameEn.empty()) return h.nameEn;
        if (!h.nameMniMtei.empty()) return h.nameMniMtei;
        if (!h.nameMniBeng.empty()) return h.nameMniBeng;
        return h.nameHi;
    };
    int seq = 0;
    auto nextId = [&](const std::string& role) {
        ++seq;
        return tableId + "-" + role + "-" + std::to_string(seq);
    };

    for (int mi = 0; mi < mCount; ++mi) {
        int mIdx = startIdx + mi;
        const auto& month = calendar.months[static_cast<size_t>(mIdx)];
        int mr = mi / cols;
        int mc = mi % cols;
        double mx = baseX + mc * (slotW + gapMm);
        double my = baseY + mr * (slotH + gapMm);
        std::string mPrefix = isMini ? (std::string(monthShortEn(month.month)) + " ") : "";

        // Reserve space at bottom for holiday legend if requested
        std::vector<std::pair<int, std::string>> monthHolidays;
        if (opts.includeLegend) {
            for (const auto& cell : month.cells) {
                if (cell.isContext) continue;
                const auto iso = cell.date.toIsoString();
                if (opts.events.count(iso)) monthHolidays.emplace_back(cell.date.day, opts.events.at(iso));
                if (opts.captions.count(iso)) {
                    monthHolidays.emplace_back(cell.date.day, opts.captions.at(iso));
                    continue;
                }
                for (const auto& h : cell.holidays) {
                    const auto& hName = holidayName(h);
                    if (!hName.empty()) {
                        monthHolidays.emplace_back(cell.date.day, hName);
                    }
                }
            }
        }
        double legendH = 0.0;
        if (opts.includeLegend && !isMini) {
            legendH = std::min(slotH * 0.18, 42.0);
        } else if (opts.includeLegend && isMini && !monthHolidays.empty()) {
            legendH = slotH * 0.15;
        }
        double gridH = std::max(8.0, slotH - (legendH > 0.0 ? (legendH + 2.5) : 0.0));

        double headerH = opts.includeMonthTitle
                             ? (isMini ? std::clamp(gridH * 0.15, 4.5, 11.0)
                                       : std::clamp(gridH * 0.11, 10.0, 22.0))
                             : 0.0;
        double dowH = opts.includeWeekdayRow
                          ? (isMini ? std::clamp(gridH * 0.12, 3.6, 8.5)
                                    : std::clamp(gridH * 0.095, 7.5, 16.0))
                          : 0.0;
        double bodyY = my + headerH + dowH;
        double bodyH = std::max(4.0, gridH - headerH - dowH);

        int gridRows = std::max(1, month.rows);
        double weekColW = (opts.includeIsoWeeks && !isMini) ? (slotW * 0.075) : 0.0;
        double cellW = (slotW - weekColW) / 7.0;
        double cellH = bodyH / static_cast<double>(gridRows);
        int startDow = static_cast<int>(month.firstWeekday);

        // 1. Month Header Bar + Month Title + Bilingual Lunar Header
        if (opts.includeMonthTitle) {
            if (opts.gridMode != TableGridMode::Borderless) {
                DocObject bg;
                bg.id = nextId("hdrbg");
                bg.kind = ObjectKind::Rect;
                bg.name = mPrefix + "Header Bar";
                bg.bounds = {mmToUm(mx), mmToUm(my), mmToUm(slotW), mmToUm(headerH)};
                bg.zOrder = opts.baseZOrder;
                bg.fill = headerBg;
                bg.stroke = borderColor;
                bg.strokeWidthUm = mmToUm(0.25);
                if (opts.gridMode == TableGridMode::HorizontalLines) {
                    bg.bounds = {mmToUm(mx), mmToUm(my + headerH - 0.3), mmToUm(slotW), mmToUm(0.3)};
                    bg.fill = borderColor;
                    bg.stroke.reset();
                    bg.strokeWidthUm = 0;
                }
                tagCommon(bg, tableId, tableLabel, "tableHeaderBg", mIdx);
                out.push_back(std::move(bg));
            }

            std::string mKey = "month." + std::to_string(month.month);
            std::string mLabel = toUpperAscii(opts.primaryDict.lookup(mKey, monthNameEn(month.month)));
            std::string fullTitle = mLabel + " " + localization::formatInt(month.year, opts.numeralScript);

            double titleFontPt = std::clamp((headerH * (isMini ? 0.56 : 0.52)) / kMmPerPt, 5.5, 42.0);
            double padX = isMini ? 1.5 : 3.5;

            DocObject mt;
            mt.id = nextId("mtitle");
            mt.kind = ObjectKind::Text;
            mt.name = mPrefix + "Month Title";
            mt.text = fullTitle;
            mt.fontFamily = fontForLocale(primary);
            double titleW = opts.includeBilingualMonth ? (slotW * 0.48 - 2*padX) : (slotW - padX * 2.0);
            if (isMini) titleFontPt = std::min(titleFontPt, (titleW-padX)/(kMmPerPt*10.4));
            mt.bounds = {mmToUm(mx + padX), mmToUm(my), mmToUm(std::max(4.0, titleW)), mmToUm(headerH)};
            mt.zOrder = opts.baseZOrder + 2;
            mt.fill = textDark;
            mt.metadata["fontSizePt"] = fmtDouble(titleFontPt);
            mt.metadata["fontBold"] = "1";
            mt.metadata["textAlign"] = "left";
            mt.metadata["textVAlign"] = "middle";
            mt.metadata["textMode"] = "point";
            mt.metadata["styleId"] = "style-month-title";
            mt.metadata["separateHeading"]="1";
            tagCommon(mt, tableId, tableLabel, "monthTitle", mIdx);
            out.push_back(std::move(mt));

            if (opts.includeBilingualMonth) {
                std::string secText = (opts.thabanScript == localization::LocaleId::En)
                                          ? std::string{}
                                          : std::string(monthSecLabel(month.month, opts.thabanScript));
                if (primary == opts.thabanScript && primary != localization::LocaleId::En)
                    secText = monthNameEn(month.month);
                if (opts.includeThaban) {
                    std::string lunarRange = collectLunarMonthHeader(month, opts.thabanScript);
                    if (!lunarRange.empty()) {
                        if (!secText.empty()) secText += "  |  ";
                        secText += lunarRange;
                    }
                }
                if (secText.empty() && opts.thabanScript == localization::LocaleId::En) {
                    secText = monthSecLabel(month.month, opts.thabanScript);
                }
                if (!secText.empty()) {
                    double smFontPt = std::clamp((headerH * (isMini ? 0.34 : 0.34)) / kMmPerPt, 4.5, 24.0);
                    DocObject sm;
                    sm.id = nextId("subm");
                    sm.kind = ObjectKind::Text;
                    sm.name = mPrefix + "Lunar Month";
                    sm.text = secText;
                    sm.fontFamily = fontForLocale(opts.thabanScript);
                    double smX = mx + slotW * 0.48;
                    double smW = std::max(4.0, slotW * 0.52 - padX);
                    sm.bounds = {mmToUm(smX), mmToUm(my), mmToUm(smW), mmToUm(headerH)};
                    sm.zOrder = opts.baseZOrder + 2;
                    sm.fill = textMuted;
                    sm.metadata["fontSizePt"] = fmtDouble(smFontPt);
                    sm.metadata["fontBold"] = "0";
                    sm.metadata["textAlign"] = "right";
                    sm.metadata["textVAlign"] = "middle";
                    sm.metadata["textMode"] = "point";
                    tagCommon(sm, tableId, tableLabel, "subMonth", mIdx);
                    out.push_back(std::move(sm));
                }
            }
        }

        // 2. Weekday Header Row (7 individual cells)
        if (opts.includeWeekdayRow) {
            if (weekColW > 0.1) {
                if (opts.gridMode == TableGridMode::GridBoxes) {
                    DocObject wkBg;
                    wkBg.id = nextId("wkbg");
                    wkBg.kind = ObjectKind::Rect;
                    wkBg.name = mPrefix + "Week Col Header Bg";
                    wkBg.bounds = {mmToUm(mx), mmToUm(my + headerH), mmToUm(weekColW), mmToUm(dowH)};
                    wkBg.zOrder = opts.baseZOrder;
                    wkBg.fill = dowBgCol;
                    wkBg.stroke = borderColor;
                    wkBg.strokeWidthUm = mmToUm(0.25);
                    tagCommon(wkBg, tableId, tableLabel, "dowBg", mIdx);
                    out.push_back(std::move(wkBg));
                }
                DocObject wkTxt;
                wkTxt.id = nextId("wkt");
                wkTxt.kind = ObjectKind::Text;
                wkTxt.name = mPrefix + "WK Label";
                wkTxt.text = "WK";
                wkTxt.fontFamily = "Noto Sans";
                wkTxt.bounds = {mmToUm(mx), mmToUm(my + headerH), mmToUm(weekColW), mmToUm(dowH)};
                wkTxt.zOrder = opts.baseZOrder + 2;
                wkTxt.fill = textMuted;
                wkTxt.metadata["fontSizePt"] = fmtDouble(std::clamp((dowH * 0.36) / kMmPerPt, 4.5, 14.0));
                wkTxt.metadata["fontBold"] = "1";
                wkTxt.metadata["textAlign"] = "center";
                wkTxt.metadata["textVAlign"] = "middle";
                tagCommon(wkTxt, tableId, tableLabel, "isoWeekHeader", mIdx);
                out.push_back(std::move(wkTxt));
            }

            for (int c = 0; c < 7; ++c) {
                int wd = (startDow + c) % 7;
                bool isSun = (wd == 0);
                double cx = mx + weekColW + c * cellW;
                double cy = my + headerH;
                std::string enLabel = weekdayDict.lookup("weekday." + std::to_string(wd) + ".short",
                                                              weekdayShortEn(wd));
                if (opts.gridMode == TableGridMode::GridBoxes) {
                    DocObject dbg;
                    dbg.id = nextId("dowbg");
                    dbg.kind = ObjectKind::Rect;
                    dbg.name = mPrefix + enLabel + " Bg";
                    dbg.bounds = {mmToUm(cx), mmToUm(cy), mmToUm(cellW), mmToUm(dowH)};
                    dbg.zOrder = opts.baseZOrder;
                    dbg.fill = dowBgCol;
                    dbg.stroke = borderColor;
                    dbg.strokeWidthUm = mmToUm(0.25);
                    if (isSun) dbg.metadata["isSunday"] = "1";
                    tagCommon(dbg, tableId, tableLabel, "dowBg", mIdx);
                    out.push_back(std::move(dbg));
                } else if (opts.gridMode == TableGridMode::HorizontalLines) {
                    DocObject dline;
                    dline.id = nextId("dowln");
                    dline.kind = ObjectKind::Rect;
                    dline.name = mPrefix + enLabel + " Rule";
                    dline.bounds = {mmToUm(cx), mmToUm(cy + dowH - 0.3), mmToUm(cellW), mmToUm(0.3)};
                    dline.zOrder = opts.baseZOrder;
                    dline.fill = borderColor;
                    if (isSun) dline.metadata["isSunday"] = "1";
                    tagCommon(dline, tableId, tableLabel, "dowBg", mIdx);
                    out.push_back(std::move(dline));
                }

                std::string label = enLabel;
                std::string dowFont = fontForLocale(weekdayLanguage);
                const bool showSecDow = opts.includeBilingualWeekdays && (!isMini || (dowH >= 5.5 && cellW >= 11.0));
                if (showSecDow) {
                    label += "\n";
                    label += weekdayLanguage == opts.secondaryWeekdayLocale && weekdayLanguage != localization::LocaleId::En
                                 ? weekdayShortEn(wd) : weekdaySecLabel(wd, opts.secondaryWeekdayLocale);
                }
                double dowPt = showSecDow
                                   ? std::clamp((dowH * 0.28) / kMmPerPt, 3.6, 16.0)
                                   : std::clamp((dowH * (isMini ? 0.44 : 0.40)) / kMmPerPt, 4.0, 18.0);
                DocObject dt;
                // Leave room for the longest localized weekday in each column.
                dowPt = std::min(dowPt,std::max(3.6,(cellW-1.0)/(kMmPerPt*7.2)));
                dt.id = nextId("dow");
                dt.kind = ObjectKind::Text;
                dt.name = mPrefix + enLabel;
                dt.text = label;
                dt.fontFamily = dowFont;
                dt.bounds = {mmToUm(cx + 0.5), mmToUm(cy), mmToUm(std::max(2.0, cellW - 1.0)), mmToUm(dowH)};
                dt.zOrder = opts.baseZOrder + 2;
                dt.fill = isSun ? textAccent : textMid;
                dt.metadata["fontSizePt"] = fmtDouble(dowPt);
                dt.metadata["fontBold"] = "1";
                dt.metadata["textAlign"] = "center";
                dt.metadata["textVAlign"] = "middle";
                dt.metadata["lineHeightPct"] = "112";
                dt.metadata["textMode"] = "point";
                dt.metadata["styleId"] = "style-weekday";
                if (isSun) {
                    dt.metadata["isSunday"] = "1";
                    dt.metadata["styleOverrides"] = "fill";
                }
                tagCommon(dt, tableId, tableLabel, "dowText", mIdx);
                out.push_back(std::move(dt));
            }
        }

        // 3. ISO Week numbers (left column)
        if (opts.includeIsoWeeks && !isMini && weekColW > 0.1) {
            for (int r = 0; r < gridRows; ++r) {
                std::optional<int> isoW;
                for (const auto& cell : month.cells) {
                    if (cell.row == r && cell.isoWeek.has_value()) {
                        isoW = cell.isoWeek;
                        if (cell.col == 0) break;
                    }
                }
                if (!isoW.has_value()) continue;
                double ry = bodyY + r * cellH;
                if (opts.gridMode == TableGridMode::GridBoxes) {
                    DocObject wb;
                    wb.id = nextId("isobg");
                    wb.kind = ObjectKind::Rect;
                    wb.name = mPrefix + "Week " + std::to_string(*isoW) + " Bg";
                    wb.bounds = {mmToUm(mx), mmToUm(ry), mmToUm(weekColW), mmToUm(cellH)};
                    wb.zOrder = opts.baseZOrder;
                    wb.fill = dowBgCol;
                    wb.metadata["noFill"] = "1";
                    wb.stroke = borderColor;
                    wb.strokeWidthUm = mmToUm(0.25);
                    tagCommon(wb, tableId, tableLabel, "cellBg", mIdx);
                    out.push_back(std::move(wb));
                }
                DocObject wt;
                wt.id = nextId("iso");
                wt.kind = ObjectKind::Text;
                wt.name = mPrefix + "Week " + std::to_string(*isoW);
                wt.text = localization::formatInt(*isoW, opts.numeralScript);
                wt.fontFamily = "Noto Sans";
                wt.bounds = {mmToUm(mx), mmToUm(ry), mmToUm(weekColW), mmToUm(cellH)};
                wt.zOrder = opts.baseZOrder + 3;
                wt.fill = textMuted;
                wt.metadata["fontSizePt"] = fmtDouble(std::clamp((cellH * 0.20) / kMmPerPt, 4.5, 13.0));
                wt.metadata["textAlign"] = "center";
                wt.metadata["textVAlign"] = "middle";
                wt.metadata["textMode"] = "point";
                tagCommon(wt, tableId, tableLabel, "isoWeek", mIdx);
                out.push_back(std::move(wt));
            }
        }

        // Precompute table-consistent cell margins for large cell-filling dates (single & multi-month)
        const bool thActive = opts.includeThaban && (cellW >= 4.0 && cellH >= 4.0);
        const bool holActive = !directory && (opts.includeHolidays || !opts.events.empty()) && (cellW >= 4.0 && cellH >= 4.0);
        const CellLabelPlacement thPos = opts.thabanPlacement;
        const CellLabelPlacement holPos = opts.holidayPlacement;

        const bool sameTop = thActive && holActive && isTopPos(thPos) && isTopPos(holPos);
        const bool splitTopLR = sameTop &&
            ((thPos == CellLabelPlacement::TopLeft && holPos == CellLabelPlacement::TopRight) ||
             (thPos == CellLabelPlacement::TopRight && holPos == CellLabelPlacement::TopLeft));
        const bool stackTop = sameTop && !splitTopLR;

        const bool sameBot = thActive && holActive && isBottomPos(thPos) && isBottomPos(holPos);
        const bool splitBotLR = sameBot &&
            ((thPos == CellLabelPlacement::BottomLeft && holPos == CellLabelPlacement::BottomRight) ||
             (thPos == CellLabelPlacement::BottomRight && holPos == CellLabelPlacement::BottomLeft));
        const bool stackBot = sameBot && !splitBotLR;

        const bool bothLeftRot = thActive && holActive && isLeftRotPos(thPos) && isLeftRotPos(holPos);
        const bool bothRightRot = thActive && holActive && isRightRotPos(thPos) && isRightRotPos(holPos);

        const double padX = isMini ? std::clamp(cellW * 0.04, 0.25, 0.7) : 1.1;
        const double padY = isMini ? std::clamp(cellH * 0.03, 0.2, 0.55) : 0.9;
        const double topStripH = ((thActive && isTopPos(thPos)) || (holActive && isTopPos(holPos)))
                                     ? (stackTop ? cellH * 0.30 : cellH * 0.175)
                                     : padY;
        const double botStripH = ((thActive && isBottomPos(thPos)) || (holActive && isBottomPos(holPos)))
                                     ? (stackBot ? cellH * 0.31 : cellH * 0.195)
                                     : padY;
        const double leftStripW = ((thActive && isLeftRotPos(thPos)) || (holActive && isLeftRotPos(holPos)))
                                      ? (bothLeftRot ? cellW * 0.30 : (holActive && isLeftRotPos(holPos) ? cellW * 0.21 : cellW * 0.165))
                                      : padX;
        const double rightStripW = ((thActive && isRightRotPos(thPos)) || (holActive && isRightRotPos(holPos)))
                                       ? (bothRightRot ? cellW * 0.30 : (holActive && isRightRotPos(holPos) ? cellW * 0.21 : cellW * 0.165))
                                       : padX;
        const double dateScale = std::clamp(opts.dateSizeScale, 0.35, 1.60);
        const double minStripBoxMm = isMini ? 1.3 : 2.6;
        double cx = 0.0;
        double cy = 0.0;

        auto assignSubLabelPlacement = [&](DocObject& lbl, CellLabelPlacement pos, int slotOrder, bool allowMultiLineGrow) {
            const double xInner = cx + leftStripW;
            const double wInner = std::max(isMini ? 2.0 : 3.5, cellW - leftStripW - rightStripW);

            if (isTopPos(pos)) {
                double y0 = cy + padY;
                double hAvail = std::max(minStripBoxMm, topStripH - padY * 0.5);
                double bx = xInner;
                double bw = wInner;
                double by = y0;
                double bh = hAvail;
                if (splitTopLR) {
                    bw = std::max(isMini ? 1.8 : 3.0, wInner * 0.49);
                    if (pos == CellLabelPlacement::TopRight) bx = xInner + wInner - bw;
                } else if (stackTop) {
                    bh = std::max(minStripBoxMm * 0.75, hAvail * 0.50);
                    by = y0 + slotOrder * bh;
                } else if (allowMultiLineGrow) {
                    bh = std::max(hAvail, cellH * 0.25);
                }
                lbl.bounds = {mmToUm(bx), mmToUm(by), mmToUm(bw), mmToUm(bh)};
                lbl.metadata["textAlign"] = alignForPlacement(pos);
                lbl.metadata["textVAlign"] = "top";
                lbl.metadata.erase("rotationDeg");
                return;
            }

            if (isBottomPos(pos)) {
                double hAvail = std::max(minStripBoxMm, botStripH - padY * 0.5);
                double bx = xInner;
                double bw = wInner;
                double bh = hAvail;
                double by = cy + cellH - padY * 0.6 - bh;
                if (splitBotLR) {
                    bw = std::max(isMini ? 1.8 : 3.0, wInner * 0.49);
                    if (pos == CellLabelPlacement::BottomRight) bx = xInner + wInner - bw;
                } else if (stackBot) {
                    bh = std::max(minStripBoxMm * 0.75, hAvail * 0.50);
                    by = (cy + cellH - padY * 0.6 - hAvail) + slotOrder * bh;
                } else if (allowMultiLineGrow) {
                    bh = std::max(hAvail, cellH * 0.28);
                    by = cy + cellH - padY * 0.6 - bh;
                }
                lbl.bounds = {mmToUm(bx), mmToUm(by), mmToUm(bw), mmToUm(bh)};
                lbl.metadata["textAlign"] = alignForPlacement(pos);
                lbl.metadata["textVAlign"] = "bottom";
                lbl.metadata.erase("rotationDeg");
                return;
            }

            // Rotated vertical edge placement (-90 or +90 deg around bounds center)
            double vTop = cy + (topStripH > padY * 1.5 ? topStripH * 0.85 : padY);
            double vBot = cy + cellH - (botStripH > padY * 1.5 ? botStripH * 0.85 : padY);
            double vLen = std::max(isMini ? 2.4 : 4.0, vBot - vTop);
            double stripCy = (vTop + vBot) * 0.5;
            double boxH = minStripBoxMm;
            double stripCx = cx + 2.0;
            const double edgeInset = isMini ? 0.15 : 0.35;

            if (isLeftRotPos(pos)) {
                if (bothLeftRot) {
                    double avail = std::max(minStripBoxMm * 1.6, leftStripW - edgeInset * 1.4);
                    double thW = avail * 0.36;
                    double holW = avail - thW;
                    boxH = (slotOrder == 0) ? thW : holW;
                    stripCx = (slotOrder == 0) ? (cx + edgeInset + thW * 0.5) : (cx + edgeInset + thW + holW * 0.5);
                } else {
                    boxH = std::max(minStripBoxMm, leftStripW - edgeInset * 1.5);
                    stripCx = cx + edgeInset + boxH * 0.5;
                }
            } else {
                if (bothRightRot) {
                    double avail = std::max(minStripBoxMm * 1.6, rightStripW - edgeInset * 1.4);
                    double thW = avail * 0.36;
                    double holW = avail - thW;
                    boxH = (slotOrder == 0) ? thW : holW;
                    double x0 = cx + cellW - rightStripW + edgeInset * 0.5;
                    stripCx = (slotOrder == 0) ? (x0 + thW * 0.5) : (x0 + thW + holW * 0.5);
                } else {
                    boxH = std::max(minStripBoxMm, rightStripW - edgeInset * 1.5);
                    stripCx = cx + cellW - edgeInset - boxH * 0.5;
                }
            }

            lbl.bounds = {mmToUm(stripCx - vLen * 0.5), mmToUm(stripCy - boxH * 0.5), mmToUm(vLen), mmToUm(boxH)};
            lbl.metadata["textAlign"] = "center";
            lbl.metadata["textVAlign"] = "middle";
            lbl.metadata["rotationDeg"] =
                (pos == CellLabelPlacement::LeftRotatedCCW || pos == CellLabelPlacement::RightRotatedCCW)
                    ? "-90"
                    : "90";
        };

        // 4. Individual Date Cells (cellBg + large dateNum + thaban + holidayText)
        for (const auto& cell : month.cells) {
            if (cell.isContext && !opts.includeAdjacentDates) continue;
            if (cell.row < 0 || cell.row >= gridRows || cell.col < 0 || cell.col >= 7) continue;

            cx = mx + weekColW + cell.col * cellW;
            cy = bodyY + cell.row * cellH;
            bool isSun = (calendar::weekdaySundayZero(cell.date) == 0);
            bool isHol = !cell.isContext && ((opts.includeHolidays && !cell.holidays.empty()) ||
                          opts.events.count(cell.date.toIsoString()));
            std::string iso = cell.date.toIsoString();

            // 4a. Cell Box / Horizontal Rule
            if (opts.includeCellBoxes && opts.gridMode != TableGridMode::Borderless) {
                DocObject box;
                box.id = nextId("cell");
                box.kind = ObjectKind::Rect;
                box.name = mPrefix + "Cell " + std::to_string(cell.date.day);
                box.zOrder = opts.baseZOrder;
                if (opts.gridMode == TableGridMode::GridBoxes) {
                    box.bounds = {mmToUm(cx), mmToUm(cy), mmToUm(cellW), mmToUm(cellH)};
                    box.fill = makeRgb(255, 255, 255);
                    box.metadata["noFill"] = "1";
                    box.stroke = borderColor;
                    box.strokeWidthUm = mmToUm(0.25);
                } else {
                    // HorizontalLines
                    box.bounds = {mmToUm(cx), mmToUm(cy + cellH - 0.25), mmToUm(cellW), mmToUm(0.25)};
                    box.fill = borderColor;
                }
                box.metadata["isoDate"] = iso;
                if (isSun) box.metadata["isSunday"] = "1";
                if (isHol) box.metadata["isHoliday"] = "1";
                if (cell.isContext) box.metadata["isContext"] = "1";
                tagCommon(box, tableId, tableLabel, "cellBg", mIdx);
                out.push_back(std::move(box));
            }

            const auto dayIndex = out.size();
            // 4b. Large Cell-Filling Date Number
            if (opts.includeDateNumbers) {
                double dateX = cx + leftStripW;
                double dateY = cy + topStripH;
                double dateW = std::max(isMini ? 2.0 : 4.0, cellW - leftStripW - rightStripW);
                double dateH = std::max(isMini ? 2.0 : 4.0, cellH - topStripH - botStripH);
                double basePt = isMini
                                    ? std::clamp(std::min(dateH * 0.80, dateW * 0.54) / kMmPerPt, 4.2, 34.0)
                                    : std::clamp(std::min(dateH * 0.85, dateW * 0.58) / kMmPerPt, 8.0, 88.0);
                double numPt = std::clamp(basePt * dateScale, 4.0, 120.0);

                DocObject dt;
                dt.id = nextId("date");
                dt.metadata["dayCell"] = std::to_string(mmToUm(cx))+" "+std::to_string(mmToUm(cy))+
                    " "+std::to_string(mmToUm(cellW))+" "+std::to_string(mmToUm(cellH));
                dt.kind = ObjectKind::Text;
                dt.name = mPrefix + "Date " + std::to_string(cell.date.day);
                dt.text = localization::formatInt(cell.date.day, opts.numeralScript);
                dt.fontFamily = "Noto Sans";
                dt.bounds = {mmToUm(dateX), mmToUm(dateY), mmToUm(dateW), mmToUm(dateH)};
                dt.zOrder = opts.baseZOrder + 3;
                dt.fill = cell.isContext ? textAdj : ((isSun || isHol) ? textAccent : textDark);
                dt.metadata["fontSizePt"] = fmtDouble(numPt);
                dt.metadata["fontBold"] = "1";
                dt.metadata["textAlign"] = "center";
                dt.metadata["textVAlign"] = "middle";
                dt.metadata["isoDate"] = iso;
                dt.metadata["textMode"] = "point";
                dt.metadata["styleId"] = "style-date-num";
                if (isSun) dt.metadata["isSunday"] = "1";
                if (isHol) dt.metadata["isHoliday"] = "1";
                if (cell.isContext) dt.metadata["isContext"] = "1";
                if (isSun || isHol || cell.isContext) {
                    dt.metadata["styleOverrides"] = "fill";
                }
                tagCommon(dt, tableId, tableLabel, "dateNum", mIdx);
                out.push_back(std::move(dt));
            }

            // 4c. Thaban Lunar Label (configurable Top/Bottom/Left/Right/Rotated)
            if (thActive && !cell.isContext && !cell.thaban.empty()) {
                std::string thText = resolveThabanText(cell.thaban[0], opts.thabanScript);
                if (!thText.empty()) {
                    double thPt = std::clamp((std::min(cellH, cellW) * 0.115) / kMmPerPt,
                                             isMini ? (cellW>=14.0 ? 5.5 : 2.6) : 4.2, 8.2);
                    DocObject th;
                    th.id = nextId("thaban");
                    th.kind = ObjectKind::Text;
                    th.name = mPrefix + "Thaban " + std::to_string(cell.date.day);
                    th.text = thText;
                    th.fontFamily = fontForLocale(opts.thabanScript);
                    th.zOrder = opts.baseZOrder + 4;
                    th.fill = textMuted;
                    th.metadata["fontSizePt"] = fmtDouble(thPt);
                    th.metadata["fontBold"] = "0";
                    th.metadata["textMode"] = "point";
                    th.metadata["styleId"] = "style-thaban";
                    th.metadata["isoDate"] = iso;
                    assignSubLabelPlacement(th, thPos, 0, false);
                    tagCommon(th, tableId, tableLabel, "thaban", mIdx);
                    out.push_back(std::move(th));
                }
            }

            // 4d. Holiday Label inside cell (configurable Top/Bottom/Left/Right/Rotated)
            if ((directory || holActive) && !cell.isContext && (isHol || (opts.includeHolidays && opts.captions.count(iso)))) {
                std::string hText;
                std::string hFont = "Noto Sans";
                if (opts.includeHolidays) for (const auto& he : cell.holidays) {
                    const auto& one = holidayName(he);
                    if (one.empty()) continue;
                    if (&one == &he.nameMniMtei) hFont = fontForLocale(localization::LocaleId::MniMtei);
                    if (&one == &he.nameMniBeng) hFont = fontForLocale(localization::LocaleId::MniBeng);
                    if (&one == &he.nameHi) hFont = fontForLocale(localization::LocaleId::HiDeva);
                    if (!hText.empty()) hText += " / ";
                    hText += one;
                }
                if (opts.includeHolidays && opts.captions.count(iso)) hText = opts.captions.at(iso);
                if (opts.events.count(iso)) {
                    if (!hText.empty()) hText += " / ";
                    hText += opts.events.at(iso);
                }
                if (!hText.empty()) {
                    double hPt = std::clamp((std::min(cellH, cellW) * 0.105) / kMmPerPt,
                                            isMini ? (cellW>=14.0 ? 5.5 : 2.5) : 5.0, 7.2);
                    DocObject ht;
                    ht.id = nextId("hol");
                    ht.kind = ObjectKind::Text;
                    ht.name = mPrefix + "Holiday " + std::to_string(cell.date.day);
                    ht.text = hText;
                    ht.fontFamily = hFont;
                    ht.zOrder = opts.baseZOrder + 4;
                    ht.fill = textAccent;
                    ht.metadata["fontSizePt"] = fmtDouble(hPt);
                    ht.metadata["fontBold"] = "1";
                    ht.metadata["lineHeightPct"] = "106";
                    ht.metadata["textMode"] = "paragraph";
                    ht.metadata["styleId"] = "style-holiday";
                    ht.metadata["isoDate"] = iso;
                    ht.metadata["isHoliday"] = "1";
                    if (opts.events.count(iso)) ht.metadata["personalEvent"] = "1";
                    if (directory) {
                        tagCommon(ht,tableId,tableLabel,"holidayText",mIdx);
                        ht.metadata["textVAlign"]="middle";
                        entries.push_back(std::move(ht));
                        continue;
                    }
                    assignSubLabelPlacement(ht, holPos, 1, true);
                    auto pt = fitCaption(ht,hPt,isMini ? 2.5 : 4.5);
                    bool grew=false;
                    if(pt<5.0 && hPt>=5.0 && isBottomPos(holPos) && !stackBot && !splitBotLR) {
                        // Trade a little of the number area for another line before using tiny text.
                        auto bottom=ht.bounds.y+ht.bounds.h;
                        while(pt<5.0 && ht.bounds.h+500<=mmToUm(cellH*0.48)) {
                            ht.bounds.h+=500;
                            ht.bounds.y=bottom-ht.bounds.h;
                            grew=true;
                            pt=fitCaption(ht,hPt,isMini ? 2.5 : 4.5);
                        }
                    }
                    ht.metadata["fontSizePt"] = fmtDouble(pt);
                    // Reserve the full caption frame when a long label needs several lines.
                    if (opts.includeDateNumbers && (grew || pt < hPt) && !ht.metadata.count("rotationDeg")) {
                        auto& number = out[dayIndex];
                        auto& b = number.bounds;
                        auto end = b.y+b.h;
                        if (isBottomPos(holPos)) end = std::min(end,ht.bounds.y);
                        else b.y = std::max(b.y,ht.bounds.y+ht.bounds.h);
                        b.h = std::max(mmToUm(1.5),end-b.y);
                        const double smaller = umToMm(b.h)*0.8*dateScale/kMmPerPt;
                        number.metadata["fontSizePt"] = fmtDouble(std::min(smaller,
                            parseMetaDoubleLocal(number,"fontSizePt",smaller)));
                    }
                    tagCommon(ht, tableId, tableLabel, "holidayText", mIdx);
                    out.push_back(std::move(ht));
                }
            }
        }

        // 5. Optional Holiday Legend List (native Text objects)
        if (opts.includeLegend && legendH > 3.0) {
            double ly = my + gridH + 2.5;
            const bool compactKey = isMini && (slotW < 130.0 || legendH < 32.0);
            double titleH = compactKey ? 3.5 : 5.5;
            DocObject lt;
            lt.id = nextId("legtitle");
            lt.kind = ObjectKind::Text;
            lt.name = mPrefix + "Holiday Legend Title";
            lt.text = "HOLIDAYS — " + toUpperAscii(opts.primaryDict.lookup("month." + std::to_string(month.month), monthNameEn(month.month)));
            lt.fontFamily = "Noto Sans";
            lt.bounds = {mmToUm(mx), mmToUm(ly), mmToUm(slotW), mmToUm(titleH)};
            lt.zOrder = opts.baseZOrder + 4;
            lt.fill = textDark;
            lt.metadata["fontSizePt"] = fmtDouble(compactKey ? 5.0 : 8.5);
            lt.metadata["fontBold"] = "1";
            lt.metadata["textAlign"] = "left";
            lt.metadata["textVAlign"] = "middle";
            lt.metadata["textMode"] = "paragraph";
            tagCommon(lt, tableId, tableLabel, "legendTitle", mIdx);
            out.push_back(std::move(lt));

            double listY = ly + titleH + 0.8;
            double listH = std::max(2.0, legendH - titleH - 0.8);
            int legCols = compactKey || monthHolidays.size() * 4.0 <= listH ? 1 : 2;
            int perCol = std::max(1, static_cast<int>((monthHolidays.size() + legCols - 1) / legCols));
            double itemH = std::min(compactKey ? 3.2 : 5.2, listH / static_cast<double>(perCol));
            double colW = slotW / static_cast<double>(legCols);

            for (size_t hi = 0; hi < monthHolidays.size(); ++hi) {
                int hc = static_cast<int>(hi) / perCol;
                int hr = static_cast<int>(hi) % perCol;
                double ix = mx + hc * colW;
                double iy = listY + hr * itemH;
                if (iy + itemH > my + slotH + 0.5) break;
                DocObject li;
                li.id = nextId("legitem");
                li.kind = ObjectKind::Text;
                li.name = mPrefix + "Holiday Item " + std::to_string(monthHolidays[hi].first);
                li.text = localization::formatInt(monthHolidays[hi].first, opts.numeralScript) + " " +
                          opts.primaryDict.lookup("month." + std::to_string(month.month), monthShortEn(month.month)) + " • " + monthHolidays[hi].second;
                li.fontFamily = "Noto Sans";
                li.bounds = {mmToUm(ix), mmToUm(iy), mmToUm(std::max(4.0, colW - 2.0)), mmToUm(itemH)};
                li.zOrder = opts.baseZOrder + 4;
                li.fill = textMid;
                li.metadata["fontSizePt"] = fmtDouble(compactKey ? 4.5 : std::min(7.5, itemH * 1.9));
                li.metadata["textAlign"] = "left";
                li.metadata["textVAlign"] = "middle";
                li.metadata["textMode"] = "paragraph";
                tagCommon(li, tableId, tableLabel, "legendItem", mIdx);
                out.push_back(std::move(li));
            }
        }
    }

    // Keep long names out of the annual grid. These remain native, individually
    // editable captions with the same ISO dates used by the event editor.
    if (directory) {
        const auto top=baseY+baseH-keyHeight+4;
        DocObject panel;
        panel.kind=ObjectKind::Rect;
        panel.id=nextId("directory");
        panel.name="Holiday directory";
        panel.bounds={target.x,mmToUm(top),target.w,mmToUm(keyHeight-4)};
        panel.fill=palette.pale;
        panel.zOrder=opts.baseZOrder;
        tagCommon(panel,tableId,tableLabel,"directory",startIdx);
        out.push_back(std::move(panel));
        std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){
            return a.metadata.at("isoDate")<b.metadata.at("isoDate");
        });
        const int perColumn=std::max(1,(int(entries.size())+3)/4);
        const double line=std::min(8.0,(keyHeight-12)/perColumn);
        const double col=baseW/4;
        for (int n=0;n<int(entries.size());++n) {
            auto& label=entries[n];
            const auto iso=label.metadata.at("isoDate");
            const auto left=baseX+col*(n/perColumn)+3;
            const auto y=top+4+line*(n%perColumn);
            DocObject day=label;
            day.id=nextId("key-date");
            day.metadata["calRole"]="keyDate";
            day.metadata.erase("styleId");
            day.metadata.erase("personalEvent");
            day.text=localization::formatInt(std::stoi(iso.substr(8,2)),opts.numeralScript)+" "+
                opts.primaryDict.lookup("month."+std::to_string(std::stoi(iso.substr(5,2)))+".short",
                                        monthShortEn(std::stoi(iso.substr(5,2))));
            day.fontFamily=fontForLocale(primary);
            day.name="Directory date "+iso;
            day.bounds={mmToUm(left),mmToUm(y),mmToUm(16),mmToUm(line)};
            day.metadata["textAlign"]="left";
            day.metadata["fontSizePt"]=fmtDouble(std::min(10.5,line*1.9));
            day.fill=palette.accent;
            out.push_back(std::move(day));
            label.bounds={mmToUm(left+17),mmToUm(y),mmToUm(col-23),mmToUm(line)};
            label.fill=palette.ink;
            label.metadata["fontBold"]="0";
            label.metadata["textAlign"]="left";
            label.metadata["fontSizePt"]=fmtDouble(fitCaption(label,10.5,3.0));
            out.push_back(std::move(label));
        }
    }

    for (auto& o : out) {
        if (press) {
            auto& role=o.metadata.at("calRole");
            if (role=="monthTitle" || role=="subMonth")
                o.fill=opts.gridMode==TableGridMode::Borderless?palette.ink:makeRgb(255,255,255);
            if ((role=="dowText" || role=="dateNum") && !o.metadata.count("isSunday") &&
                !o.metadata.count("isHoliday") && !o.metadata.count("isContext")) o.fill=palette.ink;
            if (role=="thaban") o.fill=palette.ink;
            if (role=="tableHeaderBg" || role=="dowBg") o.strokeWidthUm=0;
        }
        if (o.metadata.count("fontSizePt")) o.metadata["generatedPt"] = o.metadata.at("fontSizePt");
        o.metadata["expectsDates"] = opts.includeDateNumbers ? "1" : "0";
        o.metadata["expectsHolidays"] = opts.includeHolidays || opts.includeLegend ? "1" : "0";
        o.metadata["expectsThaban"] = opts.includeThaban ? "1" : "0";
    }
    if (!out.empty()) {
        if (press) out.front().metadata["printLayout"]=std::to_string(static_cast<int>(opts.printLayout));
        out.front().metadata["tableCols"] = std::to_string(cols);
        out.front().metadata["tableRows"] = std::to_string(rows);
        out.front().metadata["tableGridMode"] = std::to_string(static_cast<int>(opts.gridMode));
        out.front().metadata["tableBilingualDow"] = opts.includeBilingualWeekdays ? "1" : "0";
        out.front().metadata["tableThabanPos"] = std::to_string(static_cast<int>(opts.thabanPlacement));
        out.front().metadata["tableHolidayPos"] = std::to_string(static_cast<int>(opts.holidayPlacement));
        out.front().metadata["tableDateScale"] = fmtDouble(opts.dateSizeScale, 2);
    }

    return out;
}

Document CalendarTableGenerator::createBlankDocument(
    const BlankDocumentOptions& opts,
    const calendar::CalendarModel& calendar
) {
    Document doc;
    doc.documentId = "doc-v2-" + std::to_string(calendar.range.startYear);
    doc.title = opts.title.empty() ? "Untitled Calendar" : opts.title;
    doc.schemaVersion = 2;
    doc.revision = 1;
    doc.productType = opts.productType;
    if(isPhotoLayout(opts.printLayout) && !opts.logoPath.empty() && !opts.logoData.empty())
        doc.assets[opts.logoPath]=opts.logoData;

    // Seed linked character/paragraph styles for consistent multi-page typography
    {
        auto mkStyle = [](const std::string& id, const std::string& name, const std::string& fam,
                          Color col, std::map<std::string, std::string> props) {
            NamedTextStyle st;
            st.id = id;
            st.name = name;
            st.fontFamily = fam;
            st.fill = col;
            st.props = std::move(props);
            return st;
        };
        const auto thP = opts.tableOptions.thabanPlacement;
        const auto holP = opts.tableOptions.holidayPlacement;
        doc.textStyles.push_back(mkStyle("style-month-title", "Month Header", "Noto Sans",
            makeRgb(15, 23, 42), {{"fontBold", "1"}, {"textMode", "point"}, {"textAlign", "left"}, {"textVAlign", "middle"}}));
        doc.textStyles.push_back(mkStyle("style-weekday", "Weekday Header", "Noto Sans",
            makeRgb(30, 41, 59), {{"fontBold", "1"}, {"textMode", "point"}, {"textAlign", "center"}, {"textVAlign", "middle"}}));
        doc.textStyles.push_back(mkStyle("style-date-num", "Date Number", "Noto Sans",
            makeRgb(15, 23, 42), {{"fontBold", "1"}, {"textMode", "point"}, {"textAlign", "center"}, {"textVAlign", "middle"}}));
        doc.textStyles.push_back(mkStyle("style-thaban", "Thaban Lunar",
            fontForLocale(opts.tableOptions.thabanScript),
            makeRgb(71, 85, 105), {{"fontBold", "0"}, {"textMode", "point"},
                                  {"textAlign", alignForPlacement(thP)}, {"textVAlign", vAlignForPlacement(thP)}}));
        doc.textStyles.push_back(mkStyle("style-holiday", "Holiday Caption", "Noto Sans",
            makeRgb(192, 0, 0), {{"fontBold", "1"},
                                 {"textMode", "paragraph"},
                                 {"textAlign", alignForPlacement(holP)}, {"textVAlign", vAlignForPlacement(holP)},
                                 {"lineHeightPct", "106"}}));
    }

    double w = std::max(50.0, opts.trimWidthMm);
    double h = std::max(50.0, opts.trimHeightMm);
    double bleed = std::max(0.0, opts.bleedMm);
    double safe = std::clamp(opts.safeMarginMm, 2.0, std::min(w, h) * 0.2);

    auto makePage = [&](const std::string& id, const std::string& name, const std::string& role) {
        Page p;
        p.id = id;
        p.name = name;
        p.role = role;
        p.boxes.trimBox = {0, 0, mmToUm(w), mmToUm(h)};
        p.boxes.bleedUm = mmToUm(bleed);
        p.boxes.safeUm = mmToUm(safe);
        p.boxes.bindingClearanceUm = mmToUm(12.0);
        p.boxes.bindingEdge = "top";
        return p;
    };

    if (opts.includeFrontCover) {
        doc.pages.push_back(makePage("page-cover-front", "Front Cover", "cover"));
    }

    int calPages = std::max(1, opts.calendarPages);
    int totalMonths = static_cast<int>(calendar.months.size());
    int monthsPerPage = (totalMonths > 0) ? std::max(1, (totalMonths + calPages - 1) / calPages) : 1;

    for (int pi = 0; pi < calPages; ++pi) {
        int startIdx = pi * monthsPerPage;
        std::string pName = "Page " + std::to_string(pi + 1);
        std::string pId = "page-" + pad2(pi + 1);
        if (startIdx < totalMonths) {
            const auto& m = calendar.months[static_cast<size_t>(startIdx)];
            std::string ym = std::to_string(m.year) + "-" + pad2(m.month);
            pId = "page-" + ym;
            if (monthsPerPage == 1) {
                pName = std::string(monthNameEn(m.month)) + " " + std::to_string(m.year);
            } else {
                int endIdx = std::min(totalMonths - 1, startIdx + monthsPerPage - 1);
                const auto& mEnd = calendar.months[static_cast<size_t>(endIdx)];
                pName = std::string(monthShortEn(m.month)) + "–" +
                        std::string(monthShortEn(mEnd.month)) + " " + std::to_string(m.year);
            }
        }
        Page page = makePage(pId, pName, "month");

        if (opts.autoInsertTables && startIdx < totalMonths) {
            CalendarTableOptions to = opts.tableOptions;
            to.startMonthIndex = startIdx;
            to.monthCount = std::min(monthsPerPage, totalMonths - startIdx);
            auto [ac, ar] = autoGridForCount(to.monthCount);
            to.cols = ac;
            to.rows = ar;
            to.tableId.clear();

            // Place cleanly in the lower calendar zone for portrait wall sheets, or full safe area for landscape/multi
            double tx = safe;
            double tw = std::max(20.0, w - safe * 2.0);
            double ty = (h >= w && to.monthCount == 1) ? (h * 0.38) : (safe + 12.0);
            double th = std::max(20.0, h - ty - safe);
            to.bounds = {mmToUm(tx), mmToUm(ty), mmToUm(tw), mmToUm(th)};

            if (opts.printLayout!=PrintLayout::Standard) {
                const auto& m=calendar.months[startIdx];
                const int end=calendar.months[startIdx+to.monthCount-1].year;
                auto years=std::to_string(m.year);
                if (end!=m.year) years+="-"+std::to_string(end);
                composePrintPage(page,opts,to,years);
            }
            auto objs = generate(calendar, to);
            for (auto& o : objs) page.objects.push_back(std::move(o));
        }
        doc.pages.push_back(std::move(page));
    }

    if (opts.includeBackCover) {
        doc.pages.push_back(makePage("page-cover-back", "Back Cover", "back"));
    }

    return doc;
}

int CalendarTableGenerator::explodeLegacyObject(
    Page& page,
    const std::string& objectId,
    const calendar::CalendarModel& calendar,
    const CalendarTableOptions& baseOpts
) {
    auto it = std::find_if(page.objects.begin(), page.objects.end(),
                           [&](const DocObject& o) { return o.id == objectId; });
    if (it == page.objects.end()) return 0;
    if (it->kind != ObjectKind::CalendarGrid && it->kind != ObjectKind::Legend) return 0;

    CalendarTableOptions opts = baseOpts;
    opts.bounds = it->bounds;
    opts.baseZOrder = it->zOrder;
    opts.tableId = "exploded-" + it->id;

    if (it->kind == ObjectKind::Legend) {
        opts.includeMonthTitle = false;
        opts.includeBilingualMonth = false;
        opts.includeWeekdayRow = false;
        opts.includeDateNumbers = false;
        opts.includeCellBoxes = false;
        opts.includeThaban = false;
        opts.includeHolidays = false;
        opts.includeLegend = true;
    } else {
        int mIdx = parseMetaIntLocal(*it, "monthIndex", -1);
        if (mIdx < 0) {
            mIdx = 0;
            for (size_t i = 0; i < calendar.months.size(); ++i) {
                std::string key = std::to_string(calendar.months[i].year) + "-" + pad2(calendar.months[i].month);
                if (page.id.find(key) != std::string::npos || page.name.find(key) != std::string::npos) {
                    mIdx = static_cast<int>(i);
                    break;
                }
            }
        }
        opts.startMonthIndex = std::clamp(mIdx, 0, std::max(0, static_cast<int>(calendar.months.size()) - 1));
        opts.monthCount = std::max(1, parseMetaIntLocal(*it, "monthsPerPage", 1));
        opts.cols = parseMetaIntLocal(*it, "gridCols", 1);
        opts.rows = parseMetaIntLocal(*it, "gridRows", 1);
    }

    page.objects.erase(it);
    auto generated = generate(calendar, opts);
    int created = static_cast<int>(generated.size());
    for (auto& o : generated) page.objects.push_back(std::move(o));
    return created;
}

int CalendarTableGenerator::refreshTablePreserveStyles(
    Page& page,
    const std::string& tableId,
    const calendar::CalendarModel& calendar,
    const CalendarTableOptions& opts
) {
    if (tableId.empty()) return 0;

    bool foundAny = false;
    bool foundUnrotated = false;
    Micrometre minX = 0, minY = 0, maxX = 0, maxY = 0;
    Micrometre uMinX = 0, uMinY = 0, uMaxX = 0, uMaxY = 0;
    int minZ = opts.baseZOrder;
    int inferredStartMonth = opts.startMonthIndex;
    int savedCols = -1, savedRows = -1;
    int savedGridMode = -1, savedBilingualDow = -1;
    int savedThPos = -1, savedHolPos = -1;
    double savedDateScale = -1.0;
    std::set<int> monthIndices;
    std::map<std::string, StyleSnapshot> roleStyles;
    std::map<std::string, RectUm> savedDateFrames;
    // Remember individual dates separately so one hand-coloured day cannot restyle its peers.
    auto dateKey = [](const DocObject& obj, const std::string& role) {
        auto date = obj.metadata.find("isoDate");
        if (date == obj.metadata.end() || date->second.empty()) return std::string{};
        return role + ":" + std::to_string(parseMetaIntLocal(obj, "calMonthIndex", -1)) + ":" + date->second;
    };

    for (const auto& o : page.objects) {
        auto itT = o.metadata.find("tableId");
        if (itT == o.metadata.end() || itT->second != tableId) continue;
        if (!foundAny) {
            minX = o.bounds.x;
            minY = o.bounds.y;
            maxX = o.bounds.x + o.bounds.w;
            maxY = o.bounds.y + o.bounds.h;
            minZ = o.zOrder;
            foundAny = true;
        } else {
            minX = std::min(minX, o.bounds.x);
            minY = std::min(minY, o.bounds.y);
            maxX = std::max(maxX, o.bounds.x + o.bounds.w);
            maxY = std::max(maxY, o.bounds.y + o.bounds.h);
            minZ = std::min(minZ, o.zOrder);
        }
        bool isRot = std::abs(parseMetaDoubleLocal(o, "rotationDeg", 0.0)) > 0.5;
        if (!isRot) {
            if (!foundUnrotated) {
                uMinX = o.bounds.x;
                uMinY = o.bounds.y;
                uMaxX = o.bounds.x + o.bounds.w;
                uMaxY = o.bounds.y + o.bounds.h;
                foundUnrotated = true;
            } else {
                uMinX = std::min(uMinX, o.bounds.x);
                uMinY = std::min(uMinY, o.bounds.y);
                uMaxX = std::max(uMaxX, o.bounds.x + o.bounds.w);
                uMaxY = std::max(uMaxY, o.bounds.y + o.bounds.h);
            }
        }
        if (savedCols < 0) savedCols = parseMetaIntLocal(o, "tableCols", -1);
        if (savedRows < 0) savedRows = parseMetaIntLocal(o, "tableRows", -1);
        if (savedGridMode < 0) savedGridMode = parseMetaIntLocal(o, "tableGridMode", -1);
        if (savedBilingualDow < 0) savedBilingualDow = parseMetaIntLocal(o, "tableBilingualDow", -1);
        if (savedThPos < 0) savedThPos = parseMetaIntLocal(o, "tableThabanPos", -1);
        if (savedHolPos < 0) savedHolPos = parseMetaIntLocal(o, "tableHolidayPos", -1);
        if (savedDateScale < 0.0) savedDateScale = parseMetaDoubleLocal(o, "tableDateScale", -1.0);

        int mi = parseMetaIntLocal(o, "calMonthIndex", -1);
        if (mi >= 0) monthIndices.insert(mi);

        if (opts.retainDateFrames && o.metadata.count("isoDate") && o.metadata.count("calRole") &&
            o.metadata.at("calRole")=="dateNum" && !o.metadata.count("isContext"))
            savedDateFrames[o.metadata.at("isoDate")]=o.bounds;
        std::string rk = roleStyleKey(o);
        if (auto key = dateKey(o, rk); !key.empty()) roleStyles.emplace(key, captureStyle(o));
        if (!rk.empty() && roleStyles.find(rk) == roleStyles.end()) {
            roleStyles[rk] = captureStyle(o);
        }
    }
    if (!foundAny) return 0;
    if (foundUnrotated) {
        minX = uMinX; minY = uMinY; maxX = uMaxX; maxY = uMaxY;
    }

    if (!monthIndices.empty()) {
        inferredStartMonth = *monthIndices.begin();
    }

    CalendarTableOptions regenOpts = opts;
    for (const auto& o:page.objects) if (o.metadata.count("printLayout") &&
        o.metadata.count("tableId") && o.metadata.at("tableId")==tableId) {
        const int layout=parseMetaIntLocal(o,"printLayout",0);
        if(layout>0 && layout<=static_cast<int>(PrintLayout::Filmstrip)) regenOpts.printLayout=static_cast<PrintLayout>(layout);
        break;
    }
    regenOpts.tableId = tableId;
    regenOpts.bounds = {minX, minY, std::max(mmToUm(10.0), maxX - minX), std::max(mmToUm(10.0), maxY - minY)};
    regenOpts.baseZOrder = minZ;
    if (!opts.overrideMonthGrid && !monthIndices.empty()) {
        regenOpts.startMonthIndex = inferredStartMonth;
        regenOpts.monthCount = static_cast<int>(monthIndices.size());
        if (savedCols >= 1) regenOpts.cols = savedCols;
        if (savedRows >= 1) regenOpts.rows = savedRows;
    }
    if (!opts.overrideTableLayout) {
        if (savedGridMode >= 0 && savedGridMode <= 2) {
            regenOpts.gridMode = static_cast<TableGridMode>(savedGridMode);
        }
        if (savedThPos >= 0 && savedThPos <= 9) {
            regenOpts.thabanPlacement = static_cast<CellLabelPlacement>(savedThPos);
        }
        if (savedHolPos >= 0 && savedHolPos <= 9) {
            regenOpts.holidayPlacement = static_cast<CellLabelPlacement>(savedHolPos);
        }
        if (savedDateScale > 0.2) {
            regenOpts.dateSizeScale = savedDateScale;
        }
    }

    const bool gridModeChanged = (savedGridMode >= 0 && savedGridMode != static_cast<int>(regenOpts.gridMode));
    const bool thPosChanged = (savedThPos >= 0 && savedThPos != static_cast<int>(regenOpts.thabanPlacement));
    const bool holPosChanged = (savedHolPos >= 0 && savedHolPos != static_cast<int>(regenOpts.holidayPlacement));
    const bool dateScaleChanged = (savedDateScale > 0.0 && std::abs(savedDateScale - regenOpts.dateSizeScale) > 0.005);
    const bool bilingDowChanged = (savedBilingualDow >= 0 &&
                                   (savedBilingualDow != 0) != regenOpts.includeBilingualWeekdays);
    const bool monthCountChanged = (!monthIndices.empty() &&
                                    static_cast<int>(monthIndices.size()) != regenOpts.monthCount);

    auto fresh = generate(calendar, regenOpts);
    for (auto& o : fresh) if (o.metadata.count("isoDate") && o.metadata.at("calRole")=="dateNum" &&
                             !o.metadata.count("isContext")) {
        auto found=savedDateFrames.find(o.metadata.at("isoDate"));
        if (found!=savedDateFrames.end()) o.bounds=found->second;
    }
    if (!opts.editedEventDate.empty()) {
        // Updating a birthday must not move dates or disturb unrelated artwork.
        auto matches = [&](const DocObject& o, const char* key, const std::string& value) {
            auto it = o.metadata.find(key);
            return it != o.metadata.end() && it->second == value;
        };
        std::set<int> months;
        for (const auto& o : fresh)
            if (matches(o,"isoDate",opts.editedEventDate) && !matches(o,"isContext","1"))
                months.insert(parseMetaIntLocal(o,"calMonthIndex",-1));
        if (months.empty()) return 0;
        auto affected = [&](const DocObject& o) {
            if (!matches(o,"tableId",tableId)) return false;
            if (regenOpts.printLayout==PrintLayout::Journal &&
                (matches(o,"calRole","keyDate") || matches(o,"calRole","holidayText"))) return true;
            if (!months.count(parseMetaIntLocal(o,"calMonthIndex",-1))) return false;
            return (matches(o,"calRole","holidayText") && matches(o,"isoDate",opts.editedEventDate)) ||
                   matches(o,"calRole","legendItem") || matches(o,"calRole","legendTitle");
        };
        std::erase_if(page.objects,affected);
        std::set<std::string> ids;
        for (const auto& o : page.objects) ids.insert(o.id);
        for (auto& o : fresh) if (affected(o)) {
            while (!ids.insert(o.id).second) o.id += "-event";
            page.objects.push_back(std::move(o));
        }
        return 1;
    }
    if (opts.preserveGeometry) {
        // Language edits change only text. Keep manual sizing, individual colours, locks and layer order.
        std::map<std::string, std::vector<const DocObject*>> labels;
        auto labelKey = [&](const DocObject& o) {
            const auto& role = o.metadata.at("calRole");
            auto key = dateKey(o, role);
            if (!key.empty()) return key;
            return role + ":" + std::to_string(parseMetaIntLocal(o, "calMonthIndex", -1));
        };
        for (const auto& o : fresh)
            if (o.kind == ObjectKind::Text) labels[labelKey(o)].push_back(&o);
        std::map<std::string, size_t> used;
        int updated = 0;
        for (auto& o : page.objects) {
            if (o.kind != ObjectKind::Text || !o.metadata.count("calRole") ||
                !o.metadata.count("tableId") || o.metadata.at("tableId") != tableId) continue;
            auto key = labelKey(o);
            auto& candidates = labels[key];
            auto index = used[key]++;
            if (index >= candidates.size() || o.locked) continue;
            const auto& label = *candidates[index];
            if (o.metadata.count("manualCaption")) continue;
            o.text = label.text;
            if (isAutoScriptFont(o.fontFamily)) o.fontFamily = label.fontFamily;
            ++updated;
        }
        return updated;
    }

    // Remove old objects belonging to this tableId
    page.objects.erase(
        std::remove_if(page.objects.begin(), page.objects.end(),
                       [&](const DocObject& o) {
                           auto itT = o.metadata.find("tableId");
                           return itT != o.metadata.end() && itT->second == tableId;
                       }),
        page.objects.end()
    );

    for (auto& o : fresh) {
        std::string rk = roleStyleKey(o);
        auto itS = roleStyles.find(dateKey(o, rk));
        if (itS == roleStyles.end()) itS = roleStyles.find(rk);
        if (itS == roleStyles.end() && rk != "dateNum:holiday") {
            auto itBase = o.metadata.find("calRole");
            if (itBase != o.metadata.end()) itS = roleStyles.find(itBase->second);
        }
        if (itS != roleStyles.end()) {
            const std::string role = o.metadata.count("calRole") ? o.metadata["calRole"] : "";
            if (gridModeChanged && (role == "tableHeaderBg" || role == "dowBg" || role == "cellBg")) {
                continue;
            }
            const std::string freshFont = o.fontFamily;
            const std::string freshFontSize = o.metadata.count("fontSizePt") ? o.metadata["fontSizePt"] : "";
            const std::string freshAlign = o.metadata.count("textAlign") ? o.metadata["textAlign"] : "";
            const std::string freshVAlign = o.metadata.count("textVAlign") ? o.metadata["textVAlign"] : "";
            const bool freshHasRot = o.metadata.count("rotationDeg") > 0;
            const std::string freshRot = freshHasRot ? o.metadata["rotationDeg"] : "";

            applyStyle(o, itS->second);

            if ((role == "thaban" || role == "subMonth" || role == "monthTitle" || role == "holidayText" || role == "dowText") &&
                isAutoScriptFont(itS->second.fontFamily)) {
                o.fontFamily = freshFont;
            }
            if ((role == "thaban" && thPosChanged) || (role == "holidayText" && holPosChanged)) {
                if (!freshAlign.empty()) o.metadata["textAlign"] = freshAlign;
                if (!freshVAlign.empty()) o.metadata["textVAlign"] = freshVAlign;
                if (freshHasRot) o.metadata["rotationDeg"] = freshRot;
                else o.metadata.erase("rotationDeg");
            }
            if (!freshFontSize.empty() &&
                (monthCountChanged ||
                 (role == "dateNum" && dateScaleChanged) ||
                 (role == "dowText" && bilingDowChanged))) {
                o.metadata["fontSizePt"] = freshFontSize;
            }
        }
    }
    int count = static_cast<int>(fresh.size());
    for (auto& o : fresh) page.objects.push_back(std::move(o));
    return count;
}

} // namespace omega::document
