#pragma once

#include <QFont>
#include <QString>

namespace omega::typography {

struct ShapedSummary {
    int glyphRunCount = 0;
    double advanceWidth = 0.0;
    bool hasMissingGlyphHint = false;
};

class TextShaper {
public:
    // Uses Qt / HarfBuzz shaping for Latin, Meitei Mayek, Bengali, and Devanagari parity.
    static ShapedSummary measureText(const QString& text, const QFont& font);
};

} // namespace omega::typography
