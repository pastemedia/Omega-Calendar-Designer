#include "export/svg_exporter.hpp"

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

void drawCalendarGridSvg(
    std::ostringstream& oss,
    double gx, double gy, double gw, double gh,
    const calendar::MonthGrid& month,
    const SvgExportOptions& opts,
    const document::Color& accentColor
) {
    std::string accentHex = SvgExporter::colorToCssHex(accentColor);
    double headerH = std::max(7.0, gh * 0.14);
    double dowH = std::max(opts.bilingualWeekdays ? 7.5 : 5.0, gh * (opts.bilingualWeekdays ? 0.12 : 0.09));
    double bodyY = gy + headerH + dowH;
    double bodyH = gh - headerH - dowH;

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
    oss << "    <rect x=\"" << gx << "\" y=\"" << gy << "\" width=\"" << gw << "\" height=\"" << headerH
        << "\" fill=\"" << accentHex << "\" rx=\"1.2\"/>\n";
    oss << "    <text x=\"" << (gx + 4.0) << "\" y=\"" << (gy + headerH * 0.68)
        << "\" font-family=\"Noto Sans, sans-serif\" font-size=\"" << (headerH * 0.56)
        << "\" font-weight=\"700\" fill=\"#FFFFFF\">" << xmlEscape(mLabel + " " + yrLabel) << "</text>\n";
    if (opts.bilingualWeekdays && month.month >= 1 && month.month <= 12) {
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
        oss << "    <text x=\"" << (gx + gw - 4.0) << "\" y=\"" << (gy + headerH * 0.68)
            << "\" text-anchor=\"end\" font-family=\""
            << (useMteiHeader ? "Noto Sans Meetei Mayek, Noto Sans, sans-serif"
                              : "Noto Sans Bengali, Noto Sans, sans-serif")
            << "\" font-size=\"" << (headerH * 0.36)
            << "\" fill=\"#FFFFFF\" opacity=\"0.92\">" << xmlEscape(secLabel) << "</text>\n";
    }

    // Weekday strip (bilingual: English + Manipuri Bengali/Meitei Mayek)
    double weekColW = opts.showIsoWeeks ? gw * 0.08 : 0.0;
    double cellW = (gw - weekColW) / 7.0;
    double cellH = bodyH / static_cast<double>(std::max(1, month.rows));
    int startDow = static_cast<int>(month.firstWeekday);

    static constexpr const char* kBengDow[7] = {
        "নোংমাইজিং", "নিংথৌকাবা", "লৈপাকপোকপা", "য়ুমশকৈশা", "শগোলশেল", "ইরাই", "থাংজ"
    };
    static constexpr const char* kMteiDow[7] = {
        "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "ꯅꯤꯡꯊꯧꯀꯥꯕ", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "ꯌꯨꯝꯁꯀꯩꯁ", "ꯁꯒꯣꯜꯁꯦꯜ", "ꯏꯔꯥꯏ", "ꯊꯥꯡꯖ"
    };

    oss << "    <rect x=\"" << gx << "\" y=\"" << (gy + headerH) << "\" width=\"" << gw
        << "\" height=\"" << dowH << "\" fill=\"#F1F5F9\"/>\n";
    if (opts.showIsoWeeks) {
        oss << "    <text x=\"" << (gx + weekColW / 2.0) << "\" y=\"" << (gy + headerH + dowH * 0.62)
            << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << (dowH * 0.34)
            << "\" font-weight=\"700\" fill=\"#64748B\">WK</text>\n";
    }
    for (int c = 0; c < 7; ++c) {
        int wd = (startDow + c) % 7;
        std::string wKey = "weekday." + std::to_string(wd) + ".short";
        std::string wLabel = opts.primaryDict.lookup(wKey, weekdayShortFallback(wd));
        bool isSun = (wd == 0);
        double cxMid = gx + weekColW + c * cellW + cellW / 2.0;
        if (opts.bilingualWeekdays) {
            oss << "    <text x=\"" << cxMid
                << "\" y=\"" << (gy + headerH + dowH * 0.44)
                << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << (dowH * 0.36)
                << "\" font-weight=\"700\" fill=\"" << (isSun ? "#C00000" : "#1E293B") << "\">"
                << xmlEscape(wLabel) << "</text>\n";
            bool useMtei = (opts.secondaryWeekdayLocale == localization::LocaleId::MniMtei);
            oss << "    <text x=\"" << cxMid
                << "\" y=\"" << (gy + headerH + dowH * 0.84)
                << "\" text-anchor=\"middle\" font-family=\""
                << (useMtei ? "Noto Sans Meetei Mayek, sans-serif" : "Noto Sans Bengali, sans-serif")
                << "\" font-size=\"" << std::min(dowH * 0.30, cellW * 0.145)
                << "\" fill=\"" << (isSun ? "#B91C1C" : "#334155") << "\">"
                << xmlEscape(useMtei ? kMteiDow[wd] : kBengDow[wd]) << "</text>\n";
        } else {
            oss << "    <text x=\"" << cxMid
                << "\" y=\"" << (gy + headerH + dowH * 0.68)
                << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << (dowH * 0.48)
                << "\" font-weight=\"700\" fill=\"" << (isSun ? "#C00000" : "#1E293B") << "\">"
                << xmlEscape(wLabel) << "</text>\n";
        }
    }

    // Cells
    for (int r = 0; r < month.rows; ++r) {
        if (opts.showIsoWeeks) {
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

    for (const auto& cell : month.cells) {
        double cx = gx + weekColW + cell.col * cellW;
        double cy = bodyY + cell.row * cellH;
        int wd = calendar::weekdaySundayZero(cell.date);
        bool isSun = (wd == 0);
        bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

        std::string bg = "#FFFFFF";
        if (cell.isContext) bg = "#F8FAFC";
        else if (hasHol) bg = "#FEF2F2";
        else if (isSun) bg = "#FFF7ED";

        oss << "    <rect x=\"" << cx << "\" y=\"" << cy << "\" width=\"" << cellW << "\" height=\"" << cellH
            << "\" fill=\"" << bg << "\" stroke=\"#CBD5E1\" stroke-width=\"0.2\"/>\n";

        std::string numStr = localization::formatInt(cell.date.day, opts.numeralScript);
        std::string numColor = cell.isContext ? "#94A3B8" : ((isSun || hasHol) ? "#B91C1C" : "#0F172A");
        double numSize = std::min(cellH * 0.42, cellW * 0.34);
        oss << "    <text x=\"" << (cx + cellW * 0.12) << "\" y=\"" << (cy + numSize * 1.15)
            << "\" font-family=\"sans-serif\" font-size=\"" << numSize
            << "\" font-weight=\"" << (cell.isContext ? "400" : "700")
            << "\" fill=\"" << numColor << "\">" << xmlEscape(numStr) << "</text>\n";

        if (opts.showThaban && !cell.thaban.empty() && !cell.isContext) {
            const auto& te = cell.thaban[0];
            std::string tLabel;
            if (opts.thabanScript == localization::LocaleId::MniMtei && !te.displayMtei.empty()) tLabel = te.displayMtei;
            else if (opts.thabanScript == localization::LocaleId::MniBeng && !te.displayBeng.empty()) tLabel = te.displayBeng;
            else tLabel = !te.rawLabel.empty() ? te.rawLabel : (!te.displayMtei.empty() ? te.displayMtei : te.displayBeng);

            double tSize = std::max(1.35, std::min(cellH * 0.125, cellW * 0.11));
            std::string tFont = (opts.thabanScript == localization::LocaleId::MniMtei)
                                    ? "Noto Sans Meetei Mayek, sans-serif"
                                    : (opts.thabanScript == localization::LocaleId::MniBeng
                                           ? "Noto Sans Bengali, sans-serif"
                                           : "sans-serif");
            std::string ty = hasHol ? std::to_string(cy + cellH - 3.6) : std::to_string(cy + cellH - 1.5);
            oss << "    <text x=\"" << (cx + cellW - 1.0) << "\" y=\"" << ty
                << "\" text-anchor=\"end\" font-family=\"" << tFont << "\" font-size=\"" << tSize
                << "\" fill=\"#475569\">" << xmlEscape(tLabel) << "</text>\n";
            if (!te.phase.empty()) {
                bool isFull = te.phase.find("Purnima") != std::string::npos || te.phase.find("Full") != std::string::npos;
                bool isNew = te.phase.find("Thashi") != std::string::npos || te.phase.find("New") != std::string::npos;
                bool isEkadashi = te.phase.find("Ekadashi") != std::string::npos;
                if (isFull || isNew) {
                    oss << "    <circle cx=\"" << (cx + cellW - 2.6) << "\" cy=\"" << (cy + 2.7)
                        << "\" r=\"1.35\" fill=\"" << (isNew ? "#0F172A" : "#FFFFFF")
                        << "\" stroke=\"#0F172A\" stroke-width=\"0.28\"/>\n";
                } else if (isEkadashi) {
                    double ex = cx + cellW - 3.2;
                    double ey = cy + 2.9;
                    oss << "    <path d=\"M " << (ex - 1.8) << " " << ey
                        << " Q " << ex << " " << (ey - 2.0) << " " << (ex + 1.8) << " " << ey
                        << " Q " << ex << " " << (ey - 0.6) << " " << (ex - 1.8) << " " << ey
                        << " Z\" fill=\"#0F766E\"/>\n";
                }
            }
        }
        if (hasHol) {
            std::string holTitle = !cell.holidays[0].nameEn.empty()
                                       ? cell.holidays[0].nameEn
                                       : (!cell.holidays[0].nameMniMtei.empty() ? cell.holidays[0].nameMniMtei : cell.holidays[0].nameHi);
            if (holTitle.size() > 16) holTitle = holTitle.substr(0, 15) + "…";
            std::string badgeCol = cell.holidays[0].color.empty() ? "#C00000" : cell.holidays[0].color;
            oss << "    <circle cx=\"" << (cx + cellW - 2.6) << "\" cy=\"" << (cy + 2.6)
                << "\" r=\"1.0\" fill=\"" << xmlEscape(badgeCol) << "\"/>\n";
            oss << "    <text x=\"" << (cx + cellW * 0.08) << "\" y=\"" << (cy + cellH - 1.4)
                << "\" font-family=\"sans-serif\" font-size=\"" << std::max(1.4, std::min(cellH * 0.13, cellW * 0.115))
                << "\" font-weight=\"600\" fill=\"" << xmlEscape(badgeCol) << "\">" << xmlEscape(holTitle) << "</text>\n";
        }
    }
}

void drawAnnual12MonthGridSvg(
    std::ostringstream& oss,
    double gx, double gy, double gw, double gh,
    const calendar::CalendarModel& calendar,
    const SvgExportOptions& opts,
    const document::Color& accentColor
) {
    int cols = 3;
    int rows = 4;
    double gap = 3.5;
    double cellW = (gw - gap * (cols - 1)) / cols;
    double cellH = (gh - gap * (rows - 1)) / rows;
    int count = static_cast<int>(std::min<size_t>(12, calendar.months.size()));
    for (int i = 0; i < count; ++i) {
        int r = i / cols;
        int c = i % cols;
        double mx = gx + c * (cellW + gap);
        double my = gy + r * (cellH + gap);
        SvgExportOptions miniOpts = opts;
        miniOpts.showIsoWeeks = false;
        miniOpts.showThaban = false;
        drawCalendarGridSvg(oss, mx, my, cellW, cellH, calendar.months[static_cast<size_t>(i)], miniOpts, accentColor);
    }
}

void drawStackedMonthsSvg(
    std::ostringstream& oss,
    double gx, double gy, double gw, double gh,
    const calendar::CalendarModel& calendar,
    int startMonthIdx,
    int monthCount,
    const SvgExportOptions& opts,
    const document::Color& accentColor
) {
    if (monthCount <= 0) return;
    int cols = 1;
    int rows = monthCount;
    if (monthCount == 6) {
        cols = (gw > gh) ? 3 : 2;
        rows = (gw > gh) ? 2 : 3;
    } else if (monthCount == 4 && gw > gh * 0.75) {
        cols = 2;
        rows = 2;
    } else if (monthCount == 2 && gw > gh * 1.1) {
        cols = 2;
        rows = 1;
    }
    double gap = 3.5;
    double cellW = (gw - gap * (cols - 1)) / cols;
    double cellH = (gh - gap * (rows - 1)) / rows;
    for (int i = 0; i < monthCount; ++i) {
        size_t idx = static_cast<size_t>(startMonthIdx + i);
        if (idx >= calendar.months.size()) break;
        int r = i / cols;
        int c = i % cols;
        double mx = gx + c * (cellW + gap);
        double my = gy + r * (cellH + gap);
        drawCalendarGridSvg(oss, mx, my, cellW, cellH, calendar.months[idx], opts, accentColor);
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
            case document::ObjectKind::Rect:
                oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                    << "\" fill=\"" << fillHex << "\" opacity=\"" << obj->opacity << "\"" << strokeAttr << "/>\n";
                break;
            case document::ObjectKind::Ellipse:
                oss << "    <ellipse cx=\"" << (x + w / 2.0) << "\" cy=\"" << (y + h / 2.0)
                    << "\" rx=\"" << (w / 2.0) << "\" ry=\"" << (h / 2.0)
                    << "\" fill=\"" << fillHex << "\" opacity=\"" << obj->opacity << "\"" << strokeAttr << "/>\n";
                break;
            case document::ObjectKind::Text:
            case document::ObjectKind::VariableText: {
                auto metaGet = [&](const std::string& k, const std::string& def) {
                    auto itM = obj->metadata.find(k);
                    return (itM != obj->metadata.end() && !itM->second.empty()) ? itM->second : def;
                };
                bool isBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name") ||
                              metaGet("fontBold", "0") == "1";
                bool isItalic = metaGet("fontItalic", "0") == "1";
                std::string alignStr = metaGet("textAlign", "left");
                std::string anchor = "start";
                double tx = x;
                if (alignStr == "center") { anchor = "middle"; tx = x + w * 0.5; }
                else if (alignStr == "right") { anchor = "end"; tx = x + w; }
                std::string fams = obj->fontFamily.empty()
                                       ? "Noto Sans, Noto Sans Meetei Mayek, Noto Sans Bengali, sans-serif"
                                       : (obj->fontFamily + ", Noto Sans Meetei Mayek, Noto Sans Bengali, sans-serif");
                double fontSizePt = 0.0;
                try { fontSizePt = std::stod(metaGet("fontSizePt", "0")); } catch (...) {}
                double fsize = (fontSizePt > 0.0)
                                   ? (fontSizePt * (25.4 / 72.0))
                                   : std::max(3.0, h * 0.58);
                oss << "    <text x=\"" << tx << "\" y=\"" << (y + fsize * 0.95)
                    << "\" text-anchor=\"" << anchor
                    << "\" font-family=\"" << xmlEscape(fams)
                    << "\" font-size=\"" << fsize
                    << "\" font-weight=\"" << (isBold ? "700" : "400")
                    << "\" font-style=\"" << (isItalic ? "italic" : "normal")
                    << "\" fill=\"" << fillHex << "\">"
                    << xmlEscape(obj->text) << "</text>\n";
                break;
            }
            case document::ObjectKind::Image: {
                std::string gMode = "none";
                if (auto it = obj->metadata.find("gradientMask"); it != obj->metadata.end()) gMode = it->second;
                double gStr = 1.0;
                if (auto it = obj->metadata.find("gradientStrength"); it != obj->metadata.end() && !it->second.empty()) {
                    try { gStr = std::clamp(std::stod(it->second), 0.0, 100.0) / 100.0; } catch (...) {}
                }
                bool embedded = false;
                if (!obj->assetPath.empty()) {
                    auto ait = doc.assets.find(obj->assetPath);
                    if (ait != doc.assets.end() && !ait->second.empty()) {
                        std::string mime = detectImageMime(ait->second, obj->assetPath);
                        std::string b64 = base64Encode(ait->second);
                        oss << "    <image x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                            << "\" href=\"data:" << mime << ";base64," << b64
                            << "\" preserveAspectRatio=\"xMidYMid slice\" opacity=\"" << obj->opacity << "\"/>\n";
                        embedded = true;
                    }
                }
                if (!embedded) {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                        << "\" fill=\"#E2E8F0\" opacity=\"" << obj->opacity
                        << "\" stroke=\"#94A3B8\" stroke-width=\"0.3\" stroke-dasharray=\"2,2\"/>\n";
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
                        << "\" fill=\"url(#" << gid << ")\"/>\n";
                }
                if (!embedded) {
                    oss << "    <text x=\"" << (x + w / 2.0) << "\" y=\"" << (y + h / 2.0)
                        << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"" << std::min(7.0, h * 0.08)
                        << "\" fill=\"#64748B\">" << xmlEscape(obj->name.empty() ? "Image Placeholder" : obj->name) << "</text>\n";
                }
                break;
            }
            case document::ObjectKind::CalendarGrid: {
                int mpp = 1;
                if (auto mpIt = obj->metadata.find("monthsPerPage"); mpIt != obj->metadata.end() && !mpIt->second.empty()) {
                    try { mpp = std::stoi(mpIt->second); } catch (...) { mpp = 1; }
                }
                if ((doc.productType == document::ProductType::Annual || mpp == 12) && calendar.months.size() >= 12) {
                    drawAnnual12MonthGridSvg(oss, x, y, w, h, calendar, opts, obj->fill);
                } else if (mpp > 1 && mpp <= 6 && !calendar.months.empty()) {
                    int sheetIdx = static_cast<int>(pageIndex);
                    if (auto siIt = obj->metadata.find("sheetIndex"); siIt != obj->metadata.end() && !siIt->second.empty()) {
                        try { sheetIdx = std::stoi(siIt->second); } catch (...) { sheetIdx = static_cast<int>(pageIndex); }
                    }
                    drawStackedMonthsSvg(oss, x, y, w, h, calendar, sheetIdx * mpp, mpp, opts, obj->fill);
                } else if (month) {
                    drawCalendarGridSvg(oss, x, y, w, h, *month, opts, obj->fill);
                }
                break;
            }
            case document::ObjectKind::Legend: {
                oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"" << h
                    << "\" fill=\"#F8FAFC\" stroke=\"#CBD5E1\" stroke-width=\"0.25\" rx=\"1\"/>\n";
                if (obj->id == "cover-holidays") {
                    oss << "    <rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << w << "\" height=\"6.0"
                        << "\" fill=\"#1E3A8A\" rx=\"0.8\"/>\n";
                    oss << "    <text x=\"" << (x + 3.0) << "\" y=\"" << (y + 4.1)
                        << "\" font-family=\"sans-serif\" font-size=\"2.9\" font-weight=\"700\" fill=\"#FFFFFF\">"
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
                    int sl = 1;
                    for (const auto& m : calendar.months) {
                        for (const auto& cell : m.cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (ly > y + h - 2.0) break;
                                if (sl % 2 == 0) {
                                    oss << "    <rect x=\"" << (x + 1.0) << "\" y=\"" << (ly - 2.3)
                                        << "\" width=\"" << (w - 2.0) << "\" height=\"3.2\" fill=\"#EEF2FF\"/>\n";
                                }
                                std::string hName = hEntry.nameEn;
                                if (hName.size() > 30) hName = hName.substr(0, 29) + "…";
                                std::string dStr = std::to_string(cell.date.day) + " " + monthNameFallback(m.month).substr(0, 3);
                                std::string cat = hEntry.category.empty() ? "Holiday" : hEntry.category;
                                if (cat.size() > 10) cat = cat.substr(0, 10);
                                oss << "    <text x=\"" << colSl << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.0\" fill=\"#475569\">" << sl << "</text>\n";
                                oss << "    <text x=\"" << colName << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.0\" fill=\"#0F172A\">" << xmlEscape(hName) << "</text>\n";
                                oss << "    <text x=\"" << colDate << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"2.0\" fill=\"#B91C1C\">" << xmlEscape(dStr) << "</text>\n";
                                oss << "    <text x=\"" << colCat << "\" y=\"" << ly << "\" font-family=\"sans-serif\" font-size=\"1.9\" fill=\"#475569\">" << xmlEscape(cat) << "</text>\n";
                                ly += 3.2;
                                ++sl;
                            }
                        }
                    }
                } else {
                    oss << "    <text x=\"" << (x + 2.5) << "\" y=\"" << (y + 4.5)
                        << "\" font-family=\"sans-serif\" font-size=\"3.0\" font-weight=\"700\" fill=\"#334155\">HOLIDAYS &amp; EVENTS</text>\n";
                    if (month) {
                        double ly = y + 8.5;
                        int shown = 0;
                        for (const auto& cell : month->cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (ly > y + h - 2.0 || shown >= 8) break;
                                std::string col = hEntry.color.empty() ? "#C00000" : hEntry.color;
                                oss << "    <circle cx=\"" << (x + 3.5) << "\" cy=\"" << (ly - 0.8)
                                    << "\" r=\"0.9\" fill=\"" << xmlEscape(col) << "\"/>\n";
                                size_t maxChars = static_cast<size_t>(std::max(18.0, (w - 8.0) / 1.45));
                                std::string lText = hEntry.nameEn;
                                if (lText.size() > maxChars) lText = lText.substr(0, maxChars - 1) + "…";
                                oss << "    <text x=\"" << (x + 6.0) << "\" y=\"" << ly
                                    << "\" font-family=\"sans-serif\" font-size=\"2.4\" fill=\"#1E293B\">"
                                    << cell.date.day << " — " << xmlEscape(lText) << "</text>\n";
                                ly += 3.8;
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
