#include "export/pdf_exporter.hpp"

#include "preflight/preflight_service.hpp"
#include "export/image_placement.hpp"
#include <QBuffer>
#include <QImage>
#include <QByteArray>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRectF>
#include <QSvgRenderer>

namespace omega::export_engine {

std::string PdfExporter::pageForQt(const document::Document& doc, size_t pageIndex,
                                   const calendar::CalendarModel& calendar, const SvgExportOptions& opts) {
    if (pageIndex >= doc.pages.size()) return {};
    if (doc.assets.empty()) return SvgExporter::exportPage(doc, pageIndex, calendar, opts);

    document::Document proof;
    proof.title = doc.title;
    proof.productType = doc.productType;
    proof.pages.resize(pageIndex + 1);
    auto& page = proof.pages.back();
    page = doc.pages[pageIndex];
    for (auto& obj : page.objects) {
        if (obj.kind != document::ObjectKind::Image || !obj.visible || !obj.bounds.isValid()) continue;
        auto asset = doc.assets.find(obj.assetPath);
        if (asset == doc.assets.end()) continue;
        const auto& bytes = asset->second;
        QImage source = QImage::fromData(reinterpret_cast<const uchar*>(bytes.data()), int(bytes.size()));
        if (source.isNull()) return {};
        const double w = document::umToMm(obj.bounds.w), h = document::umToMm(obj.bounds.h);
        const auto box = placeImage(obj, 0, 0, w, h, source.width(), source.height());
        const double scale = source.width() / box.width;
        QRect pixels(qRound(-box.x * scale), qRound(-box.y * scale),
                     std::max(1, qRound(w * scale)), std::max(1, qRound(h * scale)));
        pixels = pixels.intersected(source.rect());
        if (pixels.isEmpty()) return {};
        if (pixels == source.rect()) {
            proof.assets.try_emplace(obj.assetPath, bytes);
        } else {
            QByteArray data;
            QBuffer buffer(&data);
            if (!buffer.open(QIODevice::WriteOnly) || !source.copy(pixels).save(&buffer, "PNG")) return {};
            obj.assetPath = "qt-proof/" + std::to_string(proof.assets.size()) + ".png";
            proof.assets[obj.assetPath] = data.toStdString();
        }
        // Pixels have already been cropped to the frame, including cover scaling.
        obj.imagePixelW = obj.imagePixelH = 0;
    }
    return SvgExporter::exportPage(proof, pageIndex, calendar, opts);
}

bool PdfExporter::exportDocumentPdf(
    const QString& outputPath,
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const SvgExportOptions& opts,
    QString& errorOut
) {
    if (preflight::PreflightService::check(doc, calendar).hasBlockingErrors()) {
        errorOut = "Resolve the blocking preflight errors before PDF export.";
        return false;
    }
    if (doc.pages.empty()) {
        errorOut = "Document has no pages to export.";
        return false;
    }

    QPdfWriter writer(outputPath);
    writer.setResolution(300);
    writer.setTitle(QString::fromStdString(doc.title));
    writer.setCreator("Omega Calendar Studio (Omega Offset Printers)");

    auto configurePage = [&](size_t idx) {
        const auto& page = doc.pages[idx];
        double trimW = document::umToMm(page.boxes.trimBox.w);
        double trimH = document::umToMm(page.boxes.trimBox.h);
        double bleed = opts.includeBleed ? document::umToMm(page.boxes.bleedUm) : 0.0;
        double margin = (opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar)
                            ? (bleed + 12.0)
                            : bleed;
        QSizeF sheetMm(trimW + 2.0 * margin, trimH + 2.0 * margin);
        QPageLayout layout(QPageSize(sheetMm, QPageSize::Millimeter),
                           QPageLayout::Portrait, QMarginsF(0, 0, 0, 0));
        writer.setPageLayout(layout);
    };

    configurePage(0);
    QPainter painter(&writer);
    if (!painter.isActive()) {
        errorOut = "Failed to initialize PDF painter for: " + outputPath;
        return false;
    }

    for (size_t i = 0; i < doc.pages.size(); ++i) {
        if (i > 0) {
            configurePage(i);
            writer.newPage();
        }
        std::string svg = pageForQt(doc, i, calendar, opts);
        QSvgRenderer renderer(QByteArray(svg.data(), static_cast<int>(svg.size())));
        if (!renderer.isValid()) {
            errorOut = "Cannot render all artwork on this page.";
            return false;
        }
        QRectF target(0, 0, writer.width(), writer.height());
        renderer.render(&painter, target);
    }

    painter.end();
    return true;
}

bool PdfExporter::exportImposedPdf(
    const QString& outputPath,
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const imposition::ImpositionManifest& manifest,
    const SvgExportOptions& opts,
    QString& errorOut
) {
    if (preflight::PreflightService::check(doc, calendar).hasBlockingErrors()) {
        errorOut = "Resolve the blocking preflight errors before PDF export.";
        return false;
    }
    if (manifest.placements.empty() || manifest.placements.size() != doc.pages.size()) {
        errorOut = "Pages including bleed and marks do not fit this stock.";
        return false;
    }

    const auto& first = doc.pages.front().boxes;
    const auto margin = document::mmToUm(12) + (opts.includeBleed ? first.bleedUm : 0);
    for (const auto& placement : manifest.placements) {
        if (static_cast<size_t>(placement.pageIndex) >= doc.pages.size()) {
            errorOut = "Invalid page index in sheet layout.";
            return false;
        }
        const auto& box = doc.pages[placement.pageIndex].boxes;
        if (box.trimBox.w != first.trimBox.w || box.trimBox.h != first.trimBox.h ||
            box.bleedUm != first.bleedUm || placement.xUm < margin || placement.yUm < margin ||
            placement.xUm + box.trimBox.w + margin > manifest.stock.widthUm ||
            placement.yUm + box.trimBox.h + margin > manifest.stock.heightUm) {
            errorOut = "Use identical page sizes and a stock that fits all marks.";
            return false;
        }
    }
    QPdfWriter writer(outputPath);
    writer.setResolution(300);
    writer.setTitle(QString::fromStdString(doc.title + " [Imposed " + manifest.stock.name + "]"));
    writer.setCreator("Omega Calendar Studio (Omega Offset Printers)");

    double stockW = document::umToMm(manifest.stock.widthUm);
    double stockH = document::umToMm(manifest.stock.heightUm);
    QPageLayout layout(QPageSize(QSizeF(stockW, stockH), QPageSize::Millimeter),
                       QPageLayout::Portrait, QMarginsF(0, 0, 0, 0));
    writer.setPageLayout(layout);

    QPainter painter(&writer);
    if (!painter.isActive()) {
        errorOut = "Failed to initialize imposed PDF painter for: " + outputPath;
        return false;
    }

    double pxPerMmX = static_cast<double>(writer.width()) / stockW;
    double pxPerMmY = static_cast<double>(writer.height()) / stockH;

    // Render each (sheetIndex, backSide) face
    SvgExportOptions cellOpts = opts;
    cellOpts.includeCropMarks = true;
    cellOpts.includeRegistrationMarks = false;
    cellOpts.includeColorBar = false;

    bool firstFace = true;
    for (int s = 0; s < manifest.sheetsRequired; ++s) {
        for (int side = 0; side < 2; ++side) {
            bool isBack = (side == 1);
            bool any = false;
            for (const auto& pl : manifest.placements) {
                if (pl.sheetIndex == s && pl.backSide == isBack) { any = true; break; }
            }
            if (!any) continue;
            if (!firstFace) writer.newPage();
            firstFace = false;

            for (const auto& pl : manifest.placements) {
                if (pl.sheetIndex != s || pl.backSide != isBack) continue;
                if (pl.pageIndex < 0 || static_cast<size_t>(pl.pageIndex) >= doc.pages.size()) continue;
                const auto& pg = doc.pages[static_cast<size_t>(pl.pageIndex)];
                double pw = document::umToMm(pg.boxes.trimBox.w);
                double ph = document::umToMm(pg.boxes.trimBox.h);
                double px = document::umToMm(pl.xUm);
                double py = document::umToMm(pl.yUm);

                std::string svg = pageForQt(doc, static_cast<size_t>(pl.pageIndex), calendar, cellOpts);
                QSvgRenderer renderer(QByteArray(svg.data(), static_cast<int>(svg.size())));
                if (!renderer.isValid()) {
                    errorOut = "Cannot render all artwork on this page.";
                    return false;
                }

                painter.save();
                const double pad = document::umToMm(margin);
                QRectF rect((px - pad) * pxPerMmX, (py - pad) * pxPerMmY,
                            (pw + 2 * pad) * pxPerMmX, (ph + 2 * pad) * pxPerMmY);
                if (pl.rotationDeg == 180) {
                    painter.translate(rect.center());
                    painter.rotate(180.0);
                    painter.translate(-rect.center());
                }
                renderer.render(&painter, rect);
                painter.restore();
            }
        }
    }

    painter.end();
    return true;
}

} // namespace omega::export_engine
