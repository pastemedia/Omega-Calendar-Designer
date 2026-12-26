#include "document/heading_fit.hpp"
#include "document/vector_assets.hpp"
#include "export/svg_exporter.hpp"
#include "export/image_placement.hpp"

#include "core/rich_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace omega::export_engine {
namespace {

std::string xmlEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::string base64Encode(std::string_view data) {
    static constexpr char kTable[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 2 < data.size()) {
        uint32_t v = (static_cast<uint32_t>(static_cast<unsigned char>(data[i])) << 16) |
                     (static_cast<uint32_t>(static_cast<unsigned char>(data[i + 1])) << 8) |
                     static_cast<uint32_t>(static_cast<unsigned char>(data[i + 2]));
        out.push_back(kTable[(v >> 18) & 0x3F]);
        out.push_back(kTable[(v >> 12) & 0x3F]);
        out.push_back(kTable[(v >> 6) & 0x3F]);
        out.push_back(kTable[v & 0x3F]);
        i += 3;
    }
    if (i < data.size()) {
        uint32_t v = static_cast<uint32_t>(static_cast<unsigned char>(data[i])) << 16;
        if (i + 1 < data.size()) {
            v |= static_cast<uint32_t>(static_cast<unsigned char>(data[i + 1])) << 8;
        }
        out.push_back(kTable[(v >> 18) & 0x3F]);
        out.push_back(kTable[(v >> 12) & 0x3F]);
        out.push_back(i + 1 < data.size() ? kTable[(v >> 6) & 0x3F] : '=');
        out.push_back('=');
    }
    return out;
}

std::string detectImageMime(std::string_view bytes, const std::string& path) {
    if (bytes.size() >= 8 &&
        static_cast<unsigned char>(bytes[0]) == 0x89 && bytes[1] == 'P' &&
        bytes[2] == 'N' && bytes[3] == 'G') {
        return "image/png";
    }
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xFF &&
        static_cast<unsigned char>(bytes[1]) == 0xD8 &&
        static_cast<unsigned char>(bytes[2]) == 0xFF) {
        return "image/jpeg";
    }
    if (bytes.size() >= 12 && bytes.substr(0, 4) == "RIFF" && bytes.substr(8, 4) == "WEBP") {
        return "image/webp";
    }
    if (bytes.size() >= 2 && bytes[0] == 'B' && bytes[1] == 'M') {
        return "image/bmp";
    }
    if (path.size() >= 4 && path.substr(path.size() - 4) == ".svg") {
        return "image/svg+xml";
    }
    return "image/png";
}

std::string monthNameFallback(int m) {
    static constexpr const char* kNames[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    if (m >= 1 && m <= 12) return kNames[m - 1];
    return "Month";
}

std::string weekdayShortFallback(int wdSun0) {
    static constexpr const char* kNames[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    return kNames[wdSun0 % 7];
}

const calendar::MonthGrid* findMonthForPage(const document::Page& page,
                                            const calendar::CalendarModel& calendar) {
    for (const auto& m : calendar.months) {
        std::string key = std::to_string(m.year) + "-" + (m.month < 10 ? "0" : "") + std::to_string(m.month);
        if (page.id.find(key) != std::string::npos || page.name.find(key) != std::string::npos) {
            return &m;
        }
    }
    return calendar.months.empty() ? nullptr : &calendar.months.front();
}

void drawCropAndRegMarks(std::ostringstream& oss, double ox, double oy, double trimW, double trimH,
                         double bleedMm, double marginMm, bool regMarks, bool colorBar) {
    double markLen = 6.0;
    double gap = bleedMm + 1.5;
    oss << "  <g id=\"prepress-marks\" stroke=\"#000000\" stroke-width=\"0.2\" fill=\"none\">\n";
    // Top-left
    oss << "    <line x1=\"" << (ox - gap - markLen) << "\" y1=\"" << oy << "\" x2=\"" << (ox - gap) << "\" y2=\"" << oy << "\"/>\n";
    oss << "    <line x1=\"" << ox << "\" y1=\"" << (oy - gap - markLen) << "\" x2=\"" << ox << "\" y2=\"" << (oy - gap) << "\"/>\n";
    // Top-right
    oss << "    <line x1=\"" << (ox + trimW + gap) << "\" y1=\"" << oy << "\" x2=\"" << (ox + trimW + gap + markLen) << "\" y2=\"" << oy << "\"/>\n";
    oss << "    <line x1=\"" << (ox + trimW) << "\" y1=\"" << (oy - gap - markLen) << "\" x2=\"" << (ox + trimW) << "\" y2=\"" << (oy - gap) << "\"/>\n";
    // Bottom-left
    oss << "    <line x1=\"" << (ox - gap - markLen) << "\" y1=\"" << (oy + trimH) << "\" x2=\"" << (ox - gap) << "\" y2=\"" << (oy + trimH) << "\"/>\n";
    oss << "    <line x1=\"" << ox << "\" y1=\"" << (oy + trimH + gap) << "\" x2=\"" << ox << "\" y2=\"" << (oy + trimH + gap + markLen) << "\"/>\n";
    // Bottom-right
    oss << "    <line x1=\"" << (ox + trimW + gap) << "\" y1=\"" << (oy + trimH) << "\" x2=\"" << (ox + trimW + gap + markLen) << "\" y2=\"" << (oy + trimH) << "\"/>\n";
    oss << "    <line x1=\"" << (ox + trimW) << "\" y1=\"" << (oy + trimH + gap) << "\" x2=\"" << (ox + trimW) << "\" y2=\"" << (oy + trimH + gap + markLen) << "\"/>\n";

    if (regMarks && marginMm >= 10.0) {
        auto reg = [&](double cx, double cy) {
            oss << "    <circle cx=\"" << cx << "\" cy=\"" << cy << "\" r=\"2.2\"/>\n";
            oss << "    <line x1=\"" << (cx - 3.6) << "\" y1=\"" << cy << "\" x2=\"" << (cx + 3.6) << "\" y2=\"" << cy << "\"/>\n";
            oss << "    <line x1=\"" << cx << "\" y1=\"" << (cy - 3.6) << "\" x2=\"" << cx << "\" y2=\"" << (cy + 3.6) << "\"/>\n";
        };
        reg(ox + trimW / 2.0, oy - bleedMm - 5.0);
        reg(ox + trimW / 2.0, oy + trimH + bleedMm + 5.0);
        reg(ox - bleedMm - 5.0, oy + trimH / 2.0);
        reg(ox + trimW + bleedMm + 5.0, oy + trimH / 2.0);
    }
    oss << "  </g>\n";

    if (colorBar && marginMm >= 10.0) {
        static constexpr const char* kSwatches[8] = {
            "#00AEEF", "#EC008C", "#FFF200", "#231F20", "#2E3192", "#ED1C24", "#00A651", "#808285"
        };
        double bw = 6.0, bh = 3.2;
        double startX = ox + 12.0;
        double by = oy - bleedMm - 6.6;
        oss << "  <g id=\"color-bar\">\n";
        for (int i = 0; i < 8; ++i) {
            oss << "    <rect x=\"" << (startX + i * bw) << "\" y=\"" << by
                << "\" width=\"" << bw << "\" height=\"" << bh
                << "\" fill=\"" << kSwatches[i] << "\" stroke=\"#333333\" stroke-width=\"0.12\"/>\n";
        }
        oss << "  </g>\n";
    }
}

struct GridStyle {
    bool monthBadge = false;
    std::string weekdayBg;
    std::string sunHeaderBg;
    bool isMini = false;

    std::string monthFont;
    double monthSizePt = 0.0;
    bool monthBold = true;
    bool monthItalic = false;
    std::string monthColor;
    std::string monthAlign;
    double monthOffsetXMm = 0.0, monthOffsetYMm = 0.0, monthRotDeg = 0.0;

    std::string subMonthFont;
    double subMonthSizePt = 0.0;
    bool subMonthItalic = false;
    std::string subMonthColor;
    std::string subMonthAlign;
    double subMonthOffsetXMm = 0.0, subMonthOffsetYMm = 0.0, subMonthRotDeg = 0.0;

    std::string weekdayFont;
    double weekdaySizePt = 0.0;
    bool weekdayBold = true;
    bool weekdayItalic = false;
    std::string weekdayColor;
    std::string sunColor;
    std::string weekdayAlign;
    double weekdayOffsetXMm = 0.0, weekdayOffsetYMm = 0.0, weekdayRotDeg = 0.0;

    std::string dateFont;
    double dateSizePt = 0.0;
    bool dateBold = true;
    bool dateItalic = false;
    std::string dateColor;
    std::string dateSunColor;
    std::string dateAlign;
    double dateOffsetXMm = 0.0, dateOffsetYMm = 0.0, dateRotDeg = 0.0;

    std::string thabanFont;
    double thabanSizePt = 0.0;
    std::string thabanColor;
    std::string thabanAlign;
    double thabanOffsetXMm = 0.0, thabanOffsetYMm = 0.0, thabanRotDeg = 0.0;

    std::string holidayFont;
    double holidaySizePt = 0.0;
    bool holidayBold = true;
    std::string holidayColor;
    std::string holidayAlign;
    double holidayOffsetXMm = 0.0, holidayOffsetYMm = 0.0, holidayRotDeg = 0.0;
};

double ptToMmOrAuto(double pt, double autoMm) {
    return (pt > 0.5) ? std::max(1.2, pt * (25.4 / 72.0)) : autoMm;
}

std::string toAsciiUpper(std::string s) {
    for (char& ch : s) {
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    }
    return s;
}

int parseMetaInt(const document::DocObject& obj, const std::string& key, int fallback) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return fallback;
    try { return std::stoi(it->second); } catch (...) { return fallback; }
}

double parseMetaDouble(const document::DocObject& obj, const std::string& key, double fallback) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return fallback;
    try { return std::stod(it->second); } catch (...) { return fallback; }
}

std::string parseMetaStr(const document::DocObject& obj, const std::string& key, const std::string& fallback = "") {
    auto it = obj.metadata.find(key);
    return (it != obj.metadata.end() && !it->second.empty()) ? it->second : fallback;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : text) {
        if (c == '\r') continue;
        if (c == '\n') {
            lines.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);
    return lines;
}

std::string shapePathSvg(double x, double y, double w, double h, const std::string& variant) {
    std::ostringstream p;
    p << std::fixed << std::setprecision(3);
    document::VectorAsset custom{};
    if (auto* a = document::resolveVector(variant,custom)) {
        p.imbue(std::locale::classic());
        document::visitAsset(*a,x,y,w,h,[&](char op, const auto& coords, int count) {
            p << op;
            for (int i=0; i<count; ++i) p << ' ' << coords[i];
        });
        return p.str();
    }
    if (variant == "wave-bottom") {
        p << "M " << x << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w) << ' ' << (y + h * 0.90)
          << " C " << (x + w * 0.68) << ' ' << (y + h * 0.72) << ' '
          << (x + w * 0.32) << ' ' << (y + h * 1.12) << ' '
          << x << ' ' << (y + h * 0.86) << " Z";
    } else if (variant == "wave-top") {
        p << "M " << x << ' ' << (y + h * 0.22)
          << " C " << (x + w * 0.32) << ' ' << (y - h * 0.14) << ' '
          << (x + w * 0.68) << ' ' << (y + h * 0.38) << ' '
          << (x + w) << ' ' << (y + h * 0.08)
          << " L " << (x + w) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (variant == "ribbon-left") {
        double sl = std::min(w * 0.20, h * 0.48);
        p << "M " << x << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w - sl) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (variant == "ribbon-right") {
        double sl = std::min(w * 0.20, h * 0.48);
        p << "M " << (x + sl) << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (variant == "diagonal-tl") {
        p << "M " << x << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w * 0.58) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (variant == "diagonal-br") {
        p << "M " << (x + w * 0.42) << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    }
    return p.str();
}

std::string clipPathSvg(double x, double y, double w, double h, const std::string& clipShape) {
    std::ostringstream p;
    p << std::fixed << std::setprecision(3);
    if (clipShape == "rounded") {
        double r = std::min(w, h) * 0.08;
        p << "M " << (x + r) << ' ' << y
          << " L " << (x + w - r) << ' ' << y
          << " Q " << (x + w) << ' ' << y << ' ' << (x + w) << ' ' << (y + r)
          << " L " << (x + w) << ' ' << (y + h - r)
          << " Q " << (x + w) << ' ' << (y + h) << ' ' << (x + w - r) << ' ' << (y + h)
          << " L " << (x + r) << ' ' << (y + h)
          << " Q " << x << ' ' << (y + h) << ' ' << x << ' ' << (y + h - r)
          << " L " << x << ' ' << (y + r)
          << " Q " << x << ' ' << y << ' ' << (x + r) << ' ' << y << " Z";
    } else if (clipShape == "slant-right") {
        p << "M " << x << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w * 0.87) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (clipShape == "slant-left") {
        p << "M " << (x + w * 0.13) << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (clipShape == "chevron") {
        p << "M " << (x + w * 0.07) << ' ' << y
          << " L " << (x + w) << ' ' << y
          << " L " << (x + w * 0.93) << ' ' << (y + h)
          << " L " << x << ' ' << (y + h) << " Z";
    } else if (clipShape == "arch") {
        double r = std::min(w * 0.5, h * 0.42);
        p << "M " << x << ' ' << (y + h)
          << " L " << x << ' ' << (y + r)
          << " Q " << x << ' ' << y << ' ' << (x + w * 0.5) << ' ' << y
          << " Q " << (x + w) << ' ' << y << ' ' << (x + w) << ' ' << (y + r)
          << " L " << (x + w) << ' ' << (y + h) << " Z";
    }
    return p.str();
}

void drawCalendarGridSvg(
    std::ostringstream& oss,
    double gx, double gy, double gw, double gh,
    const calendar::MonthGrid& month,
    const SvgExportOptions& opts,
    const document::Color& accentColor,
    const GridStyle& style = {}
) {
    std::string accentHex = SvgExporter::colorToCssHex(accentColor);
    double headerH = style.isMini ? std::max(3.6, gh * 0.145) : std::max(7.0, gh * 0.14);
    double dowH = style.isMini
                      ? std::max(opts.bilingualWeekdays ? 4.0 : 2.8, gh * (opts.bilingualWeekdays ? 0.115 : 0.09))
                      : std::max(opts.bilingualWeekdays ? 7.5 : 5.0, gh * (opts.bilingualWeekdays ? 0.12 : 0.09));
    double bodyY = gy + headerH + dowH;
    double bodyH = std::max(1.0, gh - headerH - dowH);

    static constexpr const char* kMNamesBeng[12] = {
        "জানুয়ারী","ফেব্রুয়ারী","মার্চ","এপ্রিল","মে","জুন",
        "জুলাই","আগস্ট","সেপ্টেম্বর","অক্টোবর","নভেম্বর","ডিসেম্বর"
    };
    static constexpr const char* kMNamesMtei[12] = {
        "ꯖꯥꯅꯨꯋꯥꯔꯤ","ꯐꯦꯕ꯭ꯔꯨꯋꯥꯔꯤ","ꯃꯥꯔ꯭ꯆ","ꯑꯦꯄ꯭ꯔꯤꯜ","ꯃꯦ","ꯖꯨꯟ",
        "ꯖꯨꯂꯥꯏ","ꯑꯣꯒꯁ꯭ꯠ","ꯁꯦꯞꯇꯦꯝꯕꯔ","ꯑꯣꯛꯇꯣꯕꯔ","ꯅꯚꯦꯝꯕꯔ","ꯗꯤꯁꯦꯝꯕꯔ"
    };
    bool useMteiHeader = (opts.secondaryWeekdayLocale == localization::LocaleId::MniMtei);
    std::string mKey = "month." + std::to_string(month.month);
    std::string mLabel = opts.primaryDict.lookup(mKey, monthNameFallback(month.month));
    std::string yrLabel = localization::formatInt(month.year, opts.numeralScript);

    // Header band
    double badgeW = style.monthBadge ? std::max(headerH * 1.15, std::min(gw * 0.16, 18.0)) : 0.0;
    oss << "    <rect x=\"" << gx << "\" y=\"" << gy << "\" width=\"" << gw << "\" height=\"" << headerH
        << "\" fill=\"" << accentHex << "\" rx=\"" << (style.isMini ? 0.6 : 1.2) << "\"/>\n";
    std::string mFam = style.monthFont.empty() ? "Noto Sans, sans-serif" : (style.monthFont + ", Noto Sans, sans-serif");
    std::string mCol = style.monthColor.empty() ? "#FFFFFF" : style.monthColor;
    std::string mWeight = style.monthBold ? "700" : "400";
    std::string mStyle = style.monthItalic ? "italic" : "normal";
    double mFs = ptToMmOrAuto(style.monthSizePt, headerH * (style.isMini ? 0.58 : 0.56));
    if (style.monthBadge) {
        oss << "    <rect x=\"" << gx << "\" y=\"" << gy << "\" width=\"" << badgeW << "\" height=\"" << headerH
            << "\" fill=\"#000000\" fill-opacity=\"0.22\" rx=\"" << (style.isMini ? 0.6 : 1.2) << "\"/>\n";
        std::string numBadge = (month.month < 10 ? "0" : "") + std::to_string(month.month);
        oss << "    <text x=\"" << (gx + badgeW * 0.5) << "\" y=\"" << (gy + headerH * 0.70)
            << "\" text-anchor=\"middle\" font-family=\"" << xmlEscape(mFam) << "\" font-size=\"" << mFs
            << "\" font-weight=\"" << mWeight << "\" font-style=\"" << mStyle << "\" fill=\"" << xmlEscape(mCol) << "\">" << numBadge << "</text>\n";
    }
    auto alignAnchorX = [](double boxX, double boxW, double pad,
                           const std::string& align, const std::string& defAlign,
                           std::string& anchorOut) -> double {
        const std::string& a = align.empty() ? defAlign : align;
        if (a == "center") { anchorOut = "middle"; return boxX + boxW * 0.5; }
        if (a == "right") { anchorOut = "end"; return boxX + boxW - pad; }
        anchorOut = "start";
        return boxX + pad;
    };
    auto rotAttr = [](double deg, double cx, double cy) -> std::string {
        if (std::abs(deg) <= 0.05) return "";
        return " transform=\"rotate(" + std::to_string(deg) + " " + std::to_string(cx) + " " + std::to_string(cy) + ")\"";
    };

    double titlePad = style.isMini ? 2.0 : 4.0;
    std::string mainHdrText = style.isMini ? mLabel : (mLabel + " " + yrLabel);
    std::string mAnchor;
    double mX = alignAnchorX(gx + badgeW, gw - badgeW, titlePad, style.monthAlign, "left", mAnchor) + style.monthOffsetXMm;
    double mY = gy + headerH * 0.69 + style.monthOffsetYMm;
    oss << "    <text x=\"" << mX << "\" y=\"" << mY
        << "\" text-anchor=\"" << mAnchor
        << "\" font-family=\"" << xmlEscape(mFam) << "\" font-size=\"" << mFs
        << "\" font-weight=\"" << mWeight << "\" font-style=\"" << mStyle
        << "\" fill=\"" << xmlEscape(mCol) << "\"" << rotAttr(style.monthRotDeg, mX, mY)
        << ">" << xmlEscape(mainHdrText) << "</text>\n";
    if (opts.bilingualWeekdays && month.month >= 1 && month.month <= 12 && !style.isMini) {
        std::string secLabel = useMteiHeader ? kMNamesMtei[month.month - 1] : kMNamesBeng[month.month - 1];
        if (opts.showThaban) {
            std::string lunarSub;
            for (const auto& cell : month.cells) {
                if (cell.isContext || cell.thaban.empty()) continue;
                const auto& te = cell.thaban[0];
                std::string lm = useMteiHeader
                                     ? (!te.lunarMonthMtei.empty() ? te.lunarMonthMtei : te.lunarMonthBeng)
                                     : (!te.lunarMonthBeng.empty() ? te.lunarMonthBeng : te.lunarMonthMtei);
                if (!lm.empty() && lunarSub.find(lm) == std::string::npos) {
                    if (!lunarSub.empty()) lunarSub += " / ";
                    lunarSub += lm;
                }
            }
            if (!lunarSub.empty()) secLabel += " • " + lunarSub;
        }
        std::string smFam = style.subMonthFont.empty()
                                ? (useMteiHeader ? "Noto Sans Meetei Mayek, Noto Sans, sans-serif"
                                                 : "Noto Sans Bengali, Noto Sans, sans-serif")
                                : (style.subMonthFont + ", Noto Sans, sans-serif");
        std::string smCol = style.subMonthColor.empty() ? "#FFFFFF" : style.subMonthColor;
        double smFs = ptToMmOrAuto(style.subMonthSizePt, headerH * 0.36);
        std::string smAnchor;
        double smX = alignAnchorX(gx + badgeW, gw - badgeW, 4.0, style.subMonthAlign, "right", smAnchor) + style.subMonthOffsetXMm;
        double smY = gy + headerH * 0.68 + style.subMonthOffsetYMm;
        oss << "    <text x=\"" << smX << "\" y=\"" << smY
            << "\" text-anchor=\"" << smAnchor << "\" font-family=\"" << xmlEscape(smFam)
            << "\" font-size=\"" << smFs
            << "\" font-style=\"" << (style.subMonthItalic ? "italic" : "normal")
            << "\" fill=\"" << xmlEscape(smCol) << "\" opacity=\"0.92\""
            << rotAttr(style.subMonthRotDeg, smX, smY) << ">" << xmlEscape(secLabel) << "</text>\n";
    } else if (style.isMini && (opts.bilingualWeekdays || opts.showThaban)) {
        std::string secLabel;
        if (opts.bilingualWeekdays && month.month >= 1 && month.month <= 12) {
            secLabel = useMteiHeader ? kMNamesMtei[month.month - 1] : kMNamesBeng[month.month - 1];
        }
        if (opts.showThaban) {
            std::string lunarSub;
            for (const auto& cell : month.cells) {
                if (cell.isContext || cell.thaban.empty()) continue;
                const auto& te = cell.thaban[0];
                std::string lm = useMteiHeader
                                     ? (!te.lunarMonthMtei.empty() ? te.lunarMonthMtei : te.lunarMonthBeng)
                                     : (!te.lunarMonthBeng.empty() ? te.lunarMonthBeng : te.lunarMonthMtei);
                if (!lm.empty() && lunarSub.find(lm) == std::string::npos) {
                    if (!lunarSub.empty()) lunarSub += "–";
                    lunarSub += lm;
                }
            }
            if (!lunarSub.empty()) {
                if (!secLabel.empty()) secLabel += " • ";
                secLabel += lunarSub;
            }
        }
        if (!secLabel.empty()) {
            oss << "    <text x=\"" << (gx + gw - 1.8) << "\" y=\"" << (gy + headerH * 0.68)
                << "\" text-anchor=\"end\" font-family=\""
                << (useMteiHeader ? "Noto Sans Meetei Mayek, sans-serif" : "Noto Sans Bengali, sans-serif")
                << "\" font-size=\"" << std::max(1.35, headerH * 0.31)
                << "\" fill=\"#FFFFFF\" opacity=\"0.92\">" << xmlEscape(secLabel) << "</text>\n";
        }
    }

    // Weekday strip (bilingual: English + Manipuri Bengali/Meitei Mayek)
    double weekColW = (opts.showIsoWeeks && !style.isMini) ? gw * 0.08 : 0.0;
    double cellW = (gw - weekColW) / 7.0;
    double cellH = bodyH / static_cast<double>(std::max(1, month.rows));
    int startDow = static_cast<int>(month.firstWeekday);

    static constexpr const char* kBengDow[7] = {
        "নোংমাইজিং", "নিংথৌকাবা", "লৈপাকপোকপা", "য়ুমশকৈশা", "শগোলশেল", "ইরাই", "থাংজ"
    };
    static constexpr const char* kMteiDow[7] = {
        "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "ꯅꯤꯡꯊꯧꯀꯥꯕ", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "ꯌꯨꯝꯁꯀꯩꯁ", "ꯁꯒꯣꯜꯁꯦꯜ", "ꯏꯔꯥꯏ", "ꯊꯥꯡꯖ"
    };

    std::string wdBg = style.weekdayBg.empty() ? "#F1F5F9" : style.weekdayBg;
    oss << "    <rect x=\"" << gx << "\" y=\"" << (gy + headerH) << "\" width=\"" << gw
        << "\" height=\"" << dowH << "\" fill=\"" << xmlEscape(wdBg) << "\"/>\n";
    if (!style.sunHeaderBg.empty()) {
        for (int c = 0; c < 7; ++c) {
            if (((startDow + c) % 7) == 0) {
                oss << "    <rect x=\"" << (gx + weekColW + c * cellW) << "\" y=\"" << (gy + headerH)
                    << "\" width=\"" << cellW << "\" height=\"" << dowH
                    << "\" fill=\"" << xmlEscape(style.sunHeaderBg) << "\"/>\n";
            }
        }
    }
    if (opts.showIsoWeeks && !style.isMini) {
        oss << "    <text x=\"" << (gx + weekColW / 2.0) << "\" y=\"" << (gy + headerH + dowH * 0.62)
            << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << (dowH * 0.34)
            << "\" font-weight=\"700\" fill=\"#64748B\">WK</text>\n";
    }
    std::string wdFam = style.weekdayFont.empty() ? "Noto Sans, sans-serif" : (style.weekdayFont + ", Noto Sans, sans-serif");
    std::string wdColDef = style.weekdayColor.empty() ? "#1E293B" : style.weekdayColor;
    std::string sunColDef = style.sunColor.empty() ? "#C00000" : style.sunColor;
    std::string wdWeight = style.weekdayBold ? "700" : "400";
    std::string wdStyle = style.weekdayItalic ? "italic" : "normal";
    double wdFsBiling = ptToMmOrAuto(style.weekdaySizePt, dowH * 0.36);
    double wdFsMono = ptToMmOrAuto(style.weekdaySizePt, dowH * 0.48);

    for (int c = 0; c < 7; ++c) {
        int wd = (startDow + c) % 7;
        std::string wKey = "weekday." + std::to_string(wd) + ".short";
        std::string wLabel = opts.primaryDict.lookup(wKey, weekdayShortFallback(wd));
        bool isSun = (wd == 0);
        std::string wColor = (isSun && !style.sunHeaderBg.empty()) ? "#FFFFFF" : (isSun ? sunColDef : wdColDef);
        std::string sColor = (isSun && !style.sunHeaderBg.empty()) ? "#FFFFFF" : (isSun ? sunColDef : wdColDef);
        double cxMid = gx + weekColW + c * cellW + cellW / 2.0;
        if (opts.bilingualWeekdays) {
            oss << "    <text x=\"" << cxMid
                << "\" y=\"" << (gy + headerH + dowH * 0.44)
                << "\" text-anchor=\"middle\" font-family=\"" << xmlEscape(wdFam) << "\" font-size=\"" << wdFsBiling
                << "\" font-weight=\"" << wdWeight << "\" font-style=\"" << wdStyle << "\" fill=\"" << xmlEscape(wColor) << "\">"
                << xmlEscape(wLabel) << "</text>\n";
            bool useMtei = (opts.secondaryWeekdayLocale == localization::LocaleId::MniMtei);
            double subWdFs = (style.weekdaySizePt > 0.5) ? std::max(1.2, wdFsBiling * 0.78) : std::min(dowH * 0.30, cellW * 0.145);
            oss << "    <text x=\"" << cxMid
                << "\" y=\"" << (gy + headerH + dowH * 0.84)
                << "\" text-anchor=\"middle\" font-family=\""
                << xmlEscape(style.weekdayFont.empty()
                                 ? (useMtei ? "Noto Sans Meetei Mayek, sans-serif" : "Noto Sans Bengali, sans-serif")
                                 : wdFam)
                << "\" font-size=\"" << subWdFs
                << "\" font-style=\"" << wdStyle
                << "\" fill=\"" << xmlEscape(sColor) << "\">"
                << xmlEscape(useMtei ? kMteiDow[wd] : kBengDow[wd]) << "</text>\n";
        } else {
            oss << "    <text x=\"" << cxMid
                << "\" y=\"" << (gy + headerH + dowH * 0.68)
                << "\" text-anchor=\"middle\" font-family=\"" << xmlEscape(wdFam) << "\" font-size=\"" << wdFsMono
                << "\" font-weight=\"" << wdWeight << "\" font-style=\"" << wdStyle << "\" fill=\"" << xmlEscape(wColor) << "\">"
                << xmlEscape(wLabel) << "</text>\n";
        }
    }

    // Cells
    if (opts.showIsoWeeks && !style.isMini) {
        for (int r = 0; r < month.rows; ++r) {
            for (const auto& cell : month.cells) {
                if (cell.row == r && cell.col == 0 && cell.isoWeek.has_value()) {
                    oss << "    <rect x=\"" << gx << "\" y=\"" << (bodyY + r * cellH)
                        << "\" width=\"" << weekColW << "\" height=\"" << cellH
                        << "\" fill=\"#F8FAFC\" stroke=\"#E2E8F0\" stroke-width=\"0.2\"/>\n";
                    oss << "    <text x=\"" << (gx + weekColW / 2.0) << "\" y=\"" << (bodyY + r * cellH + cellH * 0.55)
                        << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << (cellH * 0.28)
                        << "\" fill=\"#64748B\">" << *cell.isoWeek << "</text>\n";
                    break;
                }
            }
        }
    }

    std::string dFam = style.dateFont.empty() ? "Noto Sans, sans-serif" : (style.dateFont + ", Noto Sans, sans-serif");
    std::string dColDef = style.dateColor.empty() ? "#0F172A" : style.dateColor;
    std::string dSunDef = style.dateSunColor.empty() ? "#B91C1C" : style.dateSunColor;
    std::string dStyle = style.dateItalic ? "italic" : "normal";
    double dAuto = std::min(cellH * (style.isMini ? 0.48 : 0.42), cellW * (style.isMini ? 0.36 : 0.34));
    double numSize = ptToMmOrAuto(style.dateSizePt, dAuto);

    double strokeW = style.isMini ? 0.14 : 0.2;
    for (const auto& cell : month.cells) {
        double cx = gx + weekColW + cell.col * cellW;
        double cy = bodyY + cell.row * cellH;
        int wd = calendar::weekdaySundayZero(cell.date);
        bool isSun = (wd == 0);
        bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

        std::string bg = "#FFFFFF";
        if (cell.isContext) bg = opts.showAdjacentDates ? "#F8FAFC" : "#FFFFFF";
        else if (hasHol) bg = "#FEF2F2";
        else if (isSun) bg = "#FFF7ED";

        oss << "    <rect x=\"" << cx << "\" y=\"" << cy << "\" width=\"" << cellW << "\" height=\"" << cellH
            << "\" fill=\"" << bg << "\" stroke=\"#CBD5E1\" stroke-width=\"" << strokeW << "\"/>\n";

        if (cell.isContext && !opts.showAdjacentDates) continue;

        std::string numStr = localization::formatInt(cell.date.day, opts.numeralScript);
        std::string numColor = cell.isContext ? "#94A3B8" : ((isSun || hasHol) ? dSunDef : dColDef);
        std::string numWeight = (!cell.isContext && style.dateBold) ? "700" : "400";
        std::string dAnchor;
        double dxPos = alignAnchorX(cx, cellW, style.isMini ? cellW * 0.1 : cellW * 0.12,
                                    style.dateAlign, style.isMini ? "center" : "left", dAnchor) + style.dateOffsetXMm;
        double dyPos = cy + (style.isMini ? cellH * 0.56 : numSize * 1.15) + style.dateOffsetYMm;
        oss << "    <text x=\"" << dxPos << "\" y=\"" << dyPos
            << "\" text-anchor=\"" << dAnchor
            << "\" font-family=\"" << xmlEscape(dFam) << "\" font-size=\"" << numSize
            << "\" font-weight=\"" << numWeight << "\" font-style=\"" << dStyle
            << "\" fill=\"" << xmlEscape(numColor) << "\""
            << rotAttr(style.dateRotDeg, dxPos, dyPos)
            << ">" << xmlEscape(numStr) << "</text>\n";

        if (opts.showThaban && !cell.thaban.empty() && !cell.isContext) {
            const auto& te = cell.thaban[0];
            if (!style.isMini || cellW >= 12.0) {
                std::string tLabel;
                if (opts.thabanScript == localization::LocaleId::MniMtei && !te.displayMtei.empty()) tLabel = te.displayMtei;
                else if (opts.thabanScript == localization::LocaleId::MniBeng && !te.displayBeng.empty()) tLabel = te.displayBeng;
                else tLabel = !te.rawLabel.empty() ? te.rawLabel : (!te.displayMtei.empty() ? te.displayMtei : te.displayBeng);

                double tAuto = std::max(style.isMini ? 0.95 : 1.35, std::min(cellH * 0.14, cellW * 0.12));
                double tSize = ptToMmOrAuto(style.thabanSizePt, tAuto);
                std::string tFont = style.thabanFont.empty()
                                        ? ((opts.thabanScript == localization::LocaleId::MniMtei)
                                               ? "Noto Sans Meetei Mayek, sans-serif"
                                               : (opts.thabanScript == localization::LocaleId::MniBeng
                                                      ? "Noto Sans Bengali, sans-serif"
                                                      : "sans-serif"))
                                        : (style.thabanFont + ", Noto Sans Meetei Mayek, Noto Sans Bengali, sans-serif");
                std::string tCol = style.thabanColor.empty() ? "#475569" : style.thabanColor;
                double ty = (!style.isMini && hasHol) ? (cy + cellH - 3.6) : (cy + cellH - (style.isMini ? 0.7 : 1.5));
                oss << "    <text x=\"" << (cx + cellW - (style.isMini ? 0.6 : 1.0)) << "\" y=\"" << ty
                    << "\" text-anchor=\"end\" font-family=\"" << xmlEscape(tFont) << "\" font-size=\"" << tSize
                    << "\" fill=\"" << xmlEscape(tCol) << "\">" << xmlEscape(tLabel) << "</text>\n";
            }
            if (!te.phase.empty()) {
                bool isFull = te.phase.find("Purnima") != std::string::npos || te.phase.find("Full") != std::string::npos;
                bool isNew = te.phase.find("Thashi") != std::string::npos || te.phase.find("New") != std::string::npos;
                bool isEkadashi = te.phase.find("Ekadashi") != std::string::npos;
                double mr = style.isMini ? std::min(0.95, cellH * 0.11) : 1.35;
                if (isFull || isNew) {
                    oss << "    <circle cx=\"" << (cx + cellW - mr - 0.8) << "\" cy=\"" << (cy + mr + 0.8)
                        << "\" r=\"" << mr << "\" fill=\"" << (isNew ? "#0F172A" : "#FFFFFF")
                        << "\" stroke=\"#0F172A\" stroke-width=\"" << (style.isMini ? 0.18 : 0.28) << "\"/>\n";
                } else if (isEkadashi) {
                    double ex = cx + cellW - (style.isMini ? 1.8 : 3.2);
                    double ey = cy + (style.isMini ? 1.8 : 2.9);
                    double ew = style.isMini ? 1.0 : 1.8;
                    oss << "    <path d=\"M " << (ex - ew) << " " << ey
                        << " Q " << ex << " " << (ey - ew * 1.1) << " " << (ex + ew) << " " << ey
                        << " Q " << ex << " " << (ey - ew * 0.35) << " " << (ex - ew) << " " << ey
                        << " Z\" fill=\"#0F766E\"/>\n";
                }
            }
        }
        if (hasHol && !style.isMini) {
            std::string holTitle = !cell.holidays[0].nameEn.empty()
                                       ? cell.holidays[0].nameEn
                                       : (!cell.holidays[0].nameMniMtei.empty() ? cell.holidays[0].nameMniMtei : cell.holidays[0].nameHi);
            if (holTitle.size() > 16) holTitle = holTitle.substr(0, 15) + "…";
            std::string badgeCol = !style.holidayColor.empty()
                                       ? style.holidayColor
                                       : (cell.holidays[0].color.empty() ? "#C00000" : cell.holidays[0].color);
            std::string hFam = style.holidayFont.empty() ? "Noto Sans, sans-serif" : (style.holidayFont + ", Noto Sans, sans-serif");
            double hFs = ptToMmOrAuto(style.holidaySizePt, std::max(1.4, std::min(cellH * 0.13, cellW * 0.115)));
            oss << "    <circle cx=\"" << (cx + cellW - 2.6) << "\" cy=\"" << (cy + 2.6)
                << "\" r=\"1.0\" fill=\"" << xmlEscape(badgeCol) << "\"/>\n";
            oss << "    <text x=\"" << (cx + cellW * 0.08) << "\" y=\"" << (cy + cellH - 1.4)
                << "\" font-family=\"" << xmlEscape(hFam) << "\" font-size=\"" << hFs
                << "\" font-weight=\"" << (style.holidayBold ? "600" : "400")
                << "\" fill=\"" << xmlEscape(badgeCol) << "\">" << xmlEscape(holTitle) << "</text>\n";
        }
    }
}

void drawMultiMonthGridSvg(
    std::ostringstream& oss,
    double gx, double gy, double gw, double gh,
    const calendar::CalendarModel& calendar,
    int startMonthIdx,
    int monthStep,
    int monthCount,
    int cols,
    int rows,
    const SvgExportOptions& opts,
    const document::Color& accentColor,
    const GridStyle& style
) {
    if (monthCount <= 0 || calendar.months.empty()) return;
    if (cols <= 0 || rows <= 0) {
        if (monthCount == 12) {
            cols = (gw > gh) ? 4 : 3;
            rows = (gw > gh) ? 3 : 4;
        } else if (monthCount == 6) {
            cols = (gw > gh * 1.1) ? 3 : (gw > gh * 0.65 ? 2 : 1);
            rows = (monthCount + cols - 1) / cols;
        } else if (monthCount == 4) {
            cols = (gw > gh * 0.75) ? 2 : 1;
            rows = (monthCount + cols - 1) / cols;
        } else if (monthCount == 2) {
            cols = (gw > gh * 1.1) ? 2 : 1;
            rows = (monthCount + cols - 1) / cols;
        } else {
            cols = 1;
            rows = monthCount;
        }
    }
    int step = std::max(1, monthStep);
    double gap = (monthCount >= 6) ? 2.5 : 3.5;
    double cellW = (gw - gap * (cols - 1)) / cols;
    double cellH = (gh - gap * (rows - 1)) / rows;
    GridStyle subStyle = style;
    subStyle.isMini = (monthCount >= 4 || cellW < 95.0 || cellH < 62.0);
    for (int i = 0; i < monthCount; ++i) {
        int idx = startMonthIdx + i * step;
        if (idx < 0 || static_cast<size_t>(idx) >= calendar.months.size()) break;
        int r = i / cols;
        int c = i % cols;
        double mx = gx + c * (cellW + gap);
        double my = gy + r * (cellH + gap);
        drawCalendarGridSvg(oss, mx, my, cellW, cellH, calendar.months[static_cast<size_t>(idx)], opts, accentColor, subStyle);
    }
}

} // namespace

std::string SvgExporter::colorToCssHex(const document::Color& col) {
    int r = col.r, g = col.g, b = col.b;
    if (col.space == document::ColorSpace::CMYK) {
        r = static_cast<int>(std::round(255.0 * (1.0 - col.c) * (1.0 - col.k)));
        g = static_cast<int>(std::round(255.0 * (1.0 - col.m) * (1.0 - col.k)));
        b = static_cast<int>(std::round(255.0 * (1.0 - col.y) * (1.0 - col.k)));
    }
    r = std::clamp(r, 0, 255);
    g = std::clamp(g, 0, 255);
    b = std::clamp(b, 0, 255);
    std::ostringstream oss;
    oss << '#' << std::uppercase << std::hex << std::setfill('0')
        << std::setw(2) << r << std::setw(2) << g << std::setw(2) << b;
    return oss.str();
}

std::string SvgExporter::exportPage(
    const document::Document& doc,
    size_t pageIndex,
    const calendar::CalendarModel& calendar,
    const SvgExportOptions& opts
) {
    if (pageIndex >= doc.pages.size()) return "";
    const auto& page = doc.pages[pageIndex];

    double trimW = document::umToMm(page.boxes.trimBox.w);
    double trimH = document::umToMm(page.boxes.trimBox.h);
    double bleed = opts.includeBleed ? document::umToMm(page.boxes.bleedUm) : 0.0;
    double margin = (opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar)
                        ? (bleed + 12.0)
                        : bleed;

    double totalW = trimW + 2.0 * margin;
    double totalH = trimH + 2.0 * margin;
    double ox = margin;
    double oy = margin;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    oss << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << totalW << "mm\" height=\"" << totalH
        << "mm\" viewBox=\"0 0 " << totalW << " " << totalH << "\">\n";
    oss << "  <title>" << xmlEscape(doc.title + " - " + page.name) << "</title>\n";

    // White sheet background
    oss << "  <rect x=\"" << (ox - bleed) << "\" y=\"" << (oy - bleed)
        << "\" width=\"" << (trimW + 2 * bleed) << "\" height=\"" << (trimH + 2 * bleed)
        << "\" fill=\"#FFFFFF\"/>\n";

    // Render page objects ordered by zOrder
    std::vector<const document::DocObject*> sorted;
    for (const auto& obj : page.objects) {
        if (obj.visible) sorted.push_back(&obj);
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const document::DocObject* a, const document::DocObject* b) {
                  return a->zOrder < b->zOrder;
              });

    const calendar::MonthGrid* month = findMonthForPage(page, calendar);

    oss << "  <g id=\"page-content\">\n";
    for (const auto* obj : sorted) {
        double x = ox + document::umToMm(obj->bounds.x);
        double y = oy + document::umToMm(obj->bounds.y);
        double w = document::umToMm(obj->bounds.w);
        double h = document::umToMm(obj->bounds.h);
        std::string fillHex = colorToCssHex(obj->fill);
        std::string strokeAttr = obj->stroke
                                     ? (" stroke=\"" + colorToCssHex(*obj->stroke) + "\" stroke-width=\"" +
                                        std::to_string(std::max(0.15, document::umToMm(obj->strokeWidthUm))) + "\"")
                                     : " stroke=\"none\"";

        double rotDeg = 0.0;
        if (auto itR = obj->metadata.find("rotationDeg"); itR != obj->metadata.end() && !itR->second.empty()) {
            try { rotDeg = std::stod(itR->second); } catch (...) {}
        }
        bool hasRot = std::abs(rotDeg) > 0.05;
        if (hasRot) {
            oss << "    <g transform=\"rotate(" << rotDeg << " " << (x + w * 0.5) << " " << (y + h * 0.5) << ")\">\n";
        }

        switch (obj->kind) {
            case document::ObjectKind::Rect: {
                bool noFill = (parseMetaStr(*obj, "noFill", "0") == "1");
                std::string effFill = noFill ? "none" : fillHex;
                std::string sv = parseMetaStr(*obj, "shapeVariant");
                std::string sp = sv.empty() ? "" : shapePathSvg(x, y, w, h, sv);
                if (!sp.empty()) {
                    oss << ((sv.starts_with("curve:") || document::findAsset(sv)) ? "    <path fill-rule='evenodd' " : "    <path ") << "d=\"" << sp << "\" fill=\"" << effFill
                        << "\" opacity=\"" << obj->opacity << "\"" << strokeAttr << "/>\n";
                } else {
                    double rx = parseMetaDouble(*obj, "cornerRadiusMm", 0.0);
                    std::string rxAttr = (rx > 0.05) ? (" rx=\"" + std::to_string(rx) + "\" ry=\"" + std::to_string(rx) + "\"") : "";
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"" << effFill << "\" opacity=\"" << obj->opacity << "\"" << rxAttr << strokeAttr << "/>\n";
                }
                break;
            }
            case document::ObjectKind::Ellipse: {
                bool noFill = (parseMetaStr(*obj, "noFill", "0") == "1");
                std::string effFill = noFill ? "none" : fillHex;
                oss << "    <ellipse cx=\"" << (x + w / 2.0) << "\" cy=\"" << (y + h / 2.0)
                    << "\" rx=\"" << (w / 2.0) << "\" ry=\"" << (h / 2.0)
                    << "\" fill=\"" << effFill << "\" opacity=\"" << obj->opacity << "\"" << strokeAttr << "/>\n";
                break;
            }
            case document::ObjectKind::Text:
            case document::ObjectKind::VariableText: {
                bool isBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name" &&
                               obj->metadata.find("fontBold") == obj->metadata.end()) ||
                              parseMetaStr(*obj, "fontBold", "0") == "1";
                bool isItalic = parseMetaStr(*obj, "fontItalic", "0") == "1";
                bool isUnderline = parseMetaStr(*obj, "fontUnderline", "0") == "1";
                bool isStrike = parseMetaStr(*obj, "fontStrike", "0") == "1";
                bool isUpper = parseMetaStr(*obj, "textUppercase", "0") == "1";
                double trackingPct = parseMetaDouble(*obj, "letterSpacing", 0.0);
                double lineHeightPct = std::clamp(parseMetaDouble(*obj, "lineHeightPct", 120.0), 80.0, 250.0);
                std::string alignStr = parseMetaStr(*obj, "textAlign", "left");
                std::string vAlignStr = parseMetaStr(*obj, "textVAlign", "middle");
                std::string anchor = "start";
                double tx = x;
                if (alignStr == "center") { anchor = "middle"; tx = x + w * 0.5; }
                else if (alignStr == "right") { anchor = "end"; tx = x + w; }
                std::string fams = obj->fontFamily.empty()
                                       ? "Noto Sans, Noto Sans Meetei Mayek, Noto Sans Bengali, sans-serif"
                                       : (obj->fontFamily + ", Noto Sans Meetei Mayek, Noto Sans Bengali, sans-serif");
                double fontSizePt = document::headingSize(*obj,parseMetaDouble(*obj, "fontSizePt", 0.0));
                std::string rawTxt = isUpper ? toAsciiUpper(obj->text) : obj->text;
                auto lines = splitLines(rawTxt);
                double fsize = (fontSizePt > 0.5)
                                   ? (fontSizePt * (25.4 / 72.0))
                                   : std::max(2.0, (h / static_cast<double>(std::max<size_t>(1, lines.size()))) * 0.58);
                if (fontSizePt <= 0.5 && w > 2.0) {
                    size_t maxCols = 0;
                    for (const auto& ln : lines) {
                        size_t glyphEst = 0;
                        for (unsigned char ch : ln) {
                            if ((ch & 0xC0) != 0x80) ++glyphEst; // count UTF-8 code points
                        }
                        maxCols = std::max(maxCols, glyphEst);
                    }
                    double charFactor = isBold ? 0.63 : 0.56;
                    if (maxCols > 0) {
                        double maxFsW = (w * 0.94) / (static_cast<double>(maxCols) * charFactor);
                        if (fsize > maxFsW) fsize = std::max(1.8, maxFsW);
                    }
                }
                std::string bgHex = parseMetaStr(*obj, "textBgColor");
                if (!bgHex.empty()) {
                    double rad = std::min(2.0, h * 0.18);
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" rx=\"" << rad << "\" fill=\"" << xmlEscape(bgHex) << "\" opacity=\"" << obj->opacity << "\"/>\n";
                }
                bool isSmallCaps = (parseMetaStr(*obj, "textSmallCaps", "0") == "1");
                int superSub = static_cast<int>(std::lround(parseMetaDouble(*obj, "textSuperSub", 0.0)));
                double hScale = std::clamp(parseMetaDouble(*obj, "textHScale", 100.0), 50.0, 200.0) / 100.0;
                double vScale = std::clamp(parseMetaDouble(*obj, "textVScale", 100.0), 50.0, 200.0) / 100.0;
                double baselineShiftPt = std::clamp(parseMetaDouble(*obj, "baselineShiftPt", 0.0), -40.0, 40.0);
                double baselineShiftMm = baselineShiftPt * (25.4 / 72.0);
                double padMm = std::clamp(parseMetaDouble(*obj, "textPadMm", 0.0), 0.0, 20.0);
                std::string warpMode = parseMetaStr(*obj, "textWarp", "none");
                double warpBend = std::clamp(parseMetaDouble(*obj, "textWarpBend", 0.0), -60.0, 60.0);
                double effFsize = fsize;
                double effBsMm = baselineShiftMm;
                if (superSub == 1) { effFsize *= 0.62; effBsMm += fsize * 0.34; }
                else if (superSub == 2) { effFsize *= 0.62; effBsMm -= fsize * 0.16; }

                std::string decorAttr;
                if (isUnderline && isStrike) decorAttr = " text-decoration=\"underline line-through\"";
                else if (isUnderline) decorAttr = " text-decoration=\"underline\"";
                else if (isStrike) decorAttr = " text-decoration=\"line-through\"";
                std::string spacingAttr;
                if (std::abs(trackingPct) > 0.05) {
                    spacingAttr = " letter-spacing=\"" + std::to_string(fsize * (trackingPct / 100.0)) + "\"";
                }
                if (isSmallCaps) spacingAttr += " font-variant=\"small-caps\"";
                if (std::abs(effBsMm) > 0.05) spacingAttr += " baseline-shift=\"" + std::to_string(effBsMm) + "\"";
                bool hasHVScale = (std::abs(hScale - 1.0) > 0.01 || std::abs(vScale - 1.0) > 0.01);

                std::string textStrokeColor = parseMetaStr(*obj, "textStrokeColor");
                double textStrokeW = parseMetaDouble(*obj, "textStrokeWidthMm", 0.0);
                bool hasTextStroke = (!textStrokeColor.empty() && textStrokeW > 0.05);
                std::string textShadowColor = parseMetaStr(*obj, "textShadowColor");
                double textShadowOff = parseMetaDouble(*obj, "textShadowOffsetMm", 0.0);
                bool hasTextShadow = (!textShadowColor.empty() && textShadowOff > 0.05);

                double adjTx = tx;
                if (anchor == "start") adjTx = x + padMm;
                else if (anchor == "end") adjTx = x + w - padMm;
                double adjW = std::max(2.0, w - 2.0 * padMm);
                double adjH = std::max(2.0, h - 2.0 * padMm);

                auto emitTextLayer = [&](double lx, double ly, const std::string& content,
                                         const std::string& layerFill, const std::string& extraAttrs) {
                    std::string xform;
                    if (hasHVScale) {
                        xform = " transform=\"translate(" + std::to_string(lx) + "," + std::to_string(ly) +
                                ") scale(" + std::to_string(hScale) + "," + std::to_string(vScale) +
                                ") translate(" + std::to_string(-lx) + "," + std::to_string(-ly) + ")\"";
                    }
                    oss << "    <text x=\"" << lx << "\" y=\"" << ly
                        << "\" text-anchor=\"" << anchor
                        << "\" font-family=\"" << xmlEscape(fams)
                        << "\" font-size=\"" << effFsize
                        << "\" font-weight=\"" << (isBold ? "700" : "400")
                        << "\" font-style=\"" << (isItalic ? "italic" : "normal") << "\""
                        << decorAttr << spacingAttr << xform
                        << " fill=\"" << layerFill << "\"" << extraAttrs << ">"
                        << xmlEscape(content) << "</text>\n";
                };
                auto emitStyledLine = [&](double lx, double ly, const std::string& content) {
                    if (hasTextShadow) {
                        emitTextLayer(lx + textShadowOff, ly + textShadowOff, content, textShadowColor, "");
                    }
                    if (hasTextStroke) {
                        emitTextLayer(lx, ly, content, "none",
                                      " stroke=\"" + textStrokeColor + "\" stroke-width=\"" +
                                      std::to_string(textStrokeW) + "\" stroke-linejoin=\"round\" stroke-linecap=\"round\"");
                    }
                    emitTextLayer(lx, ly, content, fillHex, "");
                };

                auto richSpans = richtext::parseSpans(parseMetaStr(*obj, "richRuns"));
                std::string writingMode = parseMetaStr(*obj, "writingMode", "horizontal-tb");
                std::string pathMode = parseMetaStr(*obj, "textPathMode", "none");
                double pathOffPct = std::clamp(parseMetaDouble(*obj, "textPathOffsetPct", 0.0), -50.0, 50.0);
                std::string textMode = parseMetaStr(*obj, "textMode", "paragraph");
                bool hasWarp = (warpMode != "none" && !warpMode.empty() && std::abs(warpBend) > 0.4);

                if (textMode != "point" && richSpans.empty() && writingMode != "vertical-rl" &&
                    (pathMode == "none" || pathMode.empty()) && !hasWarp &&
                    adjW > 2.0 && adjH >= fsize * 1.65) {
                    auto estWidthMm = [&](const std::string& s) -> double {
                        double wSum = 0.0;
                        size_t cps = 0;
                        for (size_t i = 0; i < s.size();) {
                            unsigned char b = static_cast<unsigned char>(s[i]);
                            size_t step = (b < 0x80) ? 1 : ((b & 0xE0) == 0xC0 ? 2 : ((b & 0xF0) == 0xE0 ? 3 : 4));
                            step = std::min(step, s.size() - i);
                            ++cps;
                            if (step > 1) {
                                wSum += 0.65 * effFsize;
                            } else {
                                char c = s[i];
                                if (c == ' ') wSum += 0.27 * effFsize;
                                else if (c == 'i' || c == 'l' || c == 'I' || c == 'j' || c == 't' || c == 'f' ||
                                         c == 'r' || c == '1' || c == '.' || c == ',' || c == ':' || c == ';' ||
                                         c == '!' || c == '\'' || c == '|' || c == '-') wSum += 0.31 * effFsize;
                                else if (c == 'W' || c == 'M' || c == 'm' || c == '@' || c == '%') wSum += 0.70 * effFsize;
                                else if (c >= 'A' && c <= 'Z') wSum += 0.57 * effFsize;
                                else wSum += 0.49 * effFsize;
                            }
                            i += step;
                        }
                        if (isBold) wSum *= 1.07;
                        wSum *= hScale;
                        if (cps > 1 && std::abs(trackingPct) > 0.05) {
                            wSum += static_cast<double>(cps - 1) * fsize * (trackingPct / 100.0);
                        }
                        return wSum;
                    };

                    std::vector<std::string> wrapped;
                    for (const auto& para : lines) {
                        if (para.empty() || estWidthMm(para) <= adjW * 1.02) {
                            wrapped.push_back(para);
                            continue;
                        }
                        std::string cur;
                        size_t pos = 0;
                        while (pos < para.size()) {
                            while (pos < para.size() && para[pos] == ' ') ++pos;
                            if (pos >= para.size()) break;
                            size_t nextSp = para.find(' ', pos);
                            std::string word = (nextSp == std::string::npos)
                                                   ? para.substr(pos)
                                                   : para.substr(pos, nextSp - pos);
                            if (cur.empty()) {
                                cur = word;
                            } else {
                                std::string cand = cur + " " + word;
                                if (estWidthMm(cand) <= adjW * 1.02) {
                                    cur = std::move(cand);
                                } else {
                                    wrapped.push_back(std::move(cur));
                                    cur = word;
                                }
                            }
                            if (nextSp == std::string::npos) break;
                            pos = nextSp + 1;
                        }
                        if (!cur.empty()) wrapped.push_back(std::move(cur));
                    }
                    if (!wrapped.empty()) lines = std::move(wrapped);
                }

                double lineH = fsize * (lineHeightPct / 100.0);
                double blockH = (lines.size() <= 1)
                                    ? fsize
                                    : ((static_cast<double>(lines.size()) - 1.0) * lineH + fsize);
                double startY = y + padMm + (adjH - blockH) * 0.5 + fsize * 0.85;
                if (vAlignStr == "top") {
                    startY = y + padMm + fsize * 0.92;
                } else if (vAlignStr == "bottom") {
                    startY = y + h - padMm - blockH + fsize * 0.85;
                }

                auto splitUtf8Glyphs = [](const std::string& ln) {
                    std::vector<std::string> gs;
                    for (size_t gi = 0; gi < ln.size();) {
                        unsigned char b0 = static_cast<unsigned char>(ln[gi]);
                        size_t step = (b0 < 0x80) ? 1 : ((b0 & 0xE0) == 0xC0 ? 2 : ((b0 & 0xF0) == 0xE0 ? 3 : 4));
                        step = std::min(step, ln.size() - gi);
                        gs.push_back(ln.substr(gi, step));
                        gi += step;
                    }
                    return gs;
                };

                if (writingMode == "vertical-rl") {
                    double colStep = std::max(effFsize * 1.15, lineH);
                    double startColX = x + w - padMm - effFsize * 0.6;
                    for (size_t li = 0; li < lines.size(); ++li) {
                        auto gs = splitUtf8Glyphs(lines[li]);
                        double colX = startColX - static_cast<double>(li) * colStep;
                        double gStep = effFsize * (lineHeightPct / 100.0);
                        double totalColH = static_cast<double>(gs.size()) * gStep;
                        double gy = y + padMm + effFsize * 0.85;
                        if (vAlignStr == "middle") gy = y + padMm + (adjH - totalColH) * 0.5 + effFsize * 0.85;
                        else if (vAlignStr == "bottom") gy = y + h - padMm - totalColH + effFsize * 0.85;
                        for (size_t idx = 0; idx < gs.size(); ++idx) {
                            oss << "    <text x=\"" << colX << "\" y=\"" << (gy + static_cast<double>(idx) * gStep)
                                << "\" text-anchor=\"middle\" font-family=\"" << xmlEscape(fams)
                                << "\" font-size=\"" << effFsize
                                << "\" font-weight=\"" << (isBold ? "700" : "400")
                                << "\" font-style=\"" << (isItalic ? "italic" : "normal") << "\""
                                << " fill=\"" << fillHex << "\">" << xmlEscape(gs[idx]) << "</text>\n";
                        }
                    }
                    break;
                }

                if (pathMode != "none" && !lines.empty()) {
                    auto gs = splitUtf8Glyphs(lines[0]);
                    if (!gs.empty()) {
                        constexpr double kPi = 3.14159265358979323846;
                        double cx = x + w * 0.5;
                        double cy = y + h * 0.5;
                        bool isTop = (pathMode == "arc_up" || pathMode == "circle_top");
                        bool isCircle = (pathMode == "circle_top" || pathMode == "circle_bottom");
                        double r = isCircle ? std::max(4.0, std::min(adjW, adjH) * 0.42)
                                            : std::max(8.0, std::max(adjW * 0.58, adjH * 1.1));
                        double arcCy = isCircle ? cy : (isTop ? (y + h + r - adjH * 0.85) : (y - r + adjH * 0.85));
                        double gStep = effFsize * (isBold ? 0.62 : 0.55) * hScale + fsize * (trackingPct / 100.0);
                        double totalLen = static_cast<double>(gs.size()) * gStep;
                        double totalAng = std::clamp(totalLen / r, 0.05, 1.85 * kPi);
                        double shiftAng = (pathOffPct / 100.0) * kPi;
                        double midAng = isTop ? (-kPi * 0.5 + shiftAng) : (kPi * 0.5 + shiftAng);
                        double startAng = isTop ? (midAng - totalAng * 0.5) : (midAng + totalAng * 0.5);
                        double dAng = (gs.size() > 1) ? (totalAng / static_cast<double>(gs.size())) : 0.0;
                        for (size_t idx = 0; idx < gs.size(); ++idx) {
                            double ang = isTop ? (startAng + (static_cast<double>(idx) + 0.5) * dAng)
                                               : (startAng - (static_cast<double>(idx) + 0.5) * dAng);
                            double gx = cx + r * std::cos(ang);
                            double gy = arcCy + r * std::sin(ang);
                            double rotDeg = isTop ? ((ang + kPi * 0.5) * 180.0 / kPi)
                                                  : ((ang - kPi * 0.5) * 180.0 / kPi);
                            oss << "    <text x=\"0\" y=\"0\" transform=\"translate(" << gx << "," << gy
                                << ") rotate(" << rotDeg << ") scale(" << hScale << "," << vScale << ")\""
                                << " text-anchor=\"middle\" font-family=\"" << xmlEscape(fams)
                                << "\" font-size=\"" << effFsize
                                << "\" font-weight=\"" << (isBold ? "700" : "400")
                                << "\" font-style=\"" << (isItalic ? "italic" : "normal") << "\""
                                << " fill=\"" << fillHex << "\">" << xmlEscape(gs[idx]) << "</text>\n";
                        }
                        break;
                    }
                }

                if (!warpMode.empty() && warpMode != "none" && std::abs(warpBend) > 0.5 && lines.size() == 1) {
                    const std::string& ln = lines[0];
                    std::vector<std::string> glyphs;
                    for (size_t gi = 0; gi < ln.size();) {
                        unsigned char b0 = static_cast<unsigned char>(ln[gi]);
                        size_t step = (b0 < 0x80) ? 1 : ((b0 & 0xE0) == 0xC0 ? 2 : ((b0 & 0xF0) == 0xE0 ? 3 : 4));
                        step = std::min(step, ln.size() - gi);
                        glyphs.push_back(ln.substr(gi, step));
                        gi += step;
                    }
                    double gStep = effFsize * (isBold ? 0.58 : 0.52) * hScale + fsize * (trackingPct / 100.0);
                    double totalW = static_cast<double>(glyphs.size()) * gStep;
                    double startX = x + padMm;
                    if (anchor == "middle") startX = x + padMm + (adjW - totalW) * 0.5;
                    else if (anchor == "end") startX = x + w - padMm - totalW;
                    double amp = std::max(3.0, adjH * 0.85) * (warpBend / 100.0);
                    constexpr double kPi = 3.14159265358979323846;
                    for (size_t idx = 0; idx < glyphs.size(); ++idx) {
                        double t = glyphs.size() > 1 ? static_cast<double>(idx) / static_cast<double>(glyphs.size() - 1) : 0.5;
                        double dy = 0.0, slope = 0.0;
                        if (warpMode == "arc" || warpMode == "arch") {
                            double u = t * 2.0 - 1.0;
                            dy = -amp * (1.0 - u * u);
                            slope = (totalW > 1.0) ? (4.0 * amp * u / totalW) : 0.0;
                        } else if (warpMode == "flag") {
                            dy = -amp * std::sin(t * 2.0 * kPi);
                            slope = (totalW > 1.0) ? (-amp * 2.0 * kPi * std::cos(t * 2.0 * kPi) / totalW) : 0.0;
                        } else if (warpMode == "wave") {
                            dy = -amp * 0.7 * std::sin(t * 3.0 * kPi);
                            slope = (totalW > 1.0) ? (-amp * 0.7 * 3.0 * kPi * std::cos(t * 3.0 * kPi) / totalW) : 0.0;
                        } else if (warpMode == "rise") {
                            dy = -amp * (t - 0.5) * 1.4;
                            slope = (totalW > 1.0) ? (-amp * 1.4 / totalW) : 0.0;
                        }
                        double deg = (warpMode == "arch") ? 0.0 : (std::atan(slope) * 180.0 / kPi);
                        double gx = startX + (static_cast<double>(idx) + 0.5) * gStep;
                        double gy = startY + dy;
                        oss << "    <text x=\"0\" y=\"0\" transform=\"translate(" << gx << "," << gy
                            << ") rotate(" << deg << ") scale(" << hScale << "," << vScale << ")\""
                            << " text-anchor=\"middle\" font-family=\"" << xmlEscape(fams)
                            << "\" font-size=\"" << effFsize
                            << "\" font-weight=\"" << (isBold ? "700" : "400")
                            << "\" font-style=\"" << (isItalic ? "italic" : "normal") << "\""
                            << (isSmallCaps ? " font-variant=\"small-caps\"" : "")
                            << " fill=\"" << fillHex << "\">" << xmlEscape(glyphs[idx]) << "</text>\n";
                    }
                    break;
                }

                int lineCpOffset = 0;
                for (size_t li = 0; li < lines.size(); ++li) {
                    double ly = startY + static_cast<double>(li) * lineH;
                    if (richSpans.empty()) {
                        emitStyledLine(adjTx, ly, lines[li]);
                    } else {
                        auto runs = richtext::resolveLineRuns(
                            lines[li], lineCpOffset, richSpans, fillHex,
                            fontSizePt > 0.5 ? fontSizePt : (fsize * 72.0 / 25.4),
                            isBold, isItalic, isUnderline, obj->fontFamily,
                            baselineShiftPt, superSub, isSmallCaps);
                        auto emitRuns = [&](double lx, double lly, const std::string& forceFill, const std::string& extra) {
                            std::string xform;
                            if (hasHVScale) {
                                xform = " transform=\"translate(" + std::to_string(lx) + "," + std::to_string(lly) +
                                        ") scale(" + std::to_string(hScale) + "," + std::to_string(vScale) +
                                        ") translate(" + std::to_string(-lx) + "," + std::to_string(-lly) + ")\"";
                            }
                            oss << "    <text x=\"" << lx << "\" y=\"" << lly
                                << "\" text-anchor=\"" << anchor
                                << "\" font-family=\"" << xmlEscape(fams) << "\""
                                << spacingAttr << xform << extra << ">";
                            for (const auto& rn : runs) {
                                double rFs = (rn.sizePt > 0.5) ? (rn.sizePt * (25.4 / 72.0)) : fsize;
                                double rBs = rn.baselineShiftPt * (25.4 / 72.0);
                                if (rn.superSub == 1) { rFs *= 0.62; rBs += fsize * 0.34; }
                                else if (rn.superSub == 2) { rFs *= 0.62; rBs -= fsize * 0.16; }
                                std::string rFill = forceFill.empty() ? rn.colorHex : forceFill;
                                oss << "<tspan fill=\"" << xmlEscape(rFill) << "\"";
                                if (!rn.fontFamily.empty()) oss << " font-family=\"" << xmlEscape(rn.fontFamily) << "\"";
                                oss << " font-size=\"" << rFs
                                    << "\" font-weight=\"" << (rn.bold ? "700" : "400")
                                    << "\" font-style=\"" << (rn.italic ? "italic" : "normal") << "\"";
                                if (rn.smallCaps) oss << " font-variant=\"small-caps\"";
                                if (std::abs(rBs) > 0.05) oss << " baseline-shift=\"" << rBs << "\"";
                                if (rn.underline && isStrike) oss << " text-decoration=\"underline line-through\"";
                                else if (rn.underline) oss << " text-decoration=\"underline\"";
                                else if (isStrike) oss << " text-decoration=\"line-through\"";
                                oss << ">" << xmlEscape(rn.text) << "</tspan>";
                            }
                            oss << "</text>\n";
                        };
                        if (hasTextShadow) emitRuns(adjTx + textShadowOff, ly + textShadowOff, textShadowColor, "");
                        if (hasTextStroke) {
                            emitRuns(adjTx, ly, "none",
                                     " stroke=\"" + textStrokeColor + "\" stroke-width=\"" +
                                     std::to_string(textStrokeW) + "\" stroke-linejoin=\"round\" stroke-linecap=\"round\"");
                        }
                        emitRuns(adjTx, ly, "", "");
                    }
                    lineCpOffset += richtext::utf8CodepointLength(lines[li]) + 1;
                }
                break;
            }
            case document::ObjectKind::Image: {
                std::string gMode = parseMetaStr(*obj, "gradientMask", "none");
                double gStr = std::clamp(parseMetaDouble(*obj, "gradientStrength", 100.0), 0.0, 100.0) / 100.0;
                std::string clipShape = parseMetaStr(*obj, "clipShape");
                bool isCircle = (clipShape == "circle");
                std::string clipPathD = (!clipShape.empty() && clipShape != "rect" && !isCircle)
                                            ? clipPathSvg(x, y, w, h, clipShape)
                                            : "";
                std::string clipAttr;
                if (isCircle || !clipPathD.empty()) {
                    std::string cid = "clip-" + xmlEscape(obj->id);
                    if (isCircle) {
                        oss << "    <defs><clipPath id=\"" << cid << "\"><ellipse cx=\"" << (x + w * 0.5)
                            << "\" cy=\"" << (y + h * 0.5) << "\" rx=\"" << (w * 0.5) << "\" ry=\"" << (h * 0.5)
                            << "\"/></clipPath></defs>\n";
                    } else {
                        oss << "    <defs><clipPath id=\"" << cid << "\"><path d=\"" << clipPathD
                            << "\"/></clipPath></defs>\n";
                    }
                    clipAttr = " clip-path=\"url(#" + cid + ")\"";
                }
                bool flipH = (parseMetaStr(*obj, "flipH", "0") == "1");
                bool flipV = (parseMetaStr(*obj, "flipV", "0") == "1");
                std::string preset = parseMetaStr(*obj, "photoPreset", "original");
                double sat = std::clamp(parseMetaDouble(*obj, "saturation", 0.0), -100.0, 100.0);
                double bright = std::clamp(parseMetaDouble(*obj, "brightness", 0.0), -100.0, 100.0);
                double contrast = std::clamp(parseMetaDouble(*obj, "contrast", 0.0), -100.0, 100.0);
                bool gray = (parseMetaStr(*obj, "grayscale", "0") == "1") || (preset == "bw");
                std::string filterCss;
                auto addF = [&](const std::string& f) {
                    if (!filterCss.empty()) filterCss += " ";
                    filterCss += f;
                };
                if (std::abs(bright) > 0.5) addF("brightness(" + std::to_string(std::max(0.0, 1.0 + bright / 100.0)) + ")");
                if (std::abs(contrast) > 0.5) addF("contrast(" + std::to_string(std::max(0.0, 1.0 + contrast / 100.0)) + ")");
                if (std::abs(sat) > 0.5) addF("saturate(" + std::to_string(std::max(0.0, 1.0 + sat / 100.0)) + ")");
                if (preset == "vivid") addF("contrast(1.12) saturate(1.32)");
                else if (preset == "warm") addF("sepia(0.18) saturate(1.12)");
                else if (preset == "cool") addF("hue-rotate(12deg) saturate(0.95)");
                else if (preset == "vintage") addF("sepia(0.38) contrast(0.92)");
                else if (preset == "fade") addF("contrast(0.82) brightness(1.08) saturate(0.75)");
                if (gray) addF("grayscale(1)");
                std::string styleAttr = filterCss.empty() ? "" : (" style=\"filter:" + filterCss + ";\"");

                bool embedded = false;
                if (!obj->assetPath.empty()) {
                    auto ait = doc.assets.find(obj->assetPath);
                    if (ait != doc.assets.end() && !ait->second.empty()) {
                        std::string mime = detectImageMime(ait->second, obj->assetPath);
                        std::string b64 = base64Encode(ait->second);
                        auto box = placeImage(*obj, x, y, w, h, obj->imagePixelW, obj->imagePixelH);
                        if (clipAttr.empty()) {
                            const auto cid = "frame-" + xmlEscape(obj->id);
                            oss << "    <defs><clipPath id=\"" << cid << "\"><rect x=\"" << x << "\" y=\"" << y
                                << "\" width=\"" << w << "\" height=\"" << h << "\"/></clipPath></defs>\n";
                            clipAttr = " clip-path=\"url(#" + cid + ")\"";
                        }
                        oss << "    <g" << clipAttr << ">\n";
                        if (flipH || flipV) {
                            double tx = flipH ? (2.0 * x + w) : 0.0;
                            double ty = flipV ? (2.0 * y + h) : 0.0;
                            oss << "    <g transform=\"translate(" << tx << "," << ty << ") scale("
                                << (flipH ? -1 : 1) << "," << (flipV ? -1 : 1) << ")\">\n";
                        }
                        oss << "    <image x=\"" << box.x << "\" y=\"" << box.y << "\" width=\"" << box.width << "\" height=\"" << box.height
                            << "\" href=\"data:" << mime << ";base64," << b64
                            << "\" preserveAspectRatio=\"xMidYMid slice\" opacity=\"" << obj->opacity << "\""
                            << styleAttr << "/>\n";
                        if (flipH || flipV) oss << "    </g>\n";
                        oss << "    </g>\n";
                        embedded = true;
                    }
                }
                if (!embedded) {
                    if (isCircle) {
                        oss << "    <ellipse cx=\"" << (x + w * 0.5) << "\" cy=\"" << (y + h * 0.5)
                            << "\" rx=\"" << (w * 0.5) << "\" ry=\"" << (h * 0.5)
                            << "\" fill=\"#E2E8F0\" opacity=\"" << obj->opacity
                            << "\" stroke=\"#94A3B8\" stroke-width=\"0.3\" stroke-dasharray=\"2,2\"/>\n";
                    } else if (!clipPathD.empty()) {
                        oss << "    <path d=\"" << clipPathD
                            << "\" fill=\"#E2E8F0\" opacity=\"" << obj->opacity
                            << "\" stroke=\"#94A3B8\" stroke-width=\"0.3\" stroke-dasharray=\"2,2\"/>\n";
                    } else {
                        oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                            << "\" fill=\"#E2E8F0\" opacity=\"" << obj->opacity
                            << "\" stroke=\"#94A3B8\" stroke-width=\"0.3\" stroke-dasharray=\"2,2\"/>\n";
                    }
                }
                if (gMode != "none" && gStr > 0.01) {
                    std::string gid = "grad-" + xmlEscape(obj->id);
                    if (gMode == "radial-vignette") {
                        oss << "    <defs><radialGradient id=\"" << gid << "\">"
                            << "<stop offset=\"0%\" stop-color=\"#FFFFFF\" stop-opacity=\"0\"/>"
                            << "<stop offset=\"100%\" stop-color=\"#FFFFFF\" stop-opacity=\"" << gStr << "\"/>"
                            << "</radialGradient></defs>\n";
                    } else {
                        double x1 = 0, y1 = 0, x2 = 0, y2 = 1;
                        if (gMode == "bottom-to-top") { y1 = 1; y2 = 0; }
                        else if (gMode == "left-to-right") { x2 = 1; y2 = 0; }
                        else if (gMode == "right-to-left") { x1 = 1; y2 = 0; }
                        oss << "    <defs><linearGradient id=\"" << gid << "\" x1=\"" << x1 << "\" y1=\"" << y1
                            << "\" x2=\"" << x2 << "\" y2=\"" << y2 << "\">"
                            << "<stop offset=\"0%\" stop-color=\"#FFFFFF\" stop-opacity=\"0\"/>"
                            << "<stop offset=\"100%\" stop-color=\"#FFFFFF\" stop-opacity=\"" << gStr << "\"/>"
                            << "</linearGradient></defs>\n";
                    }
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"url(#" << gid << ")\"" << clipAttr << "/>\n";
                }
                if (!embedded) {
                    double lblSize = std::clamp(std::min(w * 0.12, h * 0.14), 1.8, 6.0);
                    oss << "    <text x=\"" << (x + w / 2.0) << "\" y=\"" << (y + h / 2.0 + lblSize * 0.35)
                        << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << lblSize
                        << "\" fill=\"#64748B\">" << xmlEscape(obj->name.empty() ? "Image Placeholder" : obj->name) << "</text>\n";
                }
                break;
            }
            case document::ObjectKind::CalendarGrid: {
                int mpp = parseMetaInt(*obj, "monthsPerPage", 1);
                int gCols = parseMetaInt(*obj, "gridCols", 0);
                int gRows = parseMetaInt(*obj, "gridRows", 0);
                int step = std::max(1, parseMetaInt(*obj, "monthStep", 1));
                bool hasStartOffset = (obj->metadata.find("startMonthOffset") != obj->metadata.end() &&
                                       !obj->metadata.at("startMonthOffset").empty());
                int startIdx = hasStartOffset
                                   ? parseMetaInt(*obj, "startMonthOffset", 0)
                                   : (parseMetaInt(*obj, "sheetIndex", static_cast<int>(pageIndex)) * mpp);
                GridStyle gStyle;
                gStyle.monthBadge = (parseMetaStr(*obj, "monthBadge", "0") == "1");
                gStyle.weekdayBg = parseMetaStr(*obj, "weekdayBg");
                gStyle.sunHeaderBg = parseMetaStr(*obj, "sunHeaderBg");
                gStyle.monthFont = parseMetaStr(*obj, "calMonthFont");
                gStyle.monthSizePt = parseMetaDouble(*obj, "calMonthSizePt", 0.0);
                gStyle.monthBold = (parseMetaStr(*obj, "calMonthBold", "1") == "1");
                gStyle.monthItalic = (parseMetaStr(*obj, "calMonthItalic", "0") == "1");
                gStyle.monthColor = parseMetaStr(*obj, "calMonthColor");
                gStyle.subMonthFont = parseMetaStr(*obj, "calSubMonthFont");
                gStyle.subMonthSizePt = parseMetaDouble(*obj, "calSubMonthSizePt", 0.0);
                gStyle.subMonthItalic = (parseMetaStr(*obj, "calSubMonthItalic", "0") == "1");
                gStyle.subMonthColor = parseMetaStr(*obj, "calSubMonthColor");
                gStyle.weekdayFont = parseMetaStr(*obj, "calWeekdayFont");
                gStyle.weekdaySizePt = parseMetaDouble(*obj, "calWeekdaySizePt", 0.0);
                gStyle.weekdayBold = (parseMetaStr(*obj, "calWeekdayBold", "1") == "1");
                gStyle.weekdayItalic = (parseMetaStr(*obj, "calWeekdayItalic", "0") == "1");
                gStyle.weekdayColor = parseMetaStr(*obj, "calWeekdayColor");
                gStyle.sunColor = parseMetaStr(*obj, "calSunColor");
                gStyle.dateFont = parseMetaStr(*obj, "calDateFont");
                gStyle.dateSizePt = parseMetaDouble(*obj, "calDateSizePt", 0.0);
                gStyle.dateBold = (parseMetaStr(*obj, "calDateBold", "1") == "1");
                gStyle.dateItalic = (parseMetaStr(*obj, "calDateItalic", "0") == "1");
                gStyle.dateColor = parseMetaStr(*obj, "calDateColor");
                gStyle.dateSunColor = parseMetaStr(*obj, "calDateSunColor");
                gStyle.thabanFont = parseMetaStr(*obj, "calThabanFont");
                gStyle.thabanSizePt = parseMetaDouble(*obj, "calThabanSizePt", 0.0);
                gStyle.thabanColor = parseMetaStr(*obj, "calThabanColor");
                gStyle.holidayFont = parseMetaStr(*obj, "calHolidayFont");
                gStyle.holidaySizePt = parseMetaDouble(*obj, "calHolidaySizePt", 0.0);
                gStyle.holidayBold = (parseMetaStr(*obj, "calHolidayBold", "1") == "1");
                gStyle.holidayColor = parseMetaStr(*obj, "calHolidayColor");
                auto loadSubPosSvg = [&](const std::string& pfx, std::string& al, double& oxm, double& oym, double& rdg) {
                    al = parseMetaStr(*obj, pfx + "Align");
                    oxm = parseMetaDouble(*obj, pfx + "OffsetXMm", 0.0);
                    oym = parseMetaDouble(*obj, pfx + "OffsetYMm", 0.0);
                    rdg = parseMetaDouble(*obj, pfx + "RotDeg", 0.0);
                };
                loadSubPosSvg("calMonth",    gStyle.monthAlign,    gStyle.monthOffsetXMm,    gStyle.monthOffsetYMm,    gStyle.monthRotDeg);
                loadSubPosSvg("calSubMonth", gStyle.subMonthAlign, gStyle.subMonthOffsetXMm, gStyle.subMonthOffsetYMm, gStyle.subMonthRotDeg);
                loadSubPosSvg("calWeekday",  gStyle.weekdayAlign,  gStyle.weekdayOffsetXMm,  gStyle.weekdayOffsetYMm,  gStyle.weekdayRotDeg);
                loadSubPosSvg("calDate",     gStyle.dateAlign,     gStyle.dateOffsetXMm,     gStyle.dateOffsetYMm,     gStyle.dateRotDeg);
                loadSubPosSvg("calThaban",   gStyle.thabanAlign,   gStyle.thabanOffsetXMm,   gStyle.thabanOffsetYMm,   gStyle.thabanRotDeg);
                loadSubPosSvg("calHoliday",  gStyle.holidayAlign,  gStyle.holidayOffsetXMm,  gStyle.holidayOffsetYMm,  gStyle.holidayRotDeg);

                if ((mpp > 1 || hasStartOffset) && !calendar.months.empty()) {
                    drawMultiMonthGridSvg(oss, x, y, w, h, calendar, startIdx, step, mpp, gCols, gRows, opts, obj->fill, gStyle);
                } else if (doc.productType == document::ProductType::Annual && obj->metadata.find("monthsPerPage") == obj->metadata.end() && calendar.months.size() >= 12) {
                    drawMultiMonthGridSvg(oss, x, y, w, h, calendar, 0, 1, 12, 3, 4, opts, obj->fill, gStyle);
                } else if (month) {
                    drawCalendarGridSvg(oss, x, y, w, h, *month, opts, obj->fill, gStyle);
                }
                break;
            }
            case document::ObjectKind::Legend: {
                std::string lStyle = parseMetaStr(*obj, "legendStyle");
                if (lStyle.empty() && obj->id == "cover-holidays") lStyle = "table";
                std::string hdrHex = (fillHex == "#FFFFFF" || fillHex == "#000000") ? "#1E3A8A" : fillHex;

                std::string ltFamRaw = parseMetaStr(*obj, "legTitleFont");
                std::string ltFam = ltFamRaw.empty() ? "Noto Sans, sans-serif" : (ltFamRaw + ", Noto Sans, sans-serif");
                double ltPt = parseMetaDouble(*obj, "legTitleSizePt", 0.0);
                std::string ltW = (parseMetaStr(*obj, "legTitleBold", "1") == "1") ? "700" : "400";
                std::string ltSt = (parseMetaStr(*obj, "legTitleItalic", "0") == "1") ? "italic" : "normal";
                std::string ltColRaw = parseMetaStr(*obj, "legTitleColor");

                std::string lbFamRaw = parseMetaStr(*obj, "legBodyFont");
                std::string lbFam = lbFamRaw.empty() ? "Noto Sans, sans-serif" : (lbFamRaw + ", Noto Sans, sans-serif");
                double lbPt = parseMetaDouble(*obj, "legBodySizePt", 0.0);
                std::string lbW = (parseMetaStr(*obj, "legBodyBold", "0") == "1") ? "700" : "400";
                std::string lbSt = (parseMetaStr(*obj, "legBodyItalic", "0") == "1") ? "italic" : "normal";
                std::string lbColRaw = parseMetaStr(*obj, "legBodyColor");

                if (lStyle == "inline") {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"#F8FAFC\" stroke=\"#CBD5E1\" stroke-width=\"0.2\" rx=\"0.6\"/>\n";
                    if (month) {
                        std::string strip;
                        for (const auto& cell : month->cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (!strip.empty()) strip += "  ";
                                strip += "■ " + std::to_string(cell.date.day) + " " + hEntry.nameEn;
                            }
                        }
                        if (strip.empty()) strip = "No public holidays this month";
                        double fsAuto = std::clamp(h * 0.34, 1.35, 2.2);
                        double fs = ptToMmOrAuto(lbPt, fsAuto);
                        if (lbPt <= 0.5) {
                            size_t glyphCnt = 0;
                            for (unsigned char ch : strip) if ((ch & 0xC0) != 0x80) ++glyphCnt;
                            if (glyphCnt > 0 && glyphCnt * fs * 0.56 > w - 4.0) {
                                fs = std::max(1.25, (w - 4.0) / (static_cast<double>(glyphCnt) * 0.56));
                            }
                        }
                        size_t maxChars = static_cast<size_t>(std::max(12.0, (w - 4.0) / (fs * 0.56)));
                        if (strip.size() > maxChars + 4) strip = strip.substr(0, maxChars) + "…";
                        oss << "    <text x=\"" << (x + 2.0) << "\" y=\"" << (y + h * 0.5 + fs * 0.35)
                            << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << fs
                            << "\" font-weight=\"" << (lbPt > 0.5 ? lbW : "600") << "\" font-style=\"" << lbSt
                            << "\" fill=\"" << xmlEscape(lbColRaw.empty() ? "#991B1B" : lbColRaw) << "\">" << xmlEscape(strip) << "</text>\n";
                    }
                } else if (lStyle == "advisory") {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"#FEFCE8\" stroke=\"" << hdrHex << "\" stroke-width=\"0.4\" rx=\"1.0\"/>\n";
                    double pillH = std::clamp(h * 0.14, 5.0, 9.0);
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << pillH
                        << "\" fill=\"" << hdrHex << "\" rx=\"0.8\"/>\n";
                    oss << "    <text x=\"" << (x + 3.0) << "\" y=\"" << (y + pillH * 0.68)
                        << "\" font-family=\"" << xmlEscape(ltFam) << "\" font-size=\"" << ptToMmOrAuto(ltPt, pillH * 0.48)
                        << "\" font-weight=\"" << ltW << "\" font-style=\"" << ltSt
                        << "\" fill=\"" << xmlEscape(ltColRaw.empty() ? "#FFFFFF" : ltColRaw) << "\">" << xmlEscape(obj->name) << "</text>\n";
                    auto lines = splitLines(obj->text);
                    double availH = std::max(4.0, h - pillH - 3.0);
                    double rowStep = std::clamp(availH / std::max<size_t>(1, lines.size() + 1), 2.8, 7.5);
                    double fs = ptToMmOrAuto(lbPt, std::clamp(rowStep * 0.46, 1.8, 4.2));
                    double stepY = std::max(rowStep, fs * 1.25);
                    double ly = y + pillH + stepY * 0.85;
                    for (const auto& ln : lines) {
                        if (ln.empty() || ly > y + h - 1.5) continue;
                        oss << "    <text x=\"" << (x + 3.0) << "\" y=\"" << ly
                            << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << fs
                            << "\" font-weight=\"" << lbW << "\" font-style=\"" << lbSt
                            << "\" fill=\"" << xmlEscape(lbColRaw.empty() ? "#1E293B" : lbColRaw) << "\">◆ " << xmlEscape(ln) << "</text>\n";
                        ly += stepY;
                    }
                } else if (lStyle == "multicolumn") {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"" << hdrHex << "\" rx=\"0.8\"/>\n";
                    double hdrH = std::clamp(h * 0.14, 4.5, 7.5);
                    oss << "    <text x=\"" << (x + 3.0) << "\" y=\"" << (y + hdrH * 0.72)
                        << "\" font-family=\"" << xmlEscape(ltFam) << "\" font-size=\"" << ptToMmOrAuto(ltPt, std::clamp(hdrH * 0.52, 2.2, 4.2))
                        << "\" font-weight=\"" << ltW << "\" font-style=\"" << ltSt
                        << "\" fill=\"" << xmlEscape(ltColRaw.empty() ? "#FFFFFF" : ltColRaw) << "\">" << xmlEscape(obj->name) << "</text>\n";
                    std::vector<std::string> entries;
                    for (const auto& m : calendar.months) {
                        for (const auto& cell : m.cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                std::string e = std::to_string(cell.date.day) + " " + monthNameFallback(m.month).substr(0, 3) + ": " + hEntry.nameEn;
                                if (e.size() > 30) e = e.substr(0, 29) + "…";
                                entries.push_back(e);
                            }
                        }
                    }
                    int cols = (w > 260.0) ? 4 : ((w > 150.0) ? 3 : 2);
                    double colW = (w - 6.0) / cols;
                    double bodyH = std::max(4.0, h - hdrH - 2.0);
                    int perCol = std::max(1, static_cast<int>((entries.size() + cols - 1) / cols));
                    double rowStep = std::clamp(bodyH / perCol, 2.1, 4.0);
                    double fs = ptToMmOrAuto(lbPt, std::clamp(rowStep * 0.62, 1.5, 2.7));
                    double stepY = std::max(rowStep, fs * 1.18);
                    for (size_t idx = 0; idx < entries.size(); ++idx) {
                        int c = static_cast<int>(idx) / perCol;
                        int r = static_cast<int>(idx) % perCol;
                        if (c >= cols) break;
                        double ey = y + hdrH + 2.0 + r * stepY + fs * 0.6;
                        if (ey > y + h - 1.0) continue;
                        oss << "    <text x=\"" << (x + 3.0 + c * colW) << "\" y=\"" << ey
                            << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << fs
                            << "\" font-weight=\"" << lbW << "\" font-style=\"" << lbSt
                            << "\" fill=\"" << xmlEscape(lbColRaw.empty() ? "#F8FAFC" : lbColRaw) << "\">" << xmlEscape(entries[idx]) << "</text>\n";
                    }
                } else if (lStyle == "table") {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"#F8FAFC\" stroke=\"#CBD5E1\" stroke-width=\"0.25\" rx=\"1\"/>\n";
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"6.0"
                        << "\" fill=\"" << hdrHex << "\" rx=\"0.8\"/>\n";
                    oss << "    <text x=\"" << (x + 3.0) << "\" y=\"" << (y + 4.1)
                        << "\" font-family=\"" << xmlEscape(ltFam) << "\" font-size=\"" << ptToMmOrAuto(ltPt, 2.9)
                        << "\" font-weight=\"" << ltW << "\" font-style=\"" << ltSt
                        << "\" fill=\"" << xmlEscape(ltColRaw.empty() ? "#FFFFFF" : ltColRaw) << "\">"
                        << "PUBLIC HOLIDAYS &amp; FESTIVALS</text>\n";
                    double ly = y + 9.2;
                    double colSl = x + 2.5;
                    double colName = x + 10.0;
                    double colDate = x + w * 0.64;
                    double colCat = x + w * 0.82;
                    oss << "    <text x=\"" << colSl << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.1\" font-weight=\"700\" fill=\"#334155\">#</text>\n";
                    oss << "    <text x=\"" << colName << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.1\" font-weight=\"700\" fill=\"#334155\">Holiday</text>\n";
                    oss << "    <text x=\"" << colDate << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.1\" font-weight=\"700\" fill=\"#334155\">Date</text>\n";
                    oss << "    <text x=\"" << colCat << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.1\" font-weight=\"700\" fill=\"#334155\">Type</text>\n";
                    oss << "    <line x1=\"" << (x + 1.5) << "\" y1=\"" << (ly + 1.0) << "\" x2=\"" << (x + w - 1.5) << "\" y2=\"" << (ly + 1.0) << "\" stroke=\"#94A3B8\" stroke-width=\"0.2\"/>\n";
                    ly += 3.8;
                    double bFs = ptToMmOrAuto(lbPt, 2.0);
                    double stepY = std::max(3.2, bFs * 1.45);
                    int sl = 1;
                    for (const auto& m : calendar.months) {
                        for (const auto& cell : m.cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (ly > y + h - 2.0) break;
                                if (sl % 2 == 0) {
                                    oss << "    <rect x=\"" << (x + 1.0) << "\" y=\"" << (ly - stepY * 0.72)
                                        << "\" width=\"" << (w - 2.0) << "\" height=\"" << stepY << "\" fill=\"#EEF2FF\"/>\n";
                                }
                                std::string hName = hEntry.nameEn;
                                if (hName.size() > 30) hName = hName.substr(0, 29) + "…";
                                std::string dStr = std::to_string(cell.date.day) + " " + monthNameFallback(m.month).substr(0, 3);
                                std::string cat = hEntry.category.empty() ? "Holiday" : hEntry.category;
                                if (cat.size() > 10) cat = cat.substr(0, 10);
                                oss << "    <text x=\"" << colSl << "\" y=\"" << ly << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << bFs << "\" fill=\"#475569\">" << sl << "</text>\n";
                                oss << "    <text x=\"" << colName << "\" y=\"" << ly << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << bFs << "\" font-weight=\"" << lbW << "\" font-style=\"" << lbSt << "\" fill=\"" << xmlEscape(lbColRaw.empty() ? "#0F172A" : lbColRaw) << "\">" << xmlEscape(hName) << "</text>\n";
                                oss << "    <text x=\"" << colDate << "\" y=\"" << ly << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << bFs << "\" fill=\"#B91C1C\">" << xmlEscape(dStr) << "</text>\n";
                                oss << "    <text x=\"" << colCat << "\" y=\"" << ly << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << (bFs * 0.95) << "\" fill=\"#475569\">" << xmlEscape(cat) << "</text>\n";
                                ly += stepY;
                                ++sl;
                            }
                        }
                    }
                } else {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"#F8FAFC\" stroke=\"#CBD5E1\" stroke-width=\"0.25\" rx=\"1\"/>\n";
                    double ltFs = ptToMmOrAuto(ltPt, 3.0);
                    oss << "    <text x=\"" << (x + 2.5) << "\" y=\"" << (y + ltFs * 1.45)
                        << "\" font-family=\"" << xmlEscape(ltFam) << "\" font-size=\"" << ltFs
                        << "\" font-weight=\"" << ltW << "\" font-style=\"" << ltSt
                        << "\" fill=\"" << xmlEscape(ltColRaw.empty() ? "#334155" : ltColRaw) << "\">HOLIDAYS &amp; EVENTS</text>\n";
                    if (month) {
                        double bFs = ptToMmOrAuto(lbPt, 2.4);
                        double stepY = std::max(3.8, bFs * 1.5);
                        double ly = y + ltFs * 1.45 + stepY * 1.05;
                        int shown = 0;
                        for (const auto& cell : month->cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (ly > y + h - 2.0 || shown >= 8) break;
                                std::string col = hEntry.color.empty() ? "#C00000" : hEntry.color;
                                oss << "    <circle cx=\"" << (x + 3.5) << "\" cy=\"" << (ly - bFs * 0.33)
                                    << "\" r=\"0.9\" fill=\"" << xmlEscape(col) << "\"/>\n";
                                size_t maxChars = static_cast<size_t>(std::max(18.0, (w - 8.0) / 1.45));
                                std::string lText = hEntry.nameEn;
                                if (lText.size() > maxChars) lText = lText.substr(0, maxChars - 1) + "…";
                                oss << "    <text x=\"" << (x + 6.0) << "\" y=\"" << ly
                                    << "\" font-family=\"" << xmlEscape(lbFam) << "\" font-size=\"" << bFs
                                    << "\" font-weight=\"" << lbW << "\" font-style=\"" << lbSt
                                    << "\" fill=\"" << xmlEscape(lbColRaw.empty() ? "#1E293B" : lbColRaw) << "\">"
                                    << cell.date.day << " — " << xmlEscape(lText) << "</text>\n";
                                ly += stepY;
                                ++shown;
                            }
                        }
                    }
                }
                break;
            }
            case document::ObjectKind::FinishingMark:
                if (opts.includeBindingMarks) {
                    oss << "    <circle cx=\"" << (x + w / 2.0) << "\" cy=\"" << (y + h / 2.0)
                        << "\" r=\"" << (std::min(w, h) / 2.0)
                        << "\" fill=\"none\" stroke=\"#94A3B8\" stroke-width=\"0.25\" stroke-dasharray=\"1,1\"/>\n";
                }
                break;
            default:
                break;
        }
        if (hasRot) {
            oss << "    </g>\n";
        }
    }
    oss << "  </g>\n";

    // Optional fold line indicator for desk tent calendars
    if (opts.includeFoldLines && doc.productType == document::ProductType::Desk) {
        oss << "  <line x1=\"" << ox << "\" y1=\"" << (oy + 12.0)
            << "\" x2=\"" << (ox + trimW) << "\" y2=\"" << (oy + 12.0)
            << "\" stroke=\"#0EA5E9\" stroke-width=\"0.25\" stroke-dasharray=\"2,2\"/>\n";
    }

    if (opts.includeCropMarks) {
        drawCropAndRegMarks(oss, ox, oy, trimW, trimH, bleed, margin,
                            opts.includeRegistrationMarks, opts.includeColorBar);
    }

    oss << "</svg>\n";
    return oss.str();
}

bool SvgExporter::exportPageToFile(
    const std::string& filePath,
    const document::Document& doc,
    size_t pageIndex,
    const calendar::CalendarModel& calendar,
    const SvgExportOptions& opts,
    std::string& errorOut
) {
    std::string svg = exportPage(doc, pageIndex, calendar, opts);
    if (svg.empty()) {
        errorOut = "Invalid page index for SVG export";
        return false;
    }
    std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        errorOut = "Failed to open output SVG path: " + filePath;
        return false;
    }
    ofs.write(svg.data(), static_cast<std::streamsize>(svg.size()));
    return ofs.good();
}

} // namespace omega::export_engine
