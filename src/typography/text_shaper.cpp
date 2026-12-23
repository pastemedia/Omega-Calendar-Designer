#include "typography/text_shaper.hpp"

#include <QFontMetricsF>
#include <QTextLayout>
#include <algorithm>
#include <cmath>

namespace omega::typography {

ShapedSummary TextShaper::measureText(const QString& text, const QFont& font) {
    ShapedSummary out;
    if (text.isEmpty()) return out;

    QTextLayout layout(text, font);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    if (line.isValid()) {
        line.setLineWidth(100000.0);
        out.advanceWidth = line.naturalTextWidth();
        out.height = line.height();
        auto runs = line.glyphRuns();
        out.glyphRunCount = static_cast<int>(runs.size());
        for (const auto& run : runs) {
            for (quint32 gid : run.glyphIndexes()) {
                if (gid == 0) {
                    out.hasMissingGlyphHint = true;
                    break;
                }
            }
            if (out.hasMissingGlyphHint) break;
        }
    }
    layout.endLayout();
    return out;
}

QStringList TextShaper::bilingualFallbackFamilies() {
    return {
        "Noto Sans",
        "Noto Sans Meetei Mayek",
        "Noto Sans Bengali",
        "Noto Sans Devanagari",
        "DejaVu Sans",
        "Sans Serif"
    };
}

QFont TextShaper::makeBilingualFont(
    const QString& primaryFamily,
    double pixelSize,
    bool bold,
    bool italic,
    double letterSpacingPercent
) {
    QStringList fams;
    if (!primaryFamily.trimmed().isEmpty()) {
        fams.push_back(primaryFamily.trimmed());
    }
    for (const auto& fb : bilingualFallbackFamilies()) {
        if (!fams.contains(fb, Qt::CaseInsensitive)) {
            fams.push_back(fb);
        }
    }
    QFont f;
    f.setFamilies(fams);
    f.setPixelSize(std::max(1, static_cast<int>(std::round(pixelSize))));
    f.setBold(bold);
    f.setItalic(italic);
    f.setStyleStrategy(QFont::PreferAntialias);
    if (std::abs(letterSpacingPercent) > 0.05) {
        f.setLetterSpacing(QFont::PercentageSpacing, 100.0 + letterSpacingPercent);
    }
    return f;
}

QFont TextShaper::fitFontToWidth(
    const QString& text,
    const QFont& baseFont,
    double maxWidthPx,
    double minPixelSize
) {
    QFont f = baseFont;
    if (text.isEmpty() || maxWidthPx <= 2.0) return f;

    double size = std::max(minPixelSize, static_cast<double>(std::max(1, f.pixelSize())));
    f.setPixelSize(static_cast<int>(std::round(size)));
    for (int iter = 0; iter < 12; ++iter) {
        ShapedSummary s = measureText(text, f);
        if (s.advanceWidth <= maxWidthPx || size <= minPixelSize) break;
        double ratio = maxWidthPx / std::max(1.0, s.advanceWidth);
        double next = std::max(minPixelSize, size * std::min(0.95, ratio));
        if (std::abs(next - size) < 0.4) break;
        size = next;
        f.setPixelSize(static_cast<int>(std::floor(size)));
    }
    return f;
}

double TextShaper::opticalTopOffset(const QFont& font, double boxHeightPx) {
    QFontMetricsF fm(font);
    double totalH = fm.ascent() + fm.descent();
    return std::max(0.0, (boxHeightPx - totalH) * 0.5);
}

bool TextShaper::containsIndicOrMeitei(const QString& text) {
    for (QChar ch : text) {
        ushort u = ch.unicode();
        // Bengali (0980..09FF), Devanagari (0900..097F), Meitei Mayek (ABC0..ABFF, AAE0..AAFF)
        if ((u >= 0x0900 && u <= 0x09FF) || (u >= 0xAAE0 && u <= 0xAAFF) || (u >= 0xABC0 && u <= 0xABFF)) {
            return true;
        }
    }
    return false;
}

} // namespace omega::typography
