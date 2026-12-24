#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace omega::color {

struct CmykColor {
    uint8_t c = 0; // 0..100
    uint8_t m = 0; // 0..100
    uint8_t y = 0; // 0..100
    uint8_t k = 0; // 0..100
};

struct RgbColor {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

struct PrintPalette {
    int id = 0;
    std::string name;
    std::string group;
    std::string family;
    CmykColor heading;
    CmykColor subheading;
    CmykColor bodyText;
    CmykColor accent;
    CmykColor background;
    CmykColor secondaryBg;
};

class Fogra39Lut {
public:
    static constexpr size_t kExpectedBytes = 583443; // 21^4 * 3

    bool loadFromFile(const std::string& path);
    bool isLoaded() const { return lut_.size() == kExpectedBytes; }

    RgbColor cmykToRgb(const CmykColor& c) const;
    std::string toHex(const CmykColor& c) const;

    // Soft-proof an RGB color: RGB -> CMYK -> TAC cap (300%, preserving K) -> FOGRA39L RGB
    RgbColor softProofRgb(const RgbColor& rgb) const;
    std::string softProofHex(std::string_view hex) const;

private:
    std::vector<uint8_t> lut_;
};

RgbColor parseHexRgb(std::string_view hex, RgbColor fallback = {15, 23, 42});
std::string rgbToHex(const RgbColor& rgb);
CmykColor rgbToCmyk(const RgbColor& rgb);
CmykColor rgbHexToCmyk(std::string_view hex);
int totalInkCoverage(const CmykColor& c);
CmykColor limitTotalInk(const CmykColor& c, int maxTac = 300);
double wcagContrast(const RgbColor& a, const RgbColor& b);

std::vector<std::string> paletteGroups();
std::vector<PrintPalette> palettesForGroup(const std::string& group, size_t maxCount = 36);
std::string exportPaletteAse(const PrintPalette& pal);

} // namespace omega::color
