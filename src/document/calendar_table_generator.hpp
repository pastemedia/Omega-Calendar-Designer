#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"

#include <string>
#include <vector>

namespace omega::document {

enum class TableGridMode {
    GridBoxes = 0,
    HorizontalLines = 1,
    Borderless = 2
};

enum class CellLabelPlacement : int {
    TopLeft = 0,
    TopRight = 1,
    TopCenter = 2,
    BottomLeft = 3,
    BottomRight = 4,
    BottomCenter = 5,
    LeftRotatedCCW = 6,   // Left edge, rotated -90 deg (bottom-to-top)
    LeftRotatedCW = 7,    // Left edge, rotated +90 deg (top-to-bottom)
    RightRotatedCW = 8,   // Right edge, rotated +90 deg (top-to-bottom)
    RightRotatedCCW = 9   // Right edge, rotated -90 deg (bottom-to-top)
};

enum class PrintLayout { Standard, Journal, Mount, Lunar, Campus,
                         Panorama, Triptych, Portrait, Mosaic, Seasons, Horizon, Exhibit, Filmstrip };
constexpr bool isPhotoLayout(PrintLayout layout) {
    return layout>=PrintLayout::Panorama && layout<=PrintLayout::Filmstrip;
}

struct CalendarTableOptions {
    int startMonthIndex = 0; // index into calendar.months
    int monthCount = 1;      // 1..12
    int cols = 1;            // multi-month grid cols (1x1, 2x1, 3x1, 2x2, 3x2, 4x3)
    int rows = 1;            // multi-month grid rows
    double monthGapMm = 6.0;
    RectUm bounds;           // target placement rect; defaults if invalid
    TableGridMode gridMode = TableGridMode::GridBoxes;

    // Cell typography layout (large cell-filling dates + configurable Thaban & Holiday placement)
    CellLabelPlacement thabanPlacement = CellLabelPlacement::TopRight;
    CellLabelPlacement holidayPlacement = CellLabelPlacement::BottomCenter;
    double dateSizeScale = 1.0;

    // Data inclusion options
    bool includeMonthTitle = true;
    bool includeBilingualMonth = true;
    bool includeWeekdayRow = true;
    bool includeBilingualWeekdays = true;
    bool includeDateNumbers = true;
    bool includeCellBoxes = true;
    bool includeHolidays = true;
    bool includeThaban = true;
    bool includeIsoWeeks = false;
    bool includeAdjacentDates = false;
    bool includeLegend = false;
    PrintLayout printLayout = PrintLayout::Standard;

    // Data localization
    localization::NumeralScript numeralScript = localization::NumeralScript::Latin;
    localization::LocaleId thabanScript = localization::LocaleId::MniMtei;
    localization::LocaleId secondaryWeekdayLocale = localization::LocaleId::MniBeng;
    localization::Dictionary primaryDict;

    std::string tableId;
    int baseZOrder = 10;
    bool overrideTableLayout = false;
    bool overrideMonthGrid = false;
    localization::Dictionary weekdayDict;
    std::string holidayLocale;
    bool retainDateFrames = false;
    bool preserveGeometry = false;
    std::string editedEventDate; // Rebuild only this caption and the corresponding legend.
    std::map<std::string, std::string> captions;
    std::map<std::string, std::string> events;
};

struct BlankDocumentOptions {
    std::string title = "Untitled Calendar";
    ProductType productType = ProductType::Wall;
    double trimWidthMm = 297.0;
    double trimHeightMm = 420.0;
    double bleedMm = 3.0;
    double safeMarginMm = 10.0;
    int calendarPages = 12;
    bool includeFrontCover = false;
    bool includeBackCover = false;
    bool autoInsertTables = true;
    CalendarTableOptions tableOptions;
    PrintLayout printLayout = PrintLayout::Standard;
    std::string subtitle, footer, contact;
    std::string logoPath, logoData;
    int logoWidth=0, logoHeight=0;
};

class CalendarTableGenerator {
public:
    static std::vector<DocObject> generate(
        const calendar::CalendarModel& calendar,
        const CalendarTableOptions& opts
    );

    static Document createBlankDocument(
        const BlankDocumentOptions& opts,
        const calendar::CalendarModel& calendar
    );

    static int explodeLegacyObject(
        Page& page,
        const std::string& objectId,
        const calendar::CalendarModel& calendar,
        const CalendarTableOptions& baseOpts
    );

    static int refreshTablePreserveStyles(
        Page& page,
        const std::string& tableId,
        const calendar::CalendarModel& calendar,
        const CalendarTableOptions& opts
    );
};

} // namespace omega::document
