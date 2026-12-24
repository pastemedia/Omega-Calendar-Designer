#include "preflight/preflight_service.hpp"

#include "core/cmyk_palettes.hpp"

#include <algorithm>
#include <cmath>
#include <set>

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
    const PreflightOptions& opts
) {
    PreflightReport report;

    // 1. Calendar date audit: every primary date appears once and has correct weekday
    std::set<std::string> seenPrimary;
    for (const auto& month : calendar.months) {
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

    // 2. Document page boxes, assets, resolution, and binding clearance checks
    for (const auto& page : doc.pages) {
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
                        "Missing embedded asset: " + obj.assetPath,
                        "Relink or re-embed the image before production export"
                    });
                }
                if (obj.imagePixelW > 0 && obj.bounds.w > 0) {
                    double placedInches = document::umToInch(obj.bounds.w);
                    double effPpi = static_cast<double>(obj.imagePixelW) / placedInches;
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
            // Check Text pill contrast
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
