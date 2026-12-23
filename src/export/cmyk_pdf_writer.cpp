#include "export/cmyk_pdf_writer.hpp"

#include "core/json.hpp"
#include "core/sha256.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <zlib.h>

namespace omega::export_engine {
namespace {

constexpr double kPtPerMm = 72.0 / 25.4;

inline double mmToPt(double mm) { return mm * kPtPerMm; }

std::string pdfEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '(' || c == ')' || c == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        } else if (c >= 32 && c <= 126) {
            out.push_back(static_cast<char>(c));
        } else if (c == '\n' || c == '\r' || c == '\t') {
            out.push_back(' ');
        }
    }
    return out;
}

std::string monthNameEn(int m) {
    static constexpr const char* kNames[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    if (m >= 1 && m <= 12) return kNames[m - 1];
    return "Month";
}

std::string weekdayShortEn(int wdSun0) {
    static constexpr const char* kNames[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    return kNames[wdSun0 % 7];
}

// Parse JPEG SOF0/SOF1/SOF2 dimensions and component count without external decoder.
bool tryParseJpeg(const std::string& bytes, int& widthOut, int& heightOut, int& compOut) {
    if (bytes.size() < 4) return false;
    const auto* d = reinterpret_cast<const uint8_t*>(bytes.data());
    if (d[0] != 0xFF || d[1] != 0xD8) return false;
    size_t i = 2;
    while (i + 3 < bytes.size()) {
        if (d[i] != 0xFF) { ++i; continue; }
        while (i < bytes.size() && d[i] == 0xFF) ++i;
        if (i >= bytes.size()) break;
        uint8_t marker = d[i++];
        if (marker == 0xD8 || marker == 0xD9 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            continue;
        }
        if (i + 1 >= bytes.size()) break;
        uint16_t segLen = static_cast<uint16_t>((d[i] << 8) | d[i + 1]);
        if (segLen < 2 || i + segLen > bytes.size()) break;
        if ((marker == 0xC0 || marker == 0xC1 || marker == 0xC2) && segLen >= 8) {
            heightOut = static_cast<int>((d[i + 3] << 8) | d[i + 4]);
            widthOut = static_cast<int>((d[i + 5] << 8) | d[i + 6]);
            compOut = static_cast<int>(d[i + 7]);
            return widthOut > 0 && heightOut > 0 && (compOut == 1 || compOut == 3 || compOut == 4);
        }
        i += segLen;
    }
    return false;
}

std::string zlibDeflate(const std::string& input) {
    uLongf destLen = compressBound(static_cast<uLong>(input.size()));
    std::string out(destLen, '\0');
    if (compress2(reinterpret_cast<Bytef*>(out.data()), &destLen,
                  reinterpret_cast<const Bytef*>(input.data()),
                  static_cast<uLong>(input.size()), Z_DEFAULT_COMPRESSION) != Z_OK) {
        return "";
    }
    out.resize(destLen);
    return out;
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

void setFillCmyk(std::ostringstream& s, double c, double m, double y, double k) {
    s << std::clamp(c, 0.0, 1.0) << ' ' << std::clamp(m, 0.0, 1.0) << ' '
      << std::clamp(y, 0.0, 1.0) << ' ' << std::clamp(k, 0.0, 1.0) << " k\n";
}

void setStrokeCmyk(std::ostringstream& s, double c, double m, double y, double k) {
    s << std::clamp(c, 0.0, 1.0) << ' ' << std::clamp(m, 0.0, 1.0) << ' '
      << std::clamp(y, 0.0, 1.0) << ' ' << std::clamp(k, 0.0, 1.0) << " K\n";
}

void drawText(std::ostringstream& s, const char* fontName, double sizePt, double xPt, double yPt,
              std::string_view text) {
    s << "BT /" << fontName << ' ' << sizePt << " Tf 1 0 0 1 " << xPt << ' ' << yPt << " Tm ("
      << pdfEscape(text) << ") Tj ET\n";
}

void drawCircle(std::ostringstream& s, double cx, double cy, double r, bool fill, bool stroke) {
    constexpr double kKappa = 0.5522847498;
    double d = r * kKappa;
    s << (cx + r) << ' ' << cy << " m\n"
      << (cx + r) << ' ' << (cy + d) << ' ' << (cx + d) << ' ' << (cy + r) << ' ' << cx << ' ' << (cy + r) << " c\n"
      << (cx - d) << ' ' << (cy + r) << ' ' << (cx - r) << ' ' << (cy + d) << ' ' << (cx - r) << ' ' << cy << " c\n"
      << (cx - r) << ' ' << (cy - d) << ' ' << (cx - d) << ' ' << (cy - r) << ' ' << cx << ' ' << (cy - r) << " c\n"
      << (cx + d) << ' ' << (cy - r) << ' ' << (cx + r) << ' ' << (cy - d) << ' ' << (cx + r) << ' ' << cy << " c\n";
    if (fill && stroke) s << "B\n";
    else if (fill) s << "f\n";
    else if (stroke) s << "S\n";
}

void drawEllipse(std::ostringstream& s, double cx, double cy, double rx, double ry, bool fill, bool stroke) {
    constexpr double kKappa = 0.5522847498;
    double dx = rx * kKappa;
    double dy = ry * kKappa;
    s << (cx + rx) << ' ' << cy << " m\n"
      << (cx + rx) << ' ' << (cy + dy) << ' ' << (cx + dx) << ' ' << (cy + ry) << ' ' << cx << ' ' << (cy + ry) << " c\n"
      << (cx - dx) << ' ' << (cy + ry) << ' ' << (cx - rx) << ' ' << (cy + dy) << ' ' << (cx - rx) << ' ' << cy << " c\n"
      << (cx - rx) << ' ' << (cy - dy) << ' ' << (cx - dx) << ' ' << (cy - ry) << ' ' << cx << ' ' << (cy - ry) << " c\n"
      << (cx + dx) << ' ' << (cy - ry) << ' ' << (cx + rx) << ' ' << (cy - dy) << ' ' << (cx + rx) << ' ' << cy << " c\n";
    if (fill && stroke) s << "B\n";
    else if (fill) s << "f\n";
    else if (stroke) s << "S\n";
}

void drawEkadashiCrescent(std::ostringstream& s, double cx, double cy, double wPt) {
    // Stylized upward crescent matching SVG & Canvas Ekadashi indicator (teal CMYK)
    setFillCmyk(s, 0.87, 0.15, 0.52, 0.35);
    double hPt = wPt * 0.58;
    s << (cx - wPt) << ' ' << cy << " m\n"
      << (cx - wPt * 0.35) << ' ' << (cy + hPt * 1.45) << ' '
      << (cx + wPt * 0.35) << ' ' << (cy + hPt * 1.45) << ' '
      << (cx + wPt) << ' ' << cy << " c\n"
      << (cx + wPt * 0.35) << ' ' << (cy + hPt * 0.42) << ' '
      << (cx - wPt * 0.35) << ' ' << (cy + hPt * 0.42) << ' '
      << (cx - wPt) << ' ' << cy << " c\nf\n";
}

struct Coord {
    double trimX0;
    double trimY1;
    double x(double mm) const { return trimX0 + mmToPt(mm); }
    double yTop(double mm) const { return trimY1 - mmToPt(mm); }
    double yRect(double topMm, double hMm) const { return trimY1 - mmToPt(topMm + hMm); }
};

void drawCalendarGridPdf(std::ostringstream& s, const Coord& co,
                         double gx, double gy, double gw, double gh,
                         const calendar::MonthGrid& month,
                         const CmykPdfOptions& opts,
                         const CmykTuple& accent) {
    double headerH = std::max(7.0, gh * 0.14);
    double dowH = std::max(5.5, gh * 0.10);
    double bodyY = gy + headerH + dowH;
    double bodyH = gh - headerH - dowH;

    // Header band
    setFillCmyk(s, accent.c, accent.m, accent.y, accent.k);
    s << co.x(gx) << ' ' << co.yRect(gy, headerH) << ' ' << mmToPt(gw) << ' ' << mmToPt(headerH) << " re f\n";
    setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
    std::string mLabel = opts.primaryDict.lookup("month." + std::to_string(month.month), monthNameEn(month.month));
    double hdrPt = std::max(6.0, mmToPt(headerH * 0.50));
    drawText(s, "F2", hdrPt, co.x(gx + 3.5), co.yTop(gy + headerH * 0.68), mLabel + " " + std::to_string(month.year));

    // Weekday strip
    double cellW = gw / 7.0;
    double cellH = bodyH / static_cast<double>(std::max(1, month.rows));
    setFillCmyk(s, 0.04, 0.02, 0.0, 0.03);
    s << co.x(gx) << ' ' << co.yRect(gy + headerH, dowH) << ' ' << mmToPt(gw) << ' ' << mmToPt(dowH) << " re f\n";
    int startDow = static_cast<int>(month.firstWeekday);
    double dowPt = std::max(4.0, mmToPt(dowH * 0.44));
    for (int c = 0; c < 7; ++c) {
        int wd = (startDow + c) % 7;
        std::string wLabel = opts.primaryDict.lookup("weekday." + std::to_string(wd) + ".short", weekdayShortEn(wd));
        if (wd == 0) setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
        else setFillCmyk(s, 0.25, 0.15, 0.0, 0.78);
        drawText(s, "F2", dowPt, co.x(gx + c * cellW + cellW * 0.22), co.yTop(gy + headerH + dowH * 0.68), wLabel);
    }

    // Cells
    setStrokeCmyk(s, 0.08, 0.04, 0.0, 0.18);
    s << "0.4 w\n";
    for (const auto& cell : month.cells) {
        double cx = gx + cell.col * cellW;
        double cy = bodyY + cell.row * cellH;
        int wd = calendar::weekdaySundayZero(cell.date);
        bool isSun = (wd == 0);
        bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

        if (cell.isContext) setFillCmyk(s, 0.02, 0.01, 0.0, 0.02);
        else if (hasHol) setFillCmyk(s, 0.0, 0.07, 0.05, 0.0);
        else if (isSun) setFillCmyk(s, 0.0, 0.04, 0.07, 0.0);
        else setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
        s << co.x(cx) << ' ' << co.yRect(cy, cellH) << ' ' << mmToPt(cellW) << ' ' << mmToPt(cellH) << " re B\n";

        if (cell.isContext) setFillCmyk(s, 0.0, 0.0, 0.0, 0.35);
        else if (isSun || hasHol) setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
        else setFillCmyk(s, 0.0, 0.0, 0.0, 0.95);

        double numPt = std::max(4.5, std::min(mmToPt(cellH * 0.38), mmToPt(cellW * 0.32)));
        drawText(s, cell.isContext ? "F1" : "F2", numPt,
                 co.x(cx + cellW * 0.12), co.yTop(cy + cellH * 0.44),
                 std::to_string(cell.date.day));

        if (opts.showThaban && !cell.isContext && !cell.thaban.empty() && !cell.thaban[0].phase.empty()) {
            const auto& phase = cell.thaban[0].phase;
            bool isFull = phase.find("Purnima") != std::string::npos || phase.find("Full") != std::string::npos;
            bool isNew = phase.find("Thashi") != std::string::npos || phase.find("New") != std::string::npos;
            bool isEkadashi = phase.find("Ekadashi") != std::string::npos;
            if (isFull || isNew) {
                setStrokeCmyk(s, 0.0, 0.0, 0.0, 0.95);
                if (isNew) setFillCmyk(s, 0.0, 0.0, 0.0, 0.95);
                else setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
                s << "0.5 w\n";
                drawCircle(s, co.x(cx + cellW - 2.6), co.yTop(cy + 2.6), mmToPt(1.2), true, true);
            } else if (isEkadashi) {
                drawEkadashiCrescent(s, co.x(cx + cellW - 3.0), co.yTop(cy + 3.0), mmToPt(1.6));
            }
        }
        if (hasHol) {
            setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
            std::string hName = cell.holidays[0].nameEn;
            if (hName.size() > 15) hName = hName.substr(0, 14) + ".";
            double hPt = std::max(3.2, std::min(mmToPt(cellH * 0.13), mmToPt(cellW * 0.11)));
            drawText(s, "F1", hPt, co.x(cx + cellW * 0.08), co.yTop(cy + cellH - 1.5), hName);
        }
    }
}

void drawLegendPdf(std::ostringstream& s, const Coord& co,
                   double x, double y, double w, double h,
                   bool isCoverTable,
                   const calendar::CalendarModel& calendar,
                   const calendar::MonthGrid* month) {
    setFillCmyk(s, 0.03, 0.01, 0.0, 0.02);
    setStrokeCmyk(s, 0.10, 0.05, 0.0, 0.16);
    s << "0.5 w\n" << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";

    if (isCoverTable) {
        setFillCmyk(s, 0.88, 0.65, 0.0, 0.25);
        s << co.x(x) << ' ' << co.yRect(y, 6.0) << ' ' << mmToPt(w) << ' ' << mmToPt(6.0) << " re f\n";
        setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
        drawText(s, "F2", mmToPt(2.8), co.x(x + 3.0), co.yTop(y + 4.1), "PUBLIC HOLIDAYS & FESTIVALS");

        double ly = y + 9.2;
        setFillCmyk(s, 0.20, 0.12, 0.0, 0.72);
        drawText(s, "F2", mmToPt(2.0), co.x(x + 2.5), co.yTop(ly), "#");
        drawText(s, "F2", mmToPt(2.0), co.x(x + 10.0), co.yTop(ly), "Holiday");
        drawText(s, "F2", mmToPt(2.0), co.x(x + w * 0.64), co.yTop(ly), "Date");
        drawText(s, "F2", mmToPt(2.0), co.x(x + w * 0.82), co.yTop(ly), "Type");
        ly += 3.8;
        int sl = 1;
        for (const auto& m : calendar.months) {
            for (const auto& cell : m.cells) {
                if (cell.isContext || cell.holidays.empty()) continue;
                for (const auto& hEntry : cell.holidays) {
                    if (ly > y + h - 2.0) break;
                    if (sl % 2 == 0) {
                        setFillCmyk(s, 0.06, 0.04, 0.0, 0.0);
                        s << co.x(x + 1.0) << ' ' << co.yRect(ly - 2.3, 3.2) << ' ' << mmToPt(w - 2.0) << ' ' << mmToPt(3.2) << " re f\n";
                    }
                    std::string hn = hEntry.nameEn;
                    if (hn.size() > 30) hn = hn.substr(0, 29) + ".";
                    std::string ds = std::to_string(cell.date.day) + " " + monthNameEn(m.month).substr(0, 3);
                    std::string cat = hEntry.category.empty() ? "Holiday" : hEntry.category;
                    if (cat.size() > 10) cat = cat.substr(0, 10);
                    setFillCmyk(s, 0.0, 0.0, 0.0, 0.85);
                    drawText(s, "F1", mmToPt(1.9), co.x(x + 2.5), co.yTop(ly), std::to_string(sl));
                    drawText(s, "F1", mmToPt(1.9), co.x(x + 10.0), co.yTop(ly), hn);
                    setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
                    drawText(s, "F2", mmToPt(1.9), co.x(x + w * 0.64), co.yTop(ly), ds);
                    setFillCmyk(s, 0.0, 0.0, 0.0, 0.65);
                    drawText(s, "F1", mmToPt(1.8), co.x(x + w * 0.82), co.yTop(ly), cat);
                    ly += 3.2;
                    ++sl;
                }
            }
        }
    } else {
        setFillCmyk(s, 0.20, 0.12, 0.0, 0.72);
        drawText(s, "F2", mmToPt(2.8), co.x(x + 2.5), co.yTop(y + 4.4), "HOLIDAYS & EVENTS");
        if (!month) return;
        double ly = y + 8.4;
        int shown = 0;
        for (const auto& cell : month->cells) {
            if (cell.isContext || cell.holidays.empty()) continue;
            for (const auto& hEntry : cell.holidays) {
                if (ly > y + h - 2.0 || shown >= 8) break;
                setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
                drawCircle(s, co.x(x + 3.5), co.yTop(ly - 0.8), mmToPt(0.8), true, false);
                setFillCmyk(s, 0.0, 0.0, 0.0, 0.88);
                std::string label = std::to_string(cell.date.day) + " - " + hEntry.nameEn;
                if (label.size() > 36) label = label.substr(0, 35) + ".";
                drawText(s, "F1", mmToPt(2.2), co.x(x + 5.8), co.yTop(ly), label);
                ly += 3.7;
                ++shown;
            }
        }
    }
}

void drawMarks(std::ostringstream& s, const CmykPageBoxesPt& b, double bleedPt,
               bool crop, bool reg, bool colorBar) {
    setStrokeCmyk(s, 1.0, 1.0, 1.0, 1.0);
    setFillCmyk(s, 1.0, 1.0, 1.0, 1.0);
    s << "0.5 w\n";
    double len = mmToPt(6.0);
    double gap = bleedPt + mmToPt(1.5);

    if (crop) {
        auto line = [&](double x1, double y1, double x2, double y2) {
            s << x1 << ' ' << y1 << " m " << x2 << ' ' << y2 << " l S\n";
        };
        line(b.trimX0 - gap - len, b.trimY0, b.trimX0 - gap, b.trimY0);
        line(b.trimX0, b.trimY0 - gap - len, b.trimX0, b.trimY0 - gap);
        line(b.trimX1 + gap, b.trimY0, b.trimX1 + gap + len, b.trimY0);
        line(b.trimX1, b.trimY0 - gap - len, b.trimX1, b.trimY0 - gap);
        line(b.trimX0 - gap - len, b.trimY1, b.trimX0 - gap, b.trimY1);
        line(b.trimX0, b.trimY1 + gap, b.trimX0, b.trimY1 + gap + len);
        line(b.trimX1 + gap, b.trimY1, b.trimX1 + gap + len, b.trimY1);
        line(b.trimX1, b.trimY1 + gap, b.trimX1, b.trimY1 + gap + len);
    }

    if (reg) {
        auto target = [&](double cx, double cy) {
            double r = mmToPt(2.0);
            double arm = mmToPt(3.4);
            drawCircle(s, cx, cy, r, false, true);
            s << (cx - arm) << ' ' << cy << " m " << (cx + arm) << ' ' << cy << " l S\n";
            s << cx << ' ' << (cy - arm) << " m " << cx << ' ' << (cy + arm) << " l S\n";
        };
        double mx = (b.trimX0 + b.trimX1) * 0.5;
        double my = (b.trimY0 + b.trimY1) * 0.5;
        double off = bleedPt + mmToPt(5.0);
        target(mx, b.trimY1 + off);
        target(mx, b.trimY0 - off);
        target(b.trimX0 - off, my);
        target(b.trimX1 + off, my);
    }

    if (colorBar) {
        static constexpr double kSwatches[8][4] = {
            {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1},
            {1,1,0,0}, {0,1,1,0}, {1,0,1,0}, {0,0,0,0.5}
        };
        double bw = mmToPt(6.0);
        double bh = mmToPt(3.2);
        double sx = b.trimX0 + mmToPt(12.0);
        double sy = b.trimY1 + bleedPt + mmToPt(3.2);
        setStrokeCmyk(s, 0.0, 0.0, 0.0, 0.8);
        s << "0.3 w\n";
        for (int i = 0; i < 8; ++i) {
            setFillCmyk(s, kSwatches[i][0], kSwatches[i][1], kSwatches[i][2], kSwatches[i][3]);
            s << (sx + i * bw) << ' ' << sy << ' ' << bw << ' ' << bh << " re B\n";
        }
    }
}

} // namespace

CmykTuple CmykPdfWriter::toCmyk(const document::Color& col) {
    if (col.space == document::ColorSpace::CMYK) {
        return {std::clamp(col.c, 0.0, 1.0), std::clamp(col.m, 0.0, 1.0),
                std::clamp(col.y, 0.0, 1.0), std::clamp(col.k, 0.0, 1.0)};
    }
    double r = std::clamp(col.r / 255.0, 0.0, 1.0);
    double g = std::clamp(col.g / 255.0, 0.0, 1.0);
    double b = std::clamp(col.b / 255.0, 0.0, 1.0);
    double k = 1.0 - std::max({r, g, b});
    if (k >= 0.9999) return {0.0, 0.0, 0.0, 1.0};
    return {(1.0 - r - k) / (1.0 - k), (1.0 - g - k) / (1.0 - k), (1.0 - b - k) / (1.0 - k), k};
}

std::string CmykPrepressReport::toJson() const {
    core::JsonValue root(core::JsonValue::Object{});
    root["ok"] = ok;
    root["pageCount"] = pageCount;
    root["embeddedImageCount"] = embeddedImageCount;
    root["colorSpace"] = std::string("DeviceCMYK");
    root["usesDeviceCmyk"] = usesDeviceCmyk;
    root["hasMediaBox"] = hasMediaBox;
    root["hasBleedBox"] = hasBleedBox;
    root["hasTrimBox"] = hasTrimBox;
    root["hasRegistrationMarks"] = hasRegistrationMarks;
    root["hasColorBar"] = hasColorBar;
    root["outputPath"] = outputPath;
    root["sha256"] = sha256;
    if (!error.empty()) root["error"] = error;

    core::JsonValue::Array boxes;
    for (const auto& b : pageBoxes) {
        core::JsonValue item(core::JsonValue::Object{});
        item["mediaWidthPt"] = b.mediaW;
        item["mediaHeightPt"] = b.mediaH;
        item["trimWidthMm"] = (b.trimX1 - b.trimX0) / kPtPerMm;
        item["trimHeightMm"] = (b.trimY1 - b.trimY0) / kPtPerMm;
        item["bleedWidthMm"] = (b.bleedX1 - b.bleedX0) / kPtPerMm;
        item["bleedHeightMm"] = (b.bleedY1 - b.bleedY0) / kPtPerMm;
        boxes.push_back(std::move(item));
    }
    root["pages"] = std::move(boxes);
    return root.dump(true);
}

std::string CmykPdfWriter::exportDocumentBytes(
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const CmykPdfOptions& opts,
    CmykPrepressReport& reportOut
) {
    reportOut = CmykPrepressReport{};
    if (doc.pages.empty()) {
        reportOut.error = "Document has no pages to export.";
        return "";
    }

    // 1: Catalog, 2: Pages, 3: F1 Helvetica, 4: F2 Helvetica-Bold, 5: F3 Helvetica-Oblique, 6: F4 Helvetica-BoldOblique
    std::vector<std::string> objects;
    objects.resize(6);

    // Cache embedded image XObject IDs by assetPath so repeated logos are stored only once.
    std::map<std::string, int> embeddedXObjIds;
    auto ensureImageXObject = [&](const std::string& assetPath) -> int {
        if (assetPath.empty()) return 0;
        if (auto it = embeddedXObjIds.find(assetPath); it != embeddedXObjIds.end()) return it->second;

        // 1. Pre-decoded raster image (from Qt/caller)
        if (auto ri = opts.rasterImages.find(assetPath); ri != opts.rasterImages.end()) {
            const auto& img = ri->second;
            size_t expected = static_cast<size_t>(std::max(0, img.width)) *
                              static_cast<size_t>(std::max(0, img.height)) *
                              static_cast<size_t>(std::max(0, img.components));
            if (img.width > 0 && img.height > 0 && (img.components == 3 || img.components == 4) &&
                img.rawPixels.size() == expected) {
                std::string compressed = zlibDeflate(img.rawPixels);
                if (!compressed.empty()) {
                    const char* csName = (img.components == 4) ? "DeviceCMYK" : "DeviceRGB";
                    std::ostringstream xobj;
                    xobj << "<< /Type /XObject /Subtype /Image /Width " << img.width
                         << " /Height " << img.height
                         << " /ColorSpace /" << csName
                         << " /BitsPerComponent 8 /Filter /FlateDecode /Length " << compressed.size()
                         << " >>\nstream\n" << compressed << "\nendstream";
                    int id = static_cast<int>(objects.size()) + 1;
                    objects.push_back(xobj.str());
                    embeddedXObjIds[assetPath] = id;
                    ++reportOut.embeddedImageCount;
                    return id;
                }
            }
        }

        // 2. Native JPEG pass-through from doc.assets
        if (auto ai = doc.assets.find(assetPath); ai != doc.assets.end()) {
            int jw = 0, jh = 0, jcomp = 0;
            if (tryParseJpeg(ai->second, jw, jh, jcomp)) {
                const char* csName = (jcomp == 4) ? "DeviceCMYK" : (jcomp == 1 ? "DeviceGray" : "DeviceRGB");
                std::ostringstream xobj;
                xobj << "<< /Type /XObject /Subtype /Image /Width " << jw
                     << " /Height " << jh
                     << " /ColorSpace /" << csName
                     << " /BitsPerComponent 8 /Filter /DCTDecode /Length " << ai->second.size()
                     << " >>\nstream\n" << ai->second << "\nendstream";
                int id = static_cast<int>(objects.size()) + 1;
                objects.push_back(xobj.str());
                embeddedXObjIds[assetPath] = id;
                ++reportOut.embeddedImageCount;
                return id;
            }
        }
        return 0;
    };

    std::vector<int> pageObjIds;
    pageObjIds.reserve(doc.pages.size());

    for (size_t pi = 0; pi < doc.pages.size(); ++pi) {
        const auto& page = doc.pages[pi];
        double trimWMm = document::umToMm(page.boxes.trimBox.w);
        double trimHMm = document::umToMm(page.boxes.trimBox.h);
        double bleedMm = opts.includeBleed ? document::umToMm(page.boxes.bleedUm) : 0.0;
        double marginMm = (opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar)
                              ? (bleedMm + 12.0)
                              : bleedMm;

        double trimW = mmToPt(trimWMm);
        double trimH = mmToPt(trimHMm);
        double bleedPt = mmToPt(bleedMm);
        double marginPt = mmToPt(marginMm);

        CmykPageBoxesPt boxes;
        boxes.mediaW = trimW + 2.0 * marginPt;
        boxes.mediaH = trimH + 2.0 * marginPt;
        boxes.trimX0 = marginPt;
        boxes.trimY0 = marginPt;
        boxes.trimX1 = marginPt + trimW;
        boxes.trimY1 = marginPt + trimH;
        boxes.bleedX0 = marginPt - bleedPt;
        boxes.bleedY0 = marginPt - bleedPt;
        boxes.bleedX1 = marginPt + trimW + bleedPt;
        boxes.bleedY1 = marginPt + trimH + bleedPt;
        reportOut.pageBoxes.push_back(boxes);

        Coord co{boxes.trimX0, boxes.trimY1};
        std::ostringstream cs;
        cs << std::fixed << std::setprecision(3);
        cs << "q\n";

        setFillCmyk(cs, 0.0, 0.0, 0.0, 0.0);
        cs << boxes.bleedX0 << ' ' << boxes.bleedY0 << ' '
           << (boxes.bleedX1 - boxes.bleedX0) << ' ' << (boxes.bleedY1 - boxes.bleedY0) << " re f\n";

        std::vector<const document::DocObject*> sorted;
        for (const auto& o : page.objects) {
            if (o.visible) sorted.push_back(&o);
        }
        std::sort(sorted.begin(), sorted.end(),
                  [](const document::DocObject* a, const document::DocObject* b) {
                      return a->zOrder < b->zOrder;
                  });

        const calendar::MonthGrid* month = findMonthForPage(page, calendar);
        std::map<std::string, int> pageXObjects;

        for (const auto* obj : sorted) {
            double x = document::umToMm(obj->bounds.x);
            double y = document::umToMm(obj->bounds.y);
            double w = document::umToMm(obj->bounds.w);
            double h = document::umToMm(obj->bounds.h);
            CmykTuple fc = toCmyk(obj->fill);

            switch (obj->kind) {
                case document::ObjectKind::Rect:
                    setFillCmyk(cs, fc.c, fc.m, fc.y, fc.k);
                    if (obj->stroke) {
                        CmykTuple sc = toCmyk(*obj->stroke);
                        setStrokeCmyk(cs, sc.c, sc.m, sc.y, sc.k);
                        cs << std::max(0.4, mmToPt(document::umToMm(obj->strokeWidthUm))) << " w\n";
                        cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";
                    } else {
                        cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re f\n";
                    }
                    break;
                case document::ObjectKind::Ellipse:
                    setFillCmyk(cs, fc.c, fc.m, fc.y, fc.k);
                    drawEllipse(cs, co.x(x + w * 0.5), co.yTop(y + h * 0.5),
                                mmToPt(w * 0.5), mmToPt(h * 0.5), true, obj->stroke.has_value());
                    break;
                case document::ObjectKind::Text:
                case document::ObjectKind::VariableText: {
                    auto metaGet = [&](const std::string& k, const std::string& def) {
                        auto itM = obj->metadata.find(k);
                        return (itM != obj->metadata.end() && !itM->second.empty()) ? itM->second : def;
                    };
                    bool isBold = (obj->variableKey == "company_name") || metaGet("fontBold", "0") == "1";
                    bool isItalic = metaGet("fontItalic", "0") == "1";
                    const char* fn = (isBold && isItalic) ? "F4" : (isBold ? "F2" : (isItalic ? "F3" : "F1"));
                    setFillCmyk(cs, fc.c, fc.m, fc.y, fc.k);
                    double fpt = std::max(6.0, mmToPt(h * 0.52));
                    std::string alignStr = metaGet("textAlign", "left");
                    double txMm = x;
                    if (alignStr == "center") txMm = x + w * 0.5 - (obj->text.size() * h * 0.12);
                    else if (alignStr == "right") txMm = x + w - (obj->text.size() * h * 0.24);
                    drawText(cs, fn, fpt, co.x(std::max(x, txMm)), co.yTop(y + h * 0.72), obj->text);
                    break;
                }
                case document::ObjectKind::Image: {
                    int xObjId = ensureImageXObject(obj->assetPath);
                    if (xObjId > 0) {
                        std::string imName = "Im" + std::to_string(pageXObjects.size() + 1);
                        pageXObjects[imName] = xObjId;
                        cs << "q " << mmToPt(w) << " 0 0 " << mmToPt(h) << ' '
                           << co.x(x) << ' ' << co.yRect(y, h) << " cm /" << imName << " Do Q\n";
                    } else {
                        setFillCmyk(cs, 0.06, 0.03, 0.0, 0.08);
                        setStrokeCmyk(cs, 0.15, 0.08, 0.0, 0.25);
                        cs << "[3 2] 0 d 0.6 w\n";
                        cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";
                        cs << "[] 0 d\n";
                    }
                    break;
                }
                case document::ObjectKind::CalendarGrid:
                    if (month) drawCalendarGridPdf(cs, co, x, y, w, h, *month, opts, fc);
                    break;
                case document::ObjectKind::Legend:
                    drawLegendPdf(cs, co, x, y, w, h, obj->id == "cover-holidays", calendar, month);
                    break;
                case document::ObjectKind::FinishingMark:
                    if (opts.includeBindingMarks) {
                        setStrokeCmyk(cs, 0.0, 0.0, 0.0, 0.45);
                        cs << "[2 2] 0 d 0.4 w\n";
                        drawCircle(cs, co.x(x + w * 0.5), co.yTop(y + h * 0.5),
                                   mmToPt(std::min(w, h) * 0.5), false, true);
                        cs << "[] 0 d\n";
                    }
                    break;
                default:
                    break;
            }
        }

        if (opts.includeFoldLines && doc.productType == document::ProductType::Desk) {
            setStrokeCmyk(cs, 0.85, 0.10, 0.0, 0.0);
            cs << "[4 3] 0 d 0.5 w\n";
            double fy = co.yTop(12.0);
            cs << boxes.trimX0 << ' ' << fy << " m " << boxes.trimX1 << ' ' << fy << " l S\n";
            cs << "[] 0 d\n";
        }

        if (opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar) {
            drawMarks(cs, boxes, bleedPt, opts.includeCropMarks,
                      opts.includeRegistrationMarks, opts.includeColorBar);
        }

        cs << "Q\n";
        std::string streamData = cs.str();

        int contentObjId = static_cast<int>(objects.size()) + 1;
        std::ostringstream contentObj;
        contentObj << "<< /Length " << streamData.size() << " >>\nstream\n"
                   << streamData << "endstream";
        objects.push_back(contentObj.str());

        int pageObjId = static_cast<int>(objects.size()) + 1;
        pageObjIds.push_back(pageObjId);

        std::ostringstream xobjRes;
        if (!pageXObjects.empty()) {
            xobjRes << " /XObject << ";
            for (const auto& [name, id] : pageXObjects) {
                xobjRes << '/' << name << ' ' << id << " 0 R ";
            }
            xobjRes << ">>";
        }

        std::ostringstream pageObj;
        pageObj << std::fixed << std::setprecision(3)
                << "<< /Type /Page /Parent 2 0 R\n"
                << "   /MediaBox [0 0 " << boxes.mediaW << ' ' << boxes.mediaH << "]\n"
                << "   /BleedBox [" << boxes.bleedX0 << ' ' << boxes.bleedY0 << ' '
                << boxes.bleedX1 << ' ' << boxes.bleedY1 << "]\n"
                << "   /TrimBox [" << boxes.trimX0 << ' ' << boxes.trimY0 << ' '
                << boxes.trimX1 << ' ' << boxes.trimY1 << "]\n"
                << "   /Resources << /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R /F4 6 0 R >>" << xobjRes.str() << " >>\n"
                << "   /Contents " << contentObjId << " 0 R\n>>";
        objects.push_back(pageObj.str());
    }

    objects[0] = "<< /Type /Catalog /Pages 2 0 R >>";
    std::ostringstream kids;
    kids << "<< /Type /Pages /Kids [";
    for (int id : pageObjIds) kids << id << " 0 R ";
    kids << "] /Count " << pageObjIds.size() << " >>";
    objects[1] = kids.str();
    objects[2] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>";
    objects[3] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>";
    objects[4] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Oblique /Encoding /WinAnsiEncoding >>";
    objects[5] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-BoldOblique /Encoding /WinAnsiEncoding >>";

    std::ostringstream pdf;
    pdf << "%PDF-1.6\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    offsets.reserve(objects.size() + 1);
    offsets.push_back(0);
    for (size_t i = 0; i < objects.size(); ++i) {
        offsets.push_back(static_cast<size_t>(pdf.tellp()));
        pdf << (i + 1) << " 0 obj\n" << objects[i] << "\nendobj\n";
    }
    size_t xrefPos = static_cast<size_t>(pdf.tellp());
    pdf << "xref\n0 " << (objects.size() + 1) << "\n";
    pdf << "0000000000 65535 f \n";
    for (size_t i = 1; i <= objects.size(); ++i) {
        pdf << std::setw(10) << std::setfill('0') << offsets[i] << " 00000 n \n";
    }
    pdf << "trailer\n<< /Size " << (objects.size() + 1) << " /Root 1 0 R >>\n";
    pdf << "startxref\n" << xrefPos << "\n%%EOF\n";

    std::string outBytes = pdf.str();
    reportOut.ok = true;
    reportOut.pageCount = static_cast<int>(pageObjIds.size());
    reportOut.usesDeviceCmyk = true;
    reportOut.hasMediaBox = true;
    reportOut.hasBleedBox = true;
    reportOut.hasTrimBox = true;
    reportOut.hasRegistrationMarks = opts.includeRegistrationMarks;
    reportOut.hasColorBar = opts.includeColorBar;
    reportOut.sha256 = core::sha256Hex(outBytes);
    return outBytes;
}

CmykPrepressReport CmykPdfWriter::exportDocumentToFile(
    const std::string& pdfPath,
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const CmykPdfOptions& opts,
    const std::string& jsonReportPath
) {
    CmykPrepressReport report;
    std::string bytes = exportDocumentBytes(doc, calendar, opts, report);
    report.outputPath = pdfPath;
    if (!report.ok) return report;

    std::ofstream ofs(pdfPath, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        report.ok = false;
        report.error = "Failed to open CMYK PDF output path: " + pdfPath;
        return report;
    }
    ofs.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!ofs.good()) {
        report.ok = false;
        report.error = "Write error while saving CMYK PDF: " + pdfPath;
        return report;
    }

    if (!jsonReportPath.empty()) {
        std::ofstream jfs(jsonReportPath, std::ios::binary | std::ios::trunc);
        if (jfs) {
            std::string json = report.toJson();
            jfs.write(json.data(), static_cast<std::streamsize>(json.size()));
        }
    }
    return report;
}

} // namespace omega::export_engine
