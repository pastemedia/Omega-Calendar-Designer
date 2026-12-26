#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"
#include "export/svg_exporter.hpp"
#include "imposition/imposition_service.hpp"

#include <QString>

namespace omega::export_engine {

class PdfExporter {
public:
    // Qt's SVG renderer does not enforce image clip paths. Trim source pixels
    // before handing a page to it for proof, PNG or print rendering.
    static std::string pageForQt(const document::Document& doc, size_t pageIndex,
                                 const calendar::CalendarModel& calendar, const SvgExportOptions& opts);

    // Exports a multi-page vector PDF (reader order) with optional bleed & crop marks.
    static bool exportDocumentPdf(
        const QString& outputPath,
        const document::Document& doc,
        const calendar::CalendarModel& calendar,
        const SvgExportOptions& opts,
        QString& errorOut
    );

    // Exports an imposed press-sheet PDF using the computed N-up ImpositionManifest.
    static bool exportImposedPdf(
        const QString& outputPath,
        const document::Document& doc,
        const calendar::CalendarModel& calendar,
        const imposition::ImpositionManifest& manifest,
        const SvgExportOptions& opts,
        QString& errorOut
    );
};

} // namespace omega::export_engine
