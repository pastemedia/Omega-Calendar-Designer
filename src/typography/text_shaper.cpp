#include "typography/text_shaper.hpp"

#include <QTextLayout>

namespace omega::typography {

ShapedSummary TextShaper::measureText(const QString& text, const QFont& font) {
    ShapedSummary out;
    QTextLayout layout(text, font);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    if (line.isValid()) {
        line.setLineWidth(100000.0);
        out.advanceWidth = line.naturalTextWidth();
        out.glyphRunCount = static_cast<int>(line.glyphRuns().size());
    }
    layout.endLayout();
    return out;
}

} // namespace omega::typography
