#include "core/cmyk_palettes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace omega::color {
namespace {

uint8_t clampByte(double v) {
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
}

uint8_t clampPct(double v) {
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 100));
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

double linearChannel(uint8_t v) {
    return (v <= 10) ? (static_cast<double>(v) / 3294.6)
                     : std::pow((static_cast<double>(v) / 255.0 + 0.055) / 1.055, 2.4);
}

CmykColor hsvToCmyk(int hDeg, int sPct, int kPct) {
    int hNorm = ((hDeg % 360) + 360) % 360;
    auto comp = [&](int n) -> uint8_t {
        double x = std::fmod(static_cast<double>(hNorm) / 60.0 + n + 12.0, 6.0);
        double f = std::max(0.0, std::min({x, 4.0 - x, 1.0}));
        return clampPct(static_cast<double>(sPct) * f);
    };
    return {comp(0), comp(4), comp(2), clampPct(static_cast<double>(kPct))};
}

void appendBe16(std::string& out, uint16_t v) {
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>(v & 0xFF));
}

void appendBe32(std::string& out, uint32_t v) {
    out.push_back(static_cast<char>((v >> 24) & 0xFF));
    out.push_back(static_cast<char>((v >> 16) & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>(v & 0xFF));
}

void appendBeFloat(std::string& out, float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    appendBe32(out, bits);
}

} // namespace

bool Fogra39Lut::loadFromFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    std::streamsize sz = in.tellg();
    if (sz != static_cast<std::streamsize>(kExpectedBytes)) return false;
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(kExpectedBytes);
    if (!in.read(reinterpret_cast<char*>(buf.data()), sz)) return false;
    lut_ = std::move(buf);
    return true;
}

RgbColor Fogra39Lut::cmykToRgb(const CmykColor& ink) const {
    if (!isLoaded()) {
        double c = ink.c / 100.0;
        double m = ink.m / 100.0;
        double y = ink.y / 100.0;
        double k = ink.k / 100.0;
        return {
            clampByte(255.0 * (1.0 - c) * (1.0 - k)),
            clampByte(255.0 * (1.0 - m) * (1.0 - k)),
            clampByte(255.0 * (1.0 - y) * (1.0 - k))
        };
    }

    double out[3] = {0.0, 0.0, 0.0};
    const double vals[4] = {
        std::clamp(ink.c / 5.0, 0.0, 20.0),
        std::clamp(ink.m / 5.0, 0.0, 20.0),
        std::clamp(ink.y / 5.0, 0.0, 20.0),
        std::clamp(ink.k / 5.0, 0.0, 20.0)
    };
    for (int corner = 0; corner < 16; ++corner) {
        size_t pos = 0;
        double w = 1.0;
        for (int j = 0; j < 4; ++j) {
            double x = vals[j];
            int lo = std::min(19, static_cast<int>(std::floor(x)));
            int b = (corner >> j) & 1;
            pos = 21 * pos + static_cast<size_t>(lo + b);
            w *= b ? (x - lo) : (1.0 - x + lo);
        }
        out[0] += w * lut_[pos * 3 + 0];
        out[1] += w * lut_[pos * 3 + 1];
        out[2] += w * lut_[pos * 3 + 2];
    }
    return {clampByte(out[0]), clampByte(out[1]), clampByte(out[2])};
}

std::string Fogra39Lut::toHex(const CmykColor& c) const {
    return rgbToHex(cmykToRgb(c));
}

RgbColor Fogra39Lut::softProofRgb(const RgbColor& rgb) const {
    CmykColor ink = limitTotalInk(rgbToCmyk(rgb), 300);
    return cmykToRgb(ink);
}

std::string Fogra39Lut::softProofHex(std::string_view hex) const {
    return rgbToHex(softProofRgb(parseHexRgb(hex)));
}

RgbColor parseHexRgb(std::string_view hex, RgbColor fallback) {
    if (!hex.empty() && hex.front() == '#') hex.remove_prefix(1);
    if (hex.size() == 3) {
        int r = hexVal(hex[0]);
        int g = hexVal(hex[1]);
        int b = hexVal(hex[2]);
        if (r >= 0 && g >= 0 && b >= 0) {
            return {static_cast<uint8_t>(r * 17), static_cast<uint8_t>(g * 17), static_cast<uint8_t>(b * 17)};
        }
        return fallback;
    }
    if (hex.size() >= 6) {
        int r1 = hexVal(hex[0]), r2 = hexVal(hex[1]);
        int g1 = hexVal(hex[2]), g2 = hexVal(hex[3]);
        int b1 = hexVal(hex[4]), b2 = hexVal(hex[5]);
        if (r1 >= 0 && r2 >= 0 && g1 >= 0 && g2 >= 0 && b1 >= 0 && b2 >= 0) {
            return {
                static_cast<uint8_t>((r1 << 4) | r2),
                static_cast<uint8_t>((g1 << 4) | g2),
                static_cast<uint8_t>((b1 << 4) | b2)
            };
        }
    }
    return fallback;
}

std::string rgbToHex(const RgbColor& rgb) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", rgb.r, rgb.g, rgb.b);
    return std::string(buf);
}

CmykColor rgbToCmyk(const RgbColor& rgb) {
    double r = rgb.r / 255.0;
    double g = rgb.g / 255.0;
    double b = rgb.b / 255.0;
    double k = 1.0 - std::max({r, g, b});
    if (k >= 0.9999) return {0, 0, 0, 100};
    double c = (1.0 - r - k) / (1.0 - k);
    double m = (1.0 - g - k) / (1.0 - k);
    double y = (1.0 - b - k) / (1.0 - k);
    return {clampPct(c * 100.0), clampPct(m * 100.0), clampPct(y * 100.0), clampPct(k * 100.0)};
}

CmykColor rgbHexToCmyk(std::string_view hex) {
    return rgbToCmyk(parseHexRgb(hex));
}

int totalInkCoverage(const CmykColor& c) {
    return static_cast<int>(c.c) + static_cast<int>(c.m) + static_cast<int>(c.y) + static_cast<int>(c.k);
}

CmykColor limitTotalInk(const CmykColor& c, int maxTac) {
    int sum = totalInkCoverage(c);
    if (sum <= maxTac) return c;
    int cmySum = static_cast<int>(c.c) + static_cast<int>(c.m) + static_cast<int>(c.y);
    int budget = std::max(0, maxTac - static_cast<int>(c.k));
    if (cmySum <= 0) return {0, 0, 0, static_cast<uint8_t>(std::min(static_cast<int>(c.k), maxTac))};
    double scale = static_cast<double>(budget) / static_cast<double>(cmySum);
    return {
        clampPct(c.c * scale),
        clampPct(c.m * scale),
        clampPct(c.y * scale),
        c.k
    };
}

double wcagContrast(const RgbColor& a, const RgbColor& b) {
    double la = 0.2126 * linearChannel(a.r) + 0.7152 * linearChannel(a.g) + 0.0722 * linearChannel(a.b) + 0.05;
    double lb = 0.2126 * linearChannel(b.r) + 0.7152 * linearChannel(b.g) + 0.0722 * linearChannel(b.b) + 0.05;
    double ratio = la / lb;
    return std::max(ratio, 1.0 / ratio);
}

std::vector<std::string> paletteGroups() {
    return {
        "Featured",
        "Festive",
        "Traditional-Indian",
        "Corporate",
        "Luxury",
        "Wedding",
        "Floral",
        "Nature",
        "Minimal",
        "Vibrant",
        "Earthy",
        "Editorial",
        "Dark"
    };
}

namespace {

PrintPalette makeChromaPalette(int idx) {
    static constexpr std::array<const char*, 20> kGroups = {
        "Corporate", "Luxury", "Pastel", "Vibrant", "Minimal",
        "Vintage", "Earthy", "Floral", "Wedding", "Education",
        "Healthcare", "Technology", "Food", "Traditional-Indian", "Dark",
        "Monochrome", "Nature", "Fashion", "Festive", "Editorial"
    };
    static constexpr std::array<int, 20> kSat = {
        80, 65, 34, 100, 23, 52, 60, 48, 42, 82,
        65, 95, 86, 90, 74, 60, 69, 74, 95, 76
    };
    static constexpr std::array<const char*, 8> kFamilies = {
        "Red", "Orange", "Yellow", "Green", "Teal", "Blue", "Purple", "Pink"
    };
    static constexpr std::array<const char*, 20> kAdj = {
        "Amber", "Quiet", "Wild", "Soft", "Velvet", "Misty", "Autumn", "Indigo", "Desert", "Alpine",
        "Silver", "Ocean", "Lunar", "Coral", "Summer", "Willow", "Winter", "Jade", "Ivory", "Midnight"
    };
    static constexpr std::array<const char*, 20> kNoun = {
        "Valley", "Bloom", "Tide", "Sky", "Garden", "Studio", "Ridge", "Clay", "Light", "Coast",
        "Haze", "Meadow", "Rain", "Peak", "Grove", "Shadow", "Stone", "Field", "Lake", "Dawn"
    };

    int g = idx % 20;
    int t = idx / 20;
    int h = (t * 137 + g * 29) % 360;
    bool isDark = (g == 14);
    bool isMono = (g == 15);
    int s = kSat[static_cast<size_t>(g)];

    CmykColor c0 = hsvToCmyk(h, s, 55 + (t % 20));
    CmykColor c1 = hsvToCmyk(h + (isMono ? 0 : 25), s, 22 + (t % 19));
    CmykColor c2 = {0, 0, 0, 100};
    CmykColor c3 = hsvToCmyk(h + (isMono ? 0 : (150 + (t % 61))), std::min(100, s + 14), t % 9);
    CmykColor c4 = hsvToCmyk(h, 3 + (t % 8), 0);
    CmykColor c5 = hsvToCmyk(h, 15 + (t % 21), 2);
    if (isDark) {
        c0 = c4;
        c1 = c5;
        c2 = {0, 0, 0, 0};
        c4 = hsvToCmyk(h, s, 55 + (t % 20));
        c5 = hsvToCmyk(h, s, 22 + (t % 19));
    }

    PrintPalette p;
    p.id = idx + 1;
    p.group = kGroups[static_cast<size_t>(g)];
    p.family = kFamilies[static_cast<size_t>((static_cast<int>(std::lround(h / 45.0))) % 8)];
    p.name = std::string(kAdj[static_cast<size_t>((t + g * 7) % 20)]) + " " +
             kNoun[static_cast<size_t>((t / 20 + g) % 20)];
    p.heading = limitTotalInk(c0);
    p.subheading = limitTotalInk(c1);
    p.bodyText = limitTotalInk(c2);
    p.accent = limitTotalInk(c3);
    p.background = limitTotalInk(c4);
    p.secondaryBg = limitTotalInk(c5);
    return p;
}

std::vector<PrintPalette> signaturePalettes() {
    return {
        {1, "Coastal Dusk", "Corporate", "Teal",
         {97, 66, 45, 48}, {82, 34, 40, 20}, {0, 0, 0, 100}, {0, 73, 85, 0}, {2, 4, 12, 0}, {10, 28, 44, 0}},
        {2, "Rosewood", "Luxury", "Red",
         {42, 92, 58, 48}, {15, 68, 47, 8}, {0, 0, 0, 100}, {0, 40, 33, 0}, {0, 6, 7, 0}, {6, 21, 16, 0}},
        {3, "Forest Canopy", "Nature", "Green",
         {88, 41, 70, 50}, {65, 19, 71, 12}, {0, 0, 0, 100}, {8, 27, 90, 0}, {3, 2, 11, 0}, {29, 10, 37, 0}},
        {4, "Electric Iris", "Vibrant", "Purple",
         {99, 98, 22, 28}, {72, 78, 0, 0}, {0, 0, 0, 100}, {0, 77, 14, 0}, {3, 4, 0, 0}, {25, 26, 0, 0}},
        {5, "Golden Hour", "Festive", "Orange",
         {45, 63, 80, 54}, {12, 70, 93, 10}, {0, 0, 0, 100}, {0, 31, 94, 0}, {0, 4, 14, 0}, {3, 19, 50, 0}},
        {6, "Glacier Bay", "Corporate", "Blue",
         {100, 78, 34, 36}, {90, 43, 4, 0}, {0, 0, 0, 100}, {57, 0, 20, 0}, {4, 0, 0, 0}, {24, 6, 0, 0}}
    };
}

} // namespace

std::vector<PrintPalette> palettesForGroup(const std::string& group, size_t maxCount) {
    auto sig = signaturePalettes();
    std::vector<PrintPalette> out;
    if (group == "Featured" || group.empty()) {
        for (const auto& p : sig) out.push_back(p);
        for (int i = 6; out.size() < maxCount && i < 200; ++i) {
            if ((i % 20) == 13 || (i % 20) == 18 || (i % 20) == 0 || (i % 20) == 1) {
                out.push_back(makeChromaPalette(i));
            }
        }
        return out;
    }

    for (const auto& p : sig) {
        if (p.group == group) out.push_back(p);
    }
    for (int i = 6; out.size() < maxCount && i < 10000; ++i) {
        PrintPalette p = makeChromaPalette(i);
        if (p.group == group) out.push_back(std::move(p));
    }
    return out;
}

std::string exportPaletteAse(const PrintPalette& pal) {
    // Valid Adobe Swatch Exchange (ASE) v1.0 binary with 6 CMYK process swatches.
    struct Swatch { const char* name; CmykColor ink; };
    const std::array<Swatch, 6> swatches = {{
        {"Heading", pal.heading},
        {"Subheading", pal.subheading},
        {"Body text", pal.bodyText},
        {"Accent", pal.accent},
        {"Background", pal.background},
        {"Secondary background", pal.secondaryBg}
    }};

    std::string out;
    out.reserve(512);
    out += "ASEF";
    appendBe16(out, 1); // major version
    appendBe16(out, 0); // minor version
    appendBe32(out, static_cast<uint32_t>(swatches.size()));

    for (const auto& sw : swatches) {
        std::string fullName = pal.name + " - " + sw.name;
        std::string block;
        uint16_t nameLen = static_cast<uint16_t>(fullName.size() + 1);
        appendBe16(block, nameLen);
        for (unsigned char ch : fullName) {
            appendBe16(block, static_cast<uint16_t>(ch));
        }
        appendBe16(block, 0); // UTF-16BE null terminator
        block += "CMYK";
        appendBeFloat(block, static_cast<float>(sw.ink.c / 100.0));
        appendBeFloat(block, static_cast<float>(sw.ink.m / 100.0));
        appendBeFloat(block, static_cast<float>(sw.ink.y / 100.0));
        appendBeFloat(block, static_cast<float>(sw.ink.k / 100.0));
        appendBe16(block, 2); // Normal process color

        appendBe16(out, 0x0001); // Color entry block
        appendBe32(out, static_cast<uint32_t>(block.size()));
        out += block;
    }
    return out;
}

} // namespace omega::color
