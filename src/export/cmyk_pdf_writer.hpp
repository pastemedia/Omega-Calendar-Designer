#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"

#include <string>
#include <vector>

namespace omega::export_engine {

struct CmykPdfOptions {
    bool includeBleed = true;
    bool includeCropMarks = true;
    bool includeRegistrationMarks = true;
    bool includeColorBar = true;
    bool includeFoldLines = true;
    bool includeBindingMarks = true;
    bool showHolidays = true;
    localization::Dictionary primaryDict;
};

struct CmykTuple {
    double c = 0.0;
    double m = 0.0;
    double y = 0.0;
    double k = 0.0;
};

struct CmykPageBoxesPt {
    double mediaW = 0.0;
    double mediaH = 0.0;
    double bleedX0 = 0.0, bleedY0 = 0.0, bleedX1 = 0.0, bleedY1 = 0.0;
    double trimX0 = 0.0, trimY0 = 0.0, trimX1 = 0.0, trimY1 = 0.0;
};

struct CmykPrepressReport {
    bool ok = false;
    int pageCount = 0;
    bool usesDeviceCmyk = false;
    bool hasMediaBox = false;
    bool hasBleedBox = false;
    bool hasTrimBox = false;
    bool hasRegistrationMarks = false;
    bool hasColorBar = false;
    std::string outputPath;
    std::string sha256;
    std::string error;
    std::vector<CmykPageBoxesPt> pageBoxes;

    std::string toJson() const;
};

class CmykPdfWriter {
public:
    static CmykTuple toCmyk(const document::Color& col);

    static std::string exportDocumentBytes(
        const document::Document& doc,
        const calendar::CalendarModel& calendar,
        const CmykPdfOptions& opts,
        CmykPrepressReport& reportOut
    );

    static CmykPrepressReport exportDocumentToFile(
        const std::string& pdfPath,
        const document::Document& doc,
        const calendar::CalendarModel& calendar,
        const CmykPdfOptions& opts,
        const std::string& jsonReportPath = ""
    );
};

} // namespace omega::export_engine
