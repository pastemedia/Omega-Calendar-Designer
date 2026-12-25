#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace omega::export_engine {

// TrueType SFNT parser and PDF /Type0 (/CIDFontType2 + /Identity-H) embedder.
// Uses HarfBuzz (when OMEGA_HAS_HARFBUZZ is defined) for accurate GSUB/GPOS Indic & Meitei Mayek
// shaping, zlib /FontFile2 embedding, and multi-codepoint chunked /ToUnicode CMaps.
struct ShapedPdfGlyph {
    uint16_t gid = 0;
    double xAdvance1000 = 0.0;
    double xOffset1000 = 0.0;
    double yOffset1000 = 0.0;
};

class TtfFont {
public:
    TtfFont() = default;
    ~TtfFont();
    TtfFont(const TtfFont&) = delete;
    TtfFont& operator=(const TtfFont&) = delete;
    TtfFont(TtfFont&& other) noexcept;
    TtfFont& operator=(TtfFont&& other) noexcept;

    static bool isHarfBuzzEnabled();

    bool loadFromFile(const std::string& path, const std::string& pdfBaseName);
    bool isLoaded() const { return loaded_; }
    const std::string& baseName() const { return baseName_; }

    uint16_t glyphForCodepoint(uint32_t cp) const;
    int advanceWidth1000(uint16_t gid) const;

    // Shapes a UTF-8 run using HarfBuzz (if available) or built-in Bengali visual ordering.
    // scriptTag: "mtei", "beng", "deva", or "" (auto-detect).
    std::vector<ShapedPdfGlyph> shapeUtf8Run(
        std::string_view utf8,
        const std::string& scriptTag,
        double& widthUnitsOut,
        bool recordUsage = true
    );

    // Encodes a UTF-8 run into a PDF hex string "<XXXX...>" of 16-bit glyph IDs,
    // records used glyph->codepoint mappings, and adds width in 1/1000 em units.
    std::string encodeUtf8RunToHex(std::string_view utf8, double& widthUnitsOut);
    double measureUtf8RunUnits(std::string_view utf8) const;

    bool hasUsedGlyphs() const { return !usedGidToUnicodeSeq_.empty() || !usedGidWidth1000_.empty(); }

    // Emits /FontFile2, /FontDescriptor, /CIDFontType2, /ToUnicode, and /Type0 PDF objects
    // into `objects` and returns the 1-based PDF object ID of the /Type0 font dictionary.
    int emitPdfObjects(std::vector<std::string>& objects) const;

private:
    bool parseTables();
    void initHarfBuzz();
    void releaseHarfBuzz();

    bool loaded_ = false;
    std::string baseName_;
    std::string rawBytes_;

    uint16_t unitsPerEm_ = 1000;
    int16_t xMin_ = 0;
    int16_t yMin_ = -250;
    int16_t xMax_ = 1000;
    int16_t yMax_ = 900;
    int16_t ascent_ = 800;
    int16_t descent_ = -200;
    uint16_t numGlyphs_ = 0;
    uint16_t numberOfHMetrics_ = 0;

    std::vector<uint16_t> advanceWidths_;
    std::map<uint32_t, uint16_t> cmap_;
    std::map<uint16_t, std::vector<uint32_t>> usedGidToUnicodeSeq_;
    std::map<uint16_t, int> usedGidWidth1000_;

    void* hbBlob_ = nullptr;
    void* hbFace_ = nullptr;
    void* hbFont_ = nullptr;
    mutable void* hbBuffer_ = nullptr;
};

// Resolves a bundled font file path across preferred path, app resource dirs, and Linux Noto path.
std::string resolveBundledFontPath(const std::string& fileName, const std::string& preferredPath = "");

} // namespace omega::export_engine
