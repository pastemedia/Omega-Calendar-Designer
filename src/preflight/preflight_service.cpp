#include "export/image_placement.hpp"
#include "preflight/preflight_service.hpp"

#include "core/cmyk_palettes.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include "localization/locale.hpp"

namespace omega::preflight {

bool PreflightReport::hasBlockingErrors() const {
    return std::any_of(findings.begin(), findings.end(),
                       [](const PreflightFinding& f) { return f.severity == FindingSeverity::Error; });
}

int PreflightReport::errorCount() const {
    return static_cast<int>(std::count_if(findings.begin(), findings.end(),
                                          [](const PreflightFinding& f) { return f.severity == FindingSeverity::Error; }));
}

int PreflightReport::warningCount() const {
    return static_cast<int>(std::count_if(findings.begin(), findings.end(),
                                          [](const PreflightFinding& f) { return f.severity == FindingSeverity::Warning; }));
}

PreflightReport PreflightService::check(
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const PreflightOptions& opts, int pageIndex
) {
    PreflightReport report;
    if(pageIndex < -1 || pageIndex >= int(doc.pages.size())) {
        report.findings.push_back({FindingSeverity::Error,"INVALID_PAGE","Document","No such page.","Choose an existing page."});
        return report;
    }
    std::set<int> selectedMonths;
    if(pageIndex>=0) for(const auto& o:doc.pages[pageIndex].objects) {
        if(o.metadata.count("calMonthIndex")) {
            try{selectedMonths.insert(std::stoi(o.metadata.at("calMonthIndex")));}catch(...){}
        }
    }

    // 1. Calendar date audit: every primary date appears once and has correct weekday
    std::set<std::string> seenPrimary;
    for (const auto& month : calendar.months) {
        if(pageIndex>=0 && !selectedMonths.count(int(&month-calendar.months.data())))continue;
        int expectedDim = calendar::daysInMonth(month.year, month.month);
        int actualPrimaryCount = 0;
        for (const auto& cell : month.cells) {
            if (cell.isContext) continue;
            if (cell.date.year != month.year || cell.date.month != month.month) continue;
            ++actualPrimaryCount;
            std::string iso = cell.date.toIsoString();
            if (!seenPrimary.insert(iso).second) {
                report.findings.push_back({
                    FindingSeverity::Error, "DUPLICATE_PRIMARY_DATE", iso,
                    "Duplicate primary date detected: " + iso,
                    "Regenerate the calendar grid from CalendarService"
                });
            }
            if ((opts.requireThabanCoverage || doc.thabanRequired) && cell.thaban.empty()) {
                report.findings.push_back({
                    FindingSeverity::Error, "MISSING_THABAN_COVERAGE", iso,
                    "Missing required Thaban lunar entry for " + iso,
                    "Import an approved Thaban CSV covering all primary Gregorian dates"
                });
            }
        }
        if (actualPrimaryCount != expectedDim) {
            std::string loc = std::to_string(month.year) + "-" + std::to_string(month.month);
            report.findings.push_back({
                FindingSeverity::Error, "MISSING_PRIMARY_DATE", loc,
                "Expected " + std::to_string(expectedDim) + " primary dates, found " +
                    std::to_string(actualPrimaryCount),
                "Regenerate the calendar grid"
            });
        }
    }

    // Inspect printed labels independently of the source model. Repeated months on
    // separate sheets are valid, so compare each table with its own month.
    auto holidayYears = calendar.holidayYears;
    for (const auto& month : calendar.months)
        for (const auto& cell : month.cells)
            if (!cell.holidays.empty()) holidayYears.insert(cell.date.year);
    const auto& settings = doc.calendarSettings;
    auto enabled = [&](const std::string& key) {
        return settings.contains(key) && settings.at(key).asBool();
    };
    const int script = settings.contains("numerals") ? int(settings.at("numerals").asInt()) : -1;
    std::set<int> absentYears, printedMonths;
    auto intersects = [](const document::RectUm& a,const document::RectUm& b,double fraction) {
        const auto w=std::min(a.x+a.w,b.x+b.w)-std::max(a.x,b.x);
        const auto h=std::min(a.y+a.h,b.y+b.h)-std::max(a.y,b.y);
        return w>0 && h>0 && double(w)*h >= fraction*std::min(double(a.w)*a.h,double(b.w)*b.h);
    };
    for (const auto& page : doc.pages) {
        if(pageIndex>=0 && &page!=&doc.pages[pageIndex])continue;
        using Object = document::DocObject;
        std::map<std::pair<std::string,std::string>,document::RectUm> cells;
        std::vector<const Object*> headings, dates;
        bool smallText=false;
        for (const auto& o:page.objects) {
            const auto& m=o.metadata;
            if (!m.count("calRole")) {
                if (o.visible && o.opacity>0 && !o.text.empty() && o.kind==document::ObjectKind::Text) {
                    for (auto* prev:headings) if (intersects(o.bounds,prev->bounds,0.90)) {
                        bool linked=m.count("designSource") || prev->metadata.count("designSource");
                        report.findings.push_back({linked ? FindingSeverity::Error : FindingSeverity::Warning,
                            "TEXT_COLLISION",page.id+"/"+o.id,"Overlapping headings: "+prev->text+" / "+o.text,
                            "Move one heading or remove the extra copy."});
                        break;
                    }
                    headings.push_back(&o);
                }
                continue;
            }
            const auto& role=m.at("calRole");
            if (role=="cellBg" && m.count("tableId") && m.count("isoDate") && o.bounds.h>1000)
                cells[{m.at("tableId"),m.at("isoDate")}]=o.bounds;
            if (!smallText && (role=="thaban" || role=="holidayText") && m.count("fontSizePt")) {
                try { smallText=std::stod(m.at("fontSizePt")) < 5.0; } catch (...) {}
                if (smallText) report.findings.push_back({FindingSeverity::Warning,"SMALL_LABEL",page.id+"/"+o.id,
                    "Labels below 5 pt may be difficult to read.", "Proof at actual size or use a larger layout."});
            }
        }
        struct PrintedMonth {
            bool dates = false;
            bool holidays = false;
            bool lunar = false;
            std::map<std::string, int> seen;
            std::set<std::string> lunarLabels;
        };
        std::map<std::pair<std::string, int>, PrintedMonth> groups;
        for (const auto& o : page.objects) {
            auto get = [&](const char* key) -> std::string {
                auto i = o.metadata.find(key);
                return i == o.metadata.end() ? "" : i->second;
            };
            auto table = get("tableId"), role = get("calRole");
            if (table.empty() || get("calMonthIndex").empty()) continue;
            int index = -1;
            try { index = std::stoi(get("calMonthIndex")); } catch (...) {}
            const auto where = page.id + "/" + o.id;
            if (index < 0 || size_t(index) >= calendar.months.size()) {
                report.findings.push_back({FindingSeverity::Error, "MONTH_RANGE", where,
                    "Table refers to a month outside the project.", "Refresh calendar data."});
                continue;
            }
            auto& group = groups[{table, index}];
            group.dates |= role == "dateNum" || get("expectsDates") == "1";
            group.holidays |= get("expectsHolidays") == "1" ||
                              (get("expectsHolidays").empty() && enabled("showHolidays"));
            group.lunar |= get("expectsThaban") == "1" ||
                           (get("expectsThaban").empty() && enabled("showThaban"));
            auto iso = get("isoDate");
            if (role == "thaban" && o.visible && o.opacity > 0 && !o.text.empty()) group.lunarLabels.insert(iso);
            if (role != "dateNum" || get("isContext") == "1") continue;
            const auto& month = calendar.months[index];
            bool correct = false;
            for (const auto& cell : month.cells) {
                if (cell.isContext || cell.date.toIsoString() != iso) continue;
                for (int i = 0; i < 4; ++i) {
                    if (script >= 0 && i != script) continue;
                    if (o.text == localization::formatInt(cell.date.day, static_cast<localization::NumeralScript>(i)))
                        correct = true;
                }
                break;
            }
            document::RectUm cell;
            auto frame=cells.find({table,iso});
            if (frame!=cells.end()) cell=frame->second;
            else if (!get("dayCell").empty()) {
                std::istringstream data(get("dayCell"));
                data >> cell.x >> cell.y >> cell.w >> cell.h;
            }
            const auto& b=o.bounds;
            bool misplaced=cell.isValid() && (b.x+b.w/2 < cell.x || b.x+b.w/2 > cell.x+cell.w ||
                                               b.y+b.h/2 < cell.y || b.y+b.h/2 > cell.y+cell.h);
            bool collision=std::any_of(dates.begin(),dates.end(),[&](const auto* prev){
                return intersects(prev->bounds,b,0.50);
            });
            dates.push_back(&o);
            if (misplaced || collision || !page.boxes.trimBox.contains(b))
                report.findings.push_back({FindingSeverity::Error,"DATE_POSITION",where,
                    "Date outside its cell, clipped or overlapping: "+iso, "Restore the date or reposition it in its cell."});
            if (++group.seen[iso] != 1 || !correct || !o.visible || o.opacity <= 0 || !o.bounds.isValid())
                report.findings.push_back({FindingSeverity::Error, "PRINTED_DATE", where,
                    "Wrong, repeated or hidden date for " + iso, "Restore generated dates."});
        }
        for (const auto& [key, group] : groups) {
            const auto& month = calendar.months[key.second];
            if (group.dates && !printedMonths.insert(key.second).second)
                report.findings.push_back({FindingSeverity::Warning,"REPEATED_MONTH",page.id,
                    "Month printed more than once: "+std::to_string(month.year)+"-"+std::to_string(month.month),
                    "Check the page order and remove unintentional duplicates."});
            int missing = 0;
            std::string first;
            for (const auto& cell : month.cells) {
                if (cell.isContext) continue;
                const auto iso = cell.date.toIsoString();
                if (group.dates && !group.seen.count(iso))
                    report.findings.push_back({FindingSeverity::Error, "PRINTED_DATE", page.id,
                        "Missing date " + iso, "Restore generated dates."});
                if (group.lunar && (cell.thaban.empty() || !group.lunarLabels.count(iso))) {
                    if (!missing) first = iso;
                    ++missing;
                }
            }
            if (missing)
                report.findings.push_back({FindingSeverity::Error, "THABAN_GAP", page.id,
                    std::to_string(missing) + " missing Thaban labels from " + first,
                    "Load matching data or turn off Thaban for this project."});
            if (group.holidays && !holidayYears.count(month.year) && absentYears.insert(month.year).second)
                report.findings.push_back({FindingSeverity::Error, "HOLIDAY_GAP", page.id,
                    "No holiday records for " + std::to_string(month.year),
                    "Load matching holidays or turn off holiday labels."});
        }
    }

    if (pageIndex<0 && !printedMonths.empty() && printedMonths.size()!=calendar.months.size() && settings.contains("count"))
        report.findings.push_back({FindingSeverity::Warning,"PRINTED_RANGE","Calendar",
            std::to_string(printedMonths.size())+" different months on sheets, "+
            std::to_string(calendar.months.size())+" months in project settings.",
            "Review the printed month range before approval."});

    // 2. Document page boxes, assets, resolution, and binding clearance checks
    for (const auto& page : doc.pages) {
        if(pageIndex>=0 && &page!=&doc.pages[pageIndex])continue;
        if (!page.boxes.trimBox.isValid()) {
            report.findings.push_back({
                FindingSeverity::Error, "INVALID_TRIM", page.id,
                "Page trim box has non-positive dimensions",
                "Set valid width and height in document page setup"
            });
        }
        document::RectUm safe = page.boxes.safeBox();
        for (const auto& obj : page.objects) {
            if (obj.kind == document::ObjectKind::Image) {
                if (obj.assetPath.empty() || doc.assets.find(obj.assetPath) == doc.assets.end()) {
                    report.findings.push_back({
                        FindingSeverity::Error, "MISSING_ASSET", page.id + "/" + obj.id,
                        obj.assetPath.empty() && obj.metadata.count("placeholder")
                            ? "Add a photo or choose Design > Remove unused photo frames."
                            : "Missing embedded asset: " + obj.assetPath,
                        "Relink or re-embed the image before production export"
                    });
                }
                if (obj.imagePixelW > 0 && obj.bounds.w > 0) {
                    const auto placed=export_engine::placeImage(obj,0,0,document::umToInch(obj.bounds.w),
                        document::umToInch(obj.bounds.h),obj.imagePixelW,obj.imagePixelH);
                    double effPpi = obj.imagePixelW / placed.width;
                    if (effPpi < opts.minEffectivePpi) {
                        report.findings.push_back({
                            FindingSeverity::Warning, "LOW_EFFECTIVE_PPI", page.id + "/" + obj.id,
                            "Image effective resolution " + std::to_string(static_cast<int>(effPpi)) +
                                " ppi is below target " + std::to_string(static_cast<int>(opts.minEffectivePpi)) + " ppi",
                            "Replace with a higher-resolution image or reduce placed size"
                        });
                    }
                }
            }
            if (obj.mandatoryLabel && obj.bounds.isValid() && safe.isValid() && !safe.contains(obj.bounds)) {
                report.findings.push_back({
                    FindingSeverity::Warning, "SAFE_ZONE_RISK", page.id + "/" + obj.id,
                    "Mandatory label extends outside safe zone",
                    "Move label inside safe margins to avoid trimming or binding interference"
                });
            }
            auto docColorToRgb = [](const document::Color& c) -> color::RgbColor {
                if (c.space == document::ColorSpace::CMYK) {
                    color::CmykColor cm{
                        static_cast<uint8_t>(std::lround(std::clamp(c.c, 0.0, 1.0) * 100.0)),
                        static_cast<uint8_t>(std::lround(std::clamp(c.m, 0.0, 1.0) * 100.0)),
                        static_cast<uint8_t>(std::lround(std::clamp(c.y, 0.0, 1.0) * 100.0)),
                        static_cast<uint8_t>(std::lround(std::clamp(c.k, 0.0, 1.0) * 100.0))
                    };
                    color::Fogra39Lut fallback;
                    return fallback.cmykToRgb(cm);
                }
                return {c.r, c.g, c.b};
            };
            auto docColorTac = [](const document::Color& c) -> int {
                if (c.space == document::ColorSpace::CMYK) {
                    return static_cast<int>(std::lround((c.c + c.m + c.y + c.k) * 100.0));
                }
                return color::totalInkCoverage(color::rgbToCmyk({c.r, c.g, c.b}));
            };
            // Check CalendarGrid header contrast and high total ink coverage
            if (obj.kind == document::ObjectKind::CalendarGrid) {
                auto itAcc = obj.metadata.find("accentColor");
                bool hasAccMeta = (itAcc != obj.metadata.end() && !itAcc->second.empty());
                color::RgbColor accRgb = hasAccMeta ? color::parseHexRgb(itAcc->second) : docColorToRgb(obj.fill);
                auto itMCol = obj.metadata.find("calMonthColor");
                std::string txtHex = (itMCol != obj.metadata.end() && !itMCol->second.empty())
                                         ? itMCol->second : "#FFFFFF";
                double ratio = color::wcagContrast(accRgb, color::parseHexRgb(txtHex));
                if (ratio < 3.0) {
                    report.findings.push_back({
                        FindingSeverity::Warning, "LOW_TEXT_CONTRAST", page.id + "/" + obj.id,
                        "Calendar header contrast is low (" + std::to_string(ratio).substr(0, 4) + ":1)",
                        "Use a lighter or darker Month Title color or pick a high-contrast CMYK Print Theme"
                    });
                }
                int tac = hasAccMeta ? color::totalInkCoverage(color::rgbHexToCmyk(itAcc->second)) : docColorTac(obj.fill);
                if (tac > 300) {
                    report.findings.push_back({
                        FindingSeverity::Warning, "HIGH_TOTAL_INK", page.id + "/" + obj.id,
                        "Header accent exceeds 300% total ink (" + std::to_string(tac) + "%)",
                        "Apply a CMYK Print Theme or reduce saturation; PDF export auto-limits TAC to 300%"
                    });
                }
            }
            // Check Text pill contrast, overflow, K-only black, and missing fonts
            if (obj.kind == document::ObjectKind::Text || obj.kind == document::ObjectKind::VariableText) {
                auto itBg = obj.metadata.find("textBgColor");
                if (itBg != obj.metadata.end() && !itBg->second.empty()) {
                    color::RgbColor fg = docColorToRgb(obj.fill);
                    double ratio = color::wcagContrast(fg, color::parseHexRgb(itBg->second));
                    if (ratio < 3.0) {
                        report.findings.push_back({
                            FindingSeverity::Warning, "LOW_TEXT_CONTRAST", page.id + "/" + obj.id,
                            "Text background pill contrast is low (" + std::to_string(ratio).substr(0, 4) + ":1)",
                            "Adjust text color or background pill color for legible printing"
                        });
                    }
                }
                if (obj.visible) {
                    auto metaStr = [&](const std::string& k, const std::string& def) -> std::string {
                        auto it = obj.metadata.find(k);
                        return (it != obj.metadata.end() && !it->second.empty()) ? it->second : def;
                    };
                    auto metaNum = [&](const std::string& k, double def) -> double {
                        auto it = obj.metadata.find(k);
                        if (it == obj.metadata.end() || it->second.empty()) return def;
                        try { return std::stod(it->second); } catch (...) { return def; }
                    };

                    double fpt = metaNum("fontSizePt", 0.0);
                    double padMm = std::clamp(metaNum("textPadMm", 0.0), 0.0, 20.0);
                    double lhPct = std::clamp(metaNum("lineHeightPct", 120.0), 80.0, 250.0);
                    std::string tMode = metaStr("textMode", "paragraph");
                    std::string wMode = metaStr("writingMode", "horizontal-tb");
                    std::string pMode = metaStr("textPathMode", "none");

                    // 1. Overflow check for paragraph horizontal non-path text
                    if (opts.checkTextOverflow && !obj.text.empty() && fpt > 0.5 &&
                        tMode != "point" && wMode != "vertical-rl" && pMode == "none" &&
                        obj.bounds.w > 0 && obj.bounds.h > 0) {
                        double boxWMm = std::max(1.0, document::umToMm(obj.bounds.w) - 2.0 * padMm);
                        double boxHMm = std::max(1.0, document::umToMm(obj.bounds.h) - 2.0 * padMm);
                        double fMm = fpt * (25.4 / 72.0);
                        double charWMm = std::max(0.4, fMm * ((metaStr("fontBold", "0") == "1") ? 0.56 : 0.50));
                        int maxCharsPerLine = std::max(1, static_cast<int>(std::floor(boxWMm / charWMm)));

                        int estLines = 0;
                        size_t pos = 0;
                        while (pos <= obj.text.size()) {
                            size_t nl = obj.text.find('\n', pos);
                            std::string_view para = (nl == std::string::npos)
                                                        ? std::string_view(obj.text).substr(pos)
                                                        : std::string_view(obj.text).substr(pos, nl - pos);
                            int lineLen = 0;
                            int paraLines = 1;
                            size_t wp = 0;
                            while (wp < para.size()) {
                                while (wp < para.size() && para[wp] == ' ') ++wp;
                                if (wp >= para.size()) break;
                                size_t we = para.find(' ', wp);
                                if (we == std::string::npos) we = para.size();
                                int wordCols = 0;
                                for (size_t ci = wp; ci < we; ++ci) {
                                    if ((static_cast<unsigned char>(para[ci]) & 0xC0) != 0x80) ++wordCols;
                                }
                                int need = (lineLen == 0) ? wordCols : (lineLen + 1 + wordCols);
                                if (lineLen > 0 && need > maxCharsPerLine) {
                                    ++paraLines;
                                    lineLen = wordCols;
                                } else {
                                    lineLen = need;
                                }
                                wp = we;
                            }
                            estLines += paraLines;
                            if (nl == std::string::npos) break;
                            pos = nl + 1;
                        }
                        double lineStepMm = fMm * (lhPct / 100.0);
                        double estHMm = (estLines <= 1) ? fMm : ((estLines - 1) * lineStepMm + fMm);
                        if (estHMm > boxHMm * 1.12) {
                            report.findings.push_back({
                                opts.blockOnTextOverflow ? FindingSeverity::Error : FindingSeverity::Warning,
                                "TEXT_OVERFLOW",
                                page.id + "/" + obj.id,
                                "Paragraph text may overflow its frame (" +
                                    std::to_string(static_cast<int>(std::round(estHMm))) + " mm needed vs " +
                                    std::to_string(static_cast<int>(std::round(boxHMm))) + " mm available)",
                                "Expand text frame, switch to Point Text, or click Fit Text to Frame"
                            });
                        }
                    }

                    // 2. Small rich-black text warning (offset registration risk)
                    if (opts.checkRichBlackSmallText && fpt > 0.5 && fpt <= 18.0 &&
                        metaStr("kOnlyBlack", "") != "1") {
                        if (obj.fill.space == document::ColorSpace::CMYK &&
                            obj.fill.k >= 0.60 &&
                            (obj.fill.c > 0.05 || obj.fill.m > 0.05 || obj.fill.y > 0.05)) {
                            report.findings.push_back({
                                FindingSeverity::Warning,
                                "RICH_BLACK_SMALL_TEXT",
                                page.id + "/" + obj.id,
                                "Small text (" + std::to_string(static_cast<int>(std::round(fpt))) +
                                    " pt) uses rich CMYK black instead of K-only black",
                                "Enable K-Only 100% Black (0/0/0/100) for sharp offset print registration"
                            });
                        }
                    }

                    // 3. Missing font family error when system font list is supplied
                    if (opts.checkMissingFonts && !opts.availableFontFamilies.empty() && !obj.fontFamily.empty()) {
                        auto toLower = [](std::string s) {
                            for (char& ch : s) {
                                if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                            }
                            return s;
                        };
                        std::string want = toLower(obj.fontFamily);
                        bool found = (want == "helvetica" || want == "sans-serif" || want == "serif");
                        if (!found) {
                            for (const auto& avail : opts.availableFontFamilies) {
                                if (toLower(avail) == want) {
                                    found = true;
                                    break;
                                }
                            }
                        }
                        if (!found) {
                            report.findings.push_back({
                                FindingSeverity::Error,
                                "MISSING_FONT_FAMILY",
                                page.id + "/" + obj.id,
                                "Font family \"" + obj.fontFamily + "\" is not installed on this system",
                                "Install missing font or choose an installed family before print export"
                            });
                        }
                    }
                }
            }
            // Check explicit high total ink on filled shapes/objects
            if (obj.kind == document::ObjectKind::Rect || obj.kind == document::ObjectKind::Ellipse) {
                auto itFill = obj.metadata.find("fillHex");
                std::string fHex = (itFill != obj.metadata.end() && !itFill->second.empty()) ? itFill->second : "";
                int tac = !fHex.empty() ? color::totalInkCoverage(color::rgbHexToCmyk(fHex)) : docColorTac(obj.fill);
                if (tac > 300) {
                    report.findings.push_back({
                        FindingSeverity::Warning, "HIGH_TOTAL_INK", page.id + "/" + obj.id,
                        "Fill color exceeds 300% total ink (" + std::to_string(tac) + "%)",
                        "Reduce CMY components while preserving K for clean offset drying"
                    });
                }
            }
        }
    }

    return report;
}

} // namespace omega::preflight
