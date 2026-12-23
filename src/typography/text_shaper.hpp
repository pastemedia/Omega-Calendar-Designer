#pragma once

#include <QFont>
#include <QString>
#include <QStringList>

namespace omega::typography {

struct ShapedSummary {
    int glyphRunCount = 0;
    double advanceWidth = 0.0;
    double height = 0.0;
    bool hasMissingGlyphHint = false;
};

class TextShaper {
public:
    // Uses Qt / HarfBuzz shaping for Latin, Meitei Mayek, Bengali, and Devanagari parity.
    static ShapedSummary measureText(const QString& text, const QFont& font);

    // Returns ordered font fallback families for reliable mixed-script shaping.
    static QStringList bilingualFallbackFamilies();

    // Builds a script-aware QFont with fallback list and optional tracking.
    static QFont makeBilingualFont(
        const QString& primaryFamily,
        double pixelSize,
        bool bold = false,
        bool italic = false,
        double letterSpacingPercent = 0.0
    );

    // Optically shrinks font pixel size until text fits within maxWidthPx (never below minPixelSize).
    static QFont fitFontToWidth(
        const QString& text,
        const QFont& baseFont,
        double maxWidthPx,
        double minPixelSize = 6.0
    );

    // Computes optical Y position to vertically center mixed Indic/Meitei/Latin text inside boxHeightPx.
    static double opticalTopOffset(const QFont& font, double boxHeightPx);

    // Detects whether any character in text belongs to Meitei Mayek or Bengali Unicode blocks.
    static bool containsIndicOrMeitei(const QString& text);
};

} // namespace omega::typography
