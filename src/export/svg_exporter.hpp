#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"

#include <string>

namespace omega::export_engine {

struct SvgExportOptions {
    bool includeBleed = true;
    bool includeCropMarks = true;
    bool includeRegistrationMarks = true;
    bool includeColorBar = true;
    bool includeBindingMarks = true;
    bool includeFoldLines = true;
    localization::LocaleId primaryLocale = localization::LocaleId::En;
    localization::NumeralScript numeralScript = localization::NumeralScript::Latin;
    localization::Dictionary primaryDict;
    bool showHolidays = true;
    bool showThaban = true;
    bool showIsoWeeks = false;
    bool showMiniMonths = true;
    bool showAdjacentDates = false;
    bool bilingualWeekdays = true;
    localization::LocaleId thabanScript = localization::LocaleId::En; // En, MniMtei, or MniBeng
    localization::LocaleId secondaryWeekdayLocale = localization::LocaleId::MniBeng;
};

// Pure C++20 print-ready vector SVG exporter (zero Qt dependency).
// Note: Production PDF/CMYK separation export preserves Color::CMYK/Spot natively in Document;
// SVG uses RGB preview fallbacks and is intended for proofing, interchange, and laser preview.
class SvgExporter {
public:
    static std::string exportPage(
        const document::Document& doc,
        size_t pageIndex,
        const calendar::CalendarModel& calendar,
        const SvgExportOptions& opts = {}
    );

    static bool exportPageToFile(
        const std::string& filePath,
        const document::Document& doc,
        size_t pageIndex,
        const calendar::CalendarModel& calendar,
        const SvgExportOptions& opts,
        std::string& errorOut
    );

    static std::string colorToCssHex(const document::Color& col);
};

} // namespace omega::export_engine
