#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace omega::document {

// Integer micrometres for exact physical geometry (1 mm = 1000 um, 1 in = 25400 um).
using Micrometre = int64_t;

inline constexpr Micrometre mmToUm(double mm) {
    return static_cast<Micrometre>(mm * 1000.0 + (mm >= 0 ? 0.5 : -0.5));
}
inline constexpr Micrometre inchToUm(double inches) {
    return static_cast<Micrometre>(inches * 25400.0 + (inches >= 0 ? 0.5 : -0.5));
}
inline constexpr Micrometre ptToUm(double pt) {
    return static_cast<Micrometre>(pt * (25400.0 / 72.0) + (pt >= 0 ? 0.5 : -0.5));
}
inline constexpr double umToMm(Micrometre um) { return static_cast<double>(um) / 1000.0; }
inline constexpr double umToInch(Micrometre um) { return static_cast<double>(um) / 25400.0; }

struct RectUm {
    Micrometre x = 0;
    Micrometre y = 0;
    Micrometre w = 0;
    Micrometre h = 0;

    bool isValid() const { return w > 0 && h > 0; }
    bool contains(const RectUm& inner) const {
        return inner.x >= x && inner.y >= y &&
               (inner.x + inner.w) <= (x + w) &&
               (inner.y + inner.h) <= (y + h);
    }
};

struct PageBoxes {
    RectUm trimBox;
    Micrometre bleedUm = mmToUm(3.0);
    Micrometre safeUm = mmToUm(5.0);
    Micrometre bindingClearanceUm = mmToUm(12.0);
    std::string bindingEdge = "top"; // "top", "left", "none"

    RectUm bleedBox() const {
        return {trimBox.x - bleedUm, trimBox.y - bleedUm,
                trimBox.w + 2 * bleedUm, trimBox.h + 2 * bleedUm};
    }
    RectUm safeBox() const {
        return {trimBox.x + safeUm, trimBox.y + safeUm,
                trimBox.w - 2 * safeUm, trimBox.h - 2 * safeUm};
    }
};

enum class ProductType {
    Wall,
    Desk,
    Annual,
    Quarterly,
    Dual
};

struct ProductPreset {
    std::string id;
    std::string name;
    ProductType type = ProductType::Wall;
    Micrometre trimWidthUm = mmToUm(297.0);
    Micrometre trimHeightUm = mmToUm(420.0);
    Micrometre bleedUm = mmToUm(3.0);
    Micrometre safeUm = mmToUm(5.0);
    int defaultPageCount = 13;
    std::string defaultBinding = "top-wire-o";
};

inline std::vector<ProductPreset> builtInProductPresets() {
    return {
        {"wall-a4", "Wall Calendar A4", ProductType::Wall, mmToUm(210), mmToUm(297), mmToUm(3), mmToUm(5), 13, "top-wire-o"},
        {"wall-a3", "Wall Calendar A3", ProductType::Wall, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(5), 13, "top-wire-o"},
        {"wall-a2", "Wall Calendar A2", ProductType::Wall, mmToUm(420), mmToUm(594), mmToUm(3), mmToUm(8), 13, "rim"},
        {"wall-17x24", "Wall Calendar 17x24 in", ProductType::Wall, inchToUm(17), inchToUm(24), mmToUm(3), mmToUm(8), 13, "rim"},
        {"wall-20x30", "Wall Calendar 20x30 in", ProductType::Wall, inchToUm(20), inchToUm(30), mmToUm(3), mmToUm(10), 13, "rim"},
        {"wall-special-demy", "Wall Special Demy (17.5×24.75 in)", ProductType::Wall, inchToUm(17.5), inchToUm(24.75), mmToUm(3), mmToUm(8), 13, "rim"},
        {"desk-9.55x6.5", "Desk Table Top 9.55×6.5 in (Omega)", ProductType::Desk, inchToUm(9.55), inchToUm(6.5), mmToUm(3), mmToUm(5), 13, "top-wire-o-tent"},
        {"desk-6x4", "Desk Calendar 6x4 in", ProductType::Desk, inchToUm(6), inchToUm(4), mmToUm(3), mmToUm(4), 14, "top-wire-o-tent"},
        {"desk-8x6", "Desk Calendar 8x6 in", ProductType::Desk, inchToUm(8), inchToUm(6), mmToUm(3), mmToUm(5), 14, "top-wire-o-tent"},
        {"desk-10x5", "Desk Calendar 10x5 in", ProductType::Desk, inchToUm(10), inchToUm(5), mmToUm(3), mmToUm(5), 14, "top-wire-o-tent"},
        {"desk-10x8", "Desk Calendar 10x8 in", ProductType::Desk, inchToUm(10), inchToUm(8), mmToUm(3), mmToUm(5), 14, "top-wire-o-tent"},
        {"desk-a5-land", "Desk Calendar A5 Landscape", ProductType::Desk, mmToUm(210), mmToUm(148), mmToUm(3), mmToUm(5), 14, "top-wire-o-tent"},
        {"annual-1sheet", "Annual 12-Month Poster (A3)", ProductType::Annual, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(6), 1, "none"},
        {"annual-dc-single", "Annual DC Single Mount (19×29 in)", ProductType::Annual, inchToUm(19.0), inchToUm(29.0), mmToUm(3), mmToUm(8), 1, "rim"},
        {"annual-dc-19.3x28.5", "Annual DC Hospital/Org (19.3×28.5 in)", ProductType::Annual, inchToUm(19.3), inchToUm(28.5), mmToUm(3), mmToUm(8), 1, "rim"},
        {"annual-demy-17x22", "Annual Demy Institute (17×22 in)", ProductType::Annual, inchToUm(17.0), inchToUm(22.0), mmToUm(3), mmToUm(8), 1, "rim"},
        {"quarterly-panel", "Quarterly 3-Month Panel (A3)", ProductType::Quarterly, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(6), 4, "top-wire-o"},
        {"slim-4sheet-9.5x19.5", "Tall Slim 4-Sheet Bilingual (9.5×19.5 in)", ProductType::Quarterly, inchToUm(9.5), inchToUm(19.5), mmToUm(3), mmToUm(5), 4, "top-wire-o"},
        {"slim-3sheet-9.7x19.5", "Tall Slim 3-Sheet Almanac (9.7×19.5 in)", ProductType::Quarterly, inchToUm(9.7), inchToUm(19.5), mmToUm(3), mmToUm(5), 3, "rim"}
    };
}

} // namespace omega::document
