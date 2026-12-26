#pragma once

#include "document/document_model.hpp"
#include <algorithm>
#include <cmath>

namespace omega::export_engine {

// Position the full image behind a frame after the percentage crop. Match the
// canvas order: crop source pixels, scale to cover, center, then clip to frame.
struct ImagePlacement {
    double x, y, width, height;
};

inline ImagePlacement placeImage(const document::DocObject& image, double x, double y,
                                 double w, double h, int pixelsWide, int pixelsHigh) {
    if (w <= 0 || h <= 0 || pixelsWide <= 0 || pixelsHigh <= 0) return {x, y, w, h};
    auto crop = [&](const char* name) {
        auto it = image.metadata.find(name);
        if (it == image.metadata.end()) return 0.0;
        try {
            double value = std::stod(it->second);
            return std::isfinite(value) ? std::clamp(value, 0.0, 45.0) : 0.0;
        } catch (...) {
            return 0.0;
        }
    };
    const double left = crop("cropLeft"), top = crop("cropTop");
    const int sx = int(pixelsWide * (left / 100.0));
    const int sy = int(pixelsHigh * (top / 100.0));
    const int sw = std::max(1, int(pixelsWide * (1.0 - (left + crop("cropRight")) / 100.0)));
    const int sh = std::max(1, int(pixelsHigh * (1.0 - (top + crop("cropBottom")) / 100.0)));
    const double scale = std::max(w / sw, h / sh);
    return {x + (w - sw * scale) / 2 - sx * scale,
            y + (h - sh * scale) / 2 - sy * scale,
            pixelsWide * scale, pixelsHigh * scale};
}

} // namespace omega::export_engine
