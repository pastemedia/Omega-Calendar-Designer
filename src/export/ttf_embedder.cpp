#include "export/ttf_embedder.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <zlib.h>

#ifdef OMEGA_HAS_HARFBUZZ
#include <hb.h>
#endif

namespace omega::export_engine {
namespace {

uint16_t readU16BE(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

int16_t readI16BE(const uint8_t* p) {
    return static_cast<int16_t>(readU16BE(p));
}

uint32_t readU32BE(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

std::string deflateBytes(const std::string& input) {
    uLongf destLen = compressBound(static_cast<uLong>(input.size()));
    std::string out(destLen, '\0');
    if (compress2(reinterpret_cast<Bytef*>(out.data()), &destLen,
                  reinterpret_cast<const Bytef*>(input.data()),
                  static_cast<uLong>(input.size()), Z_DEFAULT_COMPRESSION) != Z_OK) {
        return "";
    }
    out.resize(destLen);
    return out;
}

uint32_t decodeNextUtf8(std::string_view s, size_t& i) {
    if (i >= s.size()) return 0;
    uint8_t c0 = static_cast<uint8_t>(s[i]);
    if (c0 < 0x80) { ++i; return c0; }
    if ((c0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        if ((c1 & 0xC0) == 0x80) {
            i += 2;
            return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu);
        }
    }
    if ((c0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        uint8_t c2 = static_cast<uint8_t>(s[i + 2]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            i += 3;
            return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
        }
    }
    if ((c0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        uint8_t c2 = static_cast<uint8_t>(s[i + 2]);
        uint8_t c3 = static_cast<uint8_t>(s[i + 3]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
            i += 4;
            return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
        }
    }
    ++i;
    return '?';
}

struct TableSpan {
    size_t offset = 0;
    size_t length = 0;
};

} // namespace

TtfFont::~TtfFont() {
    releaseHarfBuzz();
}

TtfFont::TtfFont(TtfFont&& other) noexcept
    : loaded_(other.loaded_),
      baseName_(std::move(other.baseName_)),
      rawBytes_(std::move(other.rawBytes_)),
      unitsPerEm_(other.unitsPerEm_),
      xMin_(other.xMin_),
      yMin_(other.yMin_),
      xMax_(other.xMax_),
      yMax_(other.yMax_),
      ascent_(other.ascent_),
      descent_(other.descent_),
      numGlyphs_(other.numGlyphs_),
      numberOfHMetrics_(other.numberOfHMetrics_),
      advanceWidths_(std::move(other.advanceWidths_)),
      cmap_(std::move(other.cmap_)),
      usedGidToUnicodeSeq_(std::move(other.usedGidToUnicodeSeq_)),
      usedGidWidth1000_(std::move(other.usedGidWidth1000_)),
      hbBlob_(other.hbBlob_),
      hbFace_(other.hbFace_),
      hbFont_(other.hbFont_),
      hbBuffer_(other.hbBuffer_) {
    other.loaded_ = false;
    other.hbBlob_ = nullptr;
    other.hbFace_ = nullptr;
    other.hbFont_ = nullptr;
    other.hbBuffer_ = nullptr;
    // Recreate HarfBuzz blob/face/font only if needed when rawBytes_ moved buffer changes?
    // std::string move keeps buffer pointer for heap strings; to be SSO-safe, reinit if loaded.
    if (loaded_ && hbFont_) {
        releaseHarfBuzz();
        initHarfBuzz();
    }
}

TtfFont& TtfFont::operator=(TtfFont&& other) noexcept {
    if (this == &other) return *this;
    releaseHarfBuzz();
    loaded_ = other.loaded_;
    baseName_ = std::move(other.baseName_);
    rawBytes_ = std::move(other.rawBytes_);
    unitsPerEm_ = other.unitsPerEm_;
    xMin_ = other.xMin_;
    yMin_ = other.yMin_;
    xMax_ = other.xMax_;
    yMax_ = other.yMax_;
    ascent_ = other.ascent_;
    descent_ = other.descent_;
    numGlyphs_ = other.numGlyphs_;
    numberOfHMetrics_ = other.numberOfHMetrics_;
    advanceWidths_ = std::move(other.advanceWidths_);
    cmap_ = std::move(other.cmap_);
    usedGidToUnicodeSeq_ = std::move(other.usedGidToUnicodeSeq_);
    usedGidWidth1000_ = std::move(other.usedGidWidth1000_);
    hbBlob_ = other.hbBlob_;
    hbFace_ = other.hbFace_;
    hbFont_ = other.hbFont_;
    hbBuffer_ = other.hbBuffer_;
    other.loaded_ = false;
    other.hbBlob_ = nullptr;
    other.hbFace_ = nullptr;
    other.hbFont_ = nullptr;
    other.hbBuffer_ = nullptr;
    if (loaded_ && hbFont_) {
        releaseHarfBuzz();
        initHarfBuzz();
    }
    return *this;
}

bool TtfFont::isHarfBuzzEnabled() {
#ifdef OMEGA_HAS_HARFBUZZ
    return true;
#else
    return false;
#endif
}

void TtfFont::releaseHarfBuzz() {
#ifdef OMEGA_HAS_HARFBUZZ
    if (hbBuffer_) {
        hb_buffer_destroy(static_cast<hb_buffer_t*>(hbBuffer_));
        hbBuffer_ = nullptr;
    }
    if (hbFont_) {
        hb_font_destroy(static_cast<hb_font_t*>(hbFont_));
        hbFont_ = nullptr;
    }
    if (hbFace_) {
        hb_face_destroy(static_cast<hb_face_t*>(hbFace_));
        hbFace_ = nullptr;
    }
    if (hbBlob_) {
        hb_blob_destroy(static_cast<hb_blob_t*>(hbBlob_));
        hbBlob_ = nullptr;
    }
#else
    hbBuffer_ = nullptr;
    hbFont_ = nullptr;
    hbFace_ = nullptr;
    hbBlob_ = nullptr;
#endif
}

void TtfFont::initHarfBuzz() {
    releaseHarfBuzz();
#ifdef OMEGA_HAS_HARFBUZZ
    if (rawBytes_.empty() || unitsPerEm_ == 0) return;
    hb_blob_t* blob = hb_blob_create(
        rawBytes_.data(),
        static_cast<unsigned int>(rawBytes_.size()),
        HB_MEMORY_MODE_READONLY,
        nullptr,
        nullptr
    );
    if (!blob) return;
    hb_face_t* face = hb_face_create(blob, 0);
    if (!face) {
        hb_blob_destroy(blob);
        return;
    }
    hb_font_t* font = hb_font_create(face);
    if (!font) {
        hb_face_destroy(face);
        hb_blob_destroy(blob);
        return;
    }
    hb_font_set_scale(font, unitsPerEm_, unitsPerEm_);
    hbBlob_ = blob;
    hbFace_ = face;
    hbFont_ = font;
    hbBuffer_ = hb_buffer_create();
#endif
}

bool TtfFont::loadFromFile(const std::string& path, const std::string& pdfBaseName) {
    releaseHarfBuzz();
    loaded_ = false;
    rawBytes_.clear();
    advanceWidths_.clear();
    cmap_.clear();
    usedGidToUnicodeSeq_.clear();
    usedGidWidth1000_.clear();
    baseName_ = pdfBaseName;

    if (path.empty()) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    rawBytes_.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (rawBytes_.size() < 64) return false;

    loaded_ = parseTables();
    if (loaded_) {
        initHarfBuzz();
    }
    return loaded_;
}

bool TtfFont::parseTables() {
    const auto* d = reinterpret_cast<const uint8_t*>(rawBytes_.data());
    const size_t n = rawBytes_.size();
    if (n < 12) return false;

    uint32_t sfntVer = readU32BE(d);
    if (sfntVer != 0x00010000u && sfntVer != 0x74727565u /* 'true' */) {
        return false; // Require TrueType outlines for /FontFile2 /CIDFontType2
    }
    uint16_t numTables = readU16BE(d + 4);
    if (12 + static_cast<size_t>(numTables) * 16 > n) return false;

    std::map<std::string, TableSpan> tables;
    for (uint16_t t = 0; t < numTables; ++t) {
        size_t pos = 12 + static_cast<size_t>(t) * 16;
        std::string tag(reinterpret_cast<const char*>(d + pos), 4);
        size_t off = readU32BE(d + pos + 8);
        size_t len = readU32BE(d + pos + 12);
        if (off + len <= n) {
            tables[tag] = {off, len};
        }
    }

    // 1. head
    auto itHead = tables.find("head");
    if (itHead == tables.end() || itHead->second.length < 54) return false;
    const uint8_t* head = d + itHead->second.offset;
    unitsPerEm_ = readU16BE(head + 18);
    if (unitsPerEm_ == 0) return false;
    xMin_ = readI16BE(head + 36);
    yMin_ = readI16BE(head + 38);
    xMax_ = readI16BE(head + 40);
    yMax_ = readI16BE(head + 42);

    // 2. hhea
    auto itHhea = tables.find("hhea");
    if (itHhea == tables.end() || itHhea->second.length < 36) return false;
    const uint8_t* hhea = d + itHhea->second.offset;
    ascent_ = readI16BE(hhea + 4);
    descent_ = readI16BE(hhea + 6);
    numberOfHMetrics_ = readU16BE(hhea + 34);

    // 3. maxp
    auto itMaxp = tables.find("maxp");
    if (itMaxp == tables.end() || itMaxp->second.length < 6) return false;
    numGlyphs_ = readU16BE(d + itMaxp->second.offset + 4);
    if (numGlyphs_ == 0 || numberOfHMetrics_ == 0) return false;

    // 4. hmtx
    auto itHmtx = tables.find("hmtx");
    if (itHmtx == tables.end() || itHmtx->second.length < static_cast<size_t>(numberOfHMetrics_) * 4) return false;
    const uint8_t* hmtx = d + itHmtx->second.offset;
    advanceWidths_.resize(numberOfHMetrics_);
    for (uint16_t i = 0; i < numberOfHMetrics_; ++i) {
        advanceWidths_[i] = readU16BE(hmtx + static_cast<size_t>(i) * 4);
    }

    // 5. cmap (prefer Unicode format 12, then format 4)
    auto itCmap = tables.find("cmap");
    if (itCmap == tables.end() || itCmap->second.length < 4) return false;
    const uint8_t* cmap = d + itCmap->second.offset;
    size_t cmapLen = itCmap->second.length;
    uint16_t encCount = readU16BE(cmap + 2);
    if (4 + static_cast<size_t>(encCount) * 8 > cmapLen) return false;

    size_t bestOff4 = 0;
    size_t bestOff12 = 0;
    for (uint16_t i = 0; i < encCount; ++i) {
        size_t pos = 4 + static_cast<size_t>(i) * 8;
        uint16_t platId = readU16BE(cmap + pos);
        uint16_t encId = readU16BE(cmap + pos + 2);
        size_t subOff = readU32BE(cmap + pos + 4);
        if (subOff + 4 > cmapLen) continue;
        bool isUnicode = (platId == 0) || (platId == 3 && (encId == 1 || encId == 10));
        if (!isUnicode) continue;
        uint16_t fmt = readU16BE(cmap + subOff);
        if (fmt == 12 && subOff + 16 <= cmapLen && (bestOff12 == 0 || (platId == 3 && encId == 10))) {
            bestOff12 = subOff;
        } else if (fmt == 4 && subOff + 16 <= cmapLen && (bestOff4 == 0 || (platId == 3 && encId == 1))) {
            bestOff4 = subOff;
        }
    }

    if (bestOff12 != 0) {
        const uint8_t* sub = cmap + bestOff12;
        size_t rem = cmapLen - bestOff12;
        if (rem >= 16) {
            uint32_t numGroups = readU32BE(sub + 12);
            if (16 + static_cast<size_t>(numGroups) * 12 <= rem) {
                for (uint32_t g = 0; g < numGroups; ++g) {
                    size_t gp = 16 + static_cast<size_t>(g) * 12;
                    uint32_t startCp = readU32BE(sub + gp);
                    uint32_t endCp = readU32BE(sub + gp + 4);
                    uint32_t startGid = readU32BE(sub + gp + 8);
                    if (endCp < startCp || endCp - startCp > 65535u) continue;
                    for (uint32_t cp = startCp; cp <= endCp; ++cp) {
                        uint32_t gid = startGid + (cp - startCp);
                        if (gid > 0 && gid < numGlyphs_) {
                            cmap_[cp] = static_cast<uint16_t>(gid);
                        }
                    }
                }
            }
        }
    }

    if (cmap_.empty() && bestOff4 != 0) {
        const uint8_t* sub = cmap + bestOff4;
        size_t rem = cmapLen - bestOff4;
        uint16_t segCountX2 = readU16BE(sub + 6);
        uint16_t segCount = static_cast<uint16_t>(segCountX2 / 2);
        size_t endCodesOff = 14;
        size_t startCodesOff = endCodesOff + segCountX2 + 2;
        size_t idDeltaOff = startCodesOff + segCountX2;
        size_t idRangeOffStart = idDeltaOff + segCountX2;
        if (idRangeOffStart + segCountX2 <= rem) {
            for (uint16_t i = 0; i < segCount; ++i) {
                uint16_t endCode = readU16BE(sub + endCodesOff + static_cast<size_t>(i) * 2);
                uint16_t startCode = readU16BE(sub + startCodesOff + static_cast<size_t>(i) * 2);
                int16_t idDelta = readI16BE(sub + idDeltaOff + static_cast<size_t>(i) * 2);
                size_t entryPos = idRangeOffStart + static_cast<size_t>(i) * 2;
                uint16_t idRangeOffset = readU16BE(sub + entryPos);
                if (startCode == 0xFFFFu && endCode == 0xFFFFu) break;
                if (endCode < startCode) continue;
                for (uint32_t cp = startCode; cp <= endCode; ++cp) {
                    uint16_t gid = 0;
                    if (idRangeOffset == 0) {
                        gid = static_cast<uint16_t>((static_cast<int32_t>(cp) + idDelta) & 0xFFFF);
                    } else {
                        size_t glyphAddr = entryPos + idRangeOffset + 2 * static_cast<size_t>(cp - startCode);
                        if (glyphAddr + 2 <= rem) {
                            uint16_t rawGid = readU16BE(sub + glyphAddr);
                            if (rawGid != 0) {
                                gid = static_cast<uint16_t>((static_cast<int32_t>(rawGid) + idDelta) & 0xFFFF);
                            }
                        }
                    }
                    if (gid > 0 && gid < numGlyphs_) {
                        cmap_[cp] = gid;
                    }
                }
            }
        }
    }

    return !cmap_.empty();
}

uint16_t TtfFont::glyphForCodepoint(uint32_t cp) const {
    auto it = cmap_.find(cp);
    return (it != cmap_.end()) ? it->second : 0;
}

int TtfFont::advanceWidth1000(uint16_t gid) const {
    if (advanceWidths_.empty() || unitsPerEm_ == 0) return 600;
    size_t idx = std::min<size_t>(gid, advanceWidths_.size() - 1);
    return static_cast<int>(
        (static_cast<int64_t>(advanceWidths_[idx]) * 1000) / unitsPerEm_);
}

namespace {
bool isBengaliConsonant(uint32_t cp) {
    return (cp >= 0x0995u && cp <= 0x09B9u) || (cp >= 0x09DCu && cp <= 0x09DFu);
}

bool isBengaliPreBaseMatra(uint32_t cp) {
    return cp == 0x09BFu || cp == 0x09C7u || cp == 0x09C8u;
}

std::vector<uint32_t> shapeBengaliVisualOrder(const std::vector<uint32_t>& in) {
    // 1. Decompose two-part Bengali vowels into left + right halves
    std::vector<uint32_t> dec;
    dec.reserve(in.size() + 4);
    for (uint32_t cp : in) {
        if (cp == 0x09CBu) { // ো -> ে + া
            dec.push_back(0x09C7u);
            dec.push_back(0x09BEu);
        } else if (cp == 0x09CCu) { // ৌ -> ে + ৗ
            dec.push_back(0x09C7u);
            dec.push_back(0x09D7u);
        } else {
            dec.push_back(cp);
        }
    }
    // 2. Reorder pre-base matras (ি, ে, ৈ) to immediately before preceding consonant cluster
    std::vector<uint32_t> out;
    out.reserve(dec.size());
    for (size_t i = 0; i < dec.size(); ++i) {
        uint32_t cp = dec[i];
        if (isBengaliPreBaseMatra(cp) && !out.empty()) {
            size_t insertPos = out.size();
            if (isBengaliConsonant(out[insertPos - 1])) {
                --insertPos;
                while (insertPos >= 2 && out[insertPos - 1] == 0x09CDu &&
                       isBengaliConsonant(out[insertPos - 2])) {
                    insertPos -= 2;
                }
            }
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(insertPos), cp);
        } else {
            out.push_back(cp);
        }
    }
    return out;
}
} // namespace

namespace {
std::string detectScriptTag(std::string_view utf8) {
    size_t i = 0;
    while (i < utf8.size()) {
        uint32_t cp = decodeNextUtf8(utf8, i);
        if (cp >= 0x0980u && cp <= 0x09FFu) return "beng";
        if ((cp >= 0xAAE0u && cp <= 0xABFFu)) return "mtei";
        if (cp >= 0x0900u && cp <= 0x097Fu) return "deva";
    }
    return "";
}
} // namespace

std::vector<ShapedPdfGlyph> TtfFont::shapeUtf8Run(
    std::string_view utf8,
    const std::string& scriptTag,
    double& widthUnitsOut,
    bool recordUsage
) {
    widthUnitsOut = 0.0;
    std::vector<ShapedPdfGlyph> out;
    if (!loaded_ || utf8.empty()) return out;

    const std::string effScript = scriptTag.empty() ? detectScriptTag(utf8) : scriptTag;

#ifdef OMEGA_HAS_HARFBUZZ
    if (hbFont_) {
        if (!hbBuffer_) {
            hbBuffer_ = hb_buffer_create();
        }
        hb_buffer_t* buf = static_cast<hb_buffer_t*>(hbBuffer_);
        hb_buffer_reset(buf);
        hb_buffer_add_utf8(buf, utf8.data(), static_cast<int>(utf8.size()), 0, static_cast<int>(utf8.size()));
        hb_buffer_set_direction(buf, HB_DIRECTION_LTR);
        if (effScript == "beng") {
            hb_buffer_set_script(buf, HB_SCRIPT_BENGALI);
            hb_buffer_set_language(buf, hb_language_from_string("mni-Beng", -1));
        } else if (effScript == "mtei") {
            hb_buffer_set_script(buf, HB_SCRIPT_MEETEI_MAYEK);
            hb_buffer_set_language(buf, hb_language_from_string("mni-Mtei", -1));
        } else if (effScript == "deva") {
            hb_buffer_set_script(buf, HB_SCRIPT_DEVANAGARI);
            hb_buffer_set_language(buf, hb_language_from_string("hi-IN", -1));
        } else {
            hb_buffer_guess_segment_properties(buf);
        }

        hb_shape(static_cast<hb_font_t*>(hbFont_), buf, nullptr, 0);

        unsigned int glyphCount = 0;
        hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buf, &glyphCount);
        hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, &glyphCount);
        const double scaleTo1000 = 1000.0 / static_cast<double>(std::max<uint16_t>(1, unitsPerEm_));

        // Sorted unique cluster byte offsets for accurate /ToUnicode sequence recovery
        std::vector<size_t> clusterOffsets;
        clusterOffsets.reserve(glyphCount + 1);
        for (unsigned int gi = 0; gi < glyphCount; ++gi) {
            size_t cl = std::min<size_t>(info[gi].cluster, utf8.size());
            clusterOffsets.push_back(cl);
        }
        std::sort(clusterOffsets.begin(), clusterOffsets.end());
        clusterOffsets.erase(std::unique(clusterOffsets.begin(), clusterOffsets.end()), clusterOffsets.end());
        clusterOffsets.push_back(utf8.size());

        out.reserve(glyphCount);
        for (unsigned int gi = 0; gi < glyphCount; ++gi) {
            uint16_t gid = static_cast<uint16_t>(info[gi].codepoint);
            ShapedPdfGlyph sg;
            sg.gid = gid;
            sg.xAdvance1000 = static_cast<double>(pos[gi].x_advance) * scaleTo1000;
            sg.xOffset1000 = static_cast<double>(pos[gi].x_offset) * scaleTo1000;
            sg.yOffset1000 = static_cast<double>(pos[gi].y_offset) * scaleTo1000;
            widthUnitsOut += sg.xAdvance1000;
            out.push_back(sg);

            if (recordUsage && gid != 0) {
                usedGidWidth1000_[gid] = advanceWidth1000(gid);
                bool firstInCluster = (gi == 0 || info[gi].cluster != info[gi - 1].cluster);
                if (firstInCluster || usedGidToUnicodeSeq_.find(gid) == usedGidToUnicodeSeq_.end()) {
                    size_t cl = std::min<size_t>(info[gi].cluster, utf8.size());
                    auto itOff = std::lower_bound(clusterOffsets.begin(), clusterOffsets.end(), cl);
                    size_t endOff = (itOff != clusterOffsets.end() && (itOff + 1) != clusterOffsets.end())
                                        ? *(itOff + 1)
                                        : utf8.size();
                    std::vector<uint32_t> seq;
                    size_t bi = cl;
                    while (bi < endOff) {
                        seq.push_back(decodeNextUtf8(utf8, bi));
                    }
                    if (!seq.empty() &&
                        (usedGidToUnicodeSeq_.find(gid) == usedGidToUnicodeSeq_.end() ||
                         (seq.size() == 1 && firstInCluster))) {
                        usedGidToUnicodeSeq_[gid] = std::move(seq);
                    }
                }
            }
        }

        return out;
    }
#endif

    // Fallback when built without HarfBuzz
    std::vector<uint32_t> cps;
    cps.reserve(utf8.size());
    size_t i = 0;
    bool hasBengali = (effScript == "beng");
    while (i < utf8.size()) {
        uint32_t cp = decodeNextUtf8(utf8, i);
        if (cp >= 0x0980u && cp <= 0x09FFu) hasBengali = true;
        cps.push_back(cp);
    }
    if (hasBengali) {
        cps = shapeBengaliVisualOrder(cps);
    }
    out.reserve(cps.size());
    for (uint32_t cp : cps) {
        uint16_t gid = glyphForCodepoint(cp);
        int adv = advanceWidth1000(gid);
        if (recordUsage && gid != 0) {
            usedGidWidth1000_[gid] = adv;
            usedGidToUnicodeSeq_[gid] = {cp};
        }
        ShapedPdfGlyph sg;
        sg.gid = gid;
        sg.xAdvance1000 = static_cast<double>(adv);
        widthUnitsOut += sg.xAdvance1000;
        out.push_back(sg);
    }
    return out;
}

std::string TtfFont::encodeUtf8RunToHex(std::string_view utf8, double& widthUnitsOut) {
    auto glyphs = shapeUtf8Run(utf8, "", widthUnitsOut, true);
    std::ostringstream oss;
    oss << '<' << std::uppercase << std::hex << std::setfill('0');
    for (const auto& g : glyphs) {
        oss << std::setw(4) << g.gid;
    }
    oss << '>';
    return oss.str();
}

double TtfFont::measureUtf8RunUnits(std::string_view utf8) const {
    double widthUnits = 0.0;
    const_cast<TtfFont*>(this)->shapeUtf8Run(utf8, "", widthUnits, false);
    return widthUnits;
}

int TtfFont::emitPdfObjects(std::vector<std::string>& objects) const {
    auto scale = [&](int v) -> int {
        return static_cast<int>((static_cast<int64_t>(v) * 1000) / std::max<uint16_t>(1, unitsPerEm_));
    };

    // 1. /FontFile2 compressed stream
    std::string compressed = deflateBytes(rawBytes_);
    std::ostringstream ff2;
    ff2 << "<< /Length " << compressed.size()
        << " /Length1 " << rawBytes_.size()
        << " /Filter /FlateDecode >>\nstream\n"
        << compressed << "\nendstream";
    int ff2Id = static_cast<int>(objects.size()) + 1;
    objects.push_back(ff2.str());

    // 2. /FontDescriptor
    std::ostringstream desc;
    desc << "<< /Type /FontDescriptor /FontName /" << baseName_
         << " /Flags 4"
         << " /FontBBox [" << scale(xMin_) << ' ' << scale(yMin_) << ' '
         << scale(xMax_) << ' ' << scale(yMax_) << ']'
         << " /ItalicAngle 0"
         << " /Ascent " << scale(ascent_)
         << " /Descent " << scale(descent_)
         << " /CapHeight " << scale(std::max<int16_t>(ascent_, 600))
         << " /StemV 80"
         << " /FontFile2 " << ff2Id << " 0 R >>";
    int descId = static_cast<int>(objects.size()) + 1;
    objects.push_back(desc.str());

    // 3. /CIDFontType2 with /W widths for used GIDs
    std::ostringstream widths;
    if (!usedGidWidth1000_.empty()) {
        for (const auto& [gid, w1000] : usedGidWidth1000_) {
            widths << gid << " [" << w1000 << "] ";
        }
    } else {
        for (const auto& [gid, seq] : usedGidToUnicodeSeq_) {
            (void)seq;
            widths << gid << " [" << advanceWidth1000(gid) << "] ";
        }
    }
    std::ostringstream cid;
    cid << "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /" << baseName_
        << " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >>"
        << " /FontDescriptor " << descId << " 0 R"
        << " /CIDToGIDMap /Identity"
        << " /DW 600"
        << " /W [ " << widths.str() << "] >>";
    int cidId = static_cast<int>(objects.size()) + 1;
    objects.push_back(cid.str());

    // 4. /ToUnicode CMap (chunked into <=100 beginbfchar blocks, supports multi-codepoint ligatures)
    std::ostringstream cmapOss;
    cmapOss << "/CIDInit /ProcSet findresource begin\n"
            << "12 dict begin\n"
            << "begincmap\n"
            << "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
            << "/CMapName /" << baseName_ << "-ToUnicode def\n"
            << "/CMapType 2 def\n"
            << "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";

    std::vector<std::pair<uint16_t, std::vector<uint32_t>>> entries;
    entries.reserve(usedGidToUnicodeSeq_.size());
    for (const auto& kv : usedGidToUnicodeSeq_) {
        if (!kv.second.empty()) entries.push_back(kv);
    }
    for (size_t start = 0; start < entries.size(); start += 100) {
        size_t cnt = std::min<size_t>(100, entries.size() - start);
        cmapOss << cnt << " beginbfchar\n" << std::uppercase << std::hex << std::setfill('0');
        for (size_t j = 0; j < cnt; ++j) {
            uint16_t gid = entries[start + j].first;
            const auto& seq = entries[start + j].second;
            cmapOss << '<' << std::setw(4) << gid << "> <";
            for (uint32_t cp : seq) {
                if (cp <= 0xFFFFu) {
                    cmapOss << std::setw(4) << cp;
                } else {
                    uint32_t u = cp - 0x10000u;
                    uint16_t hi = static_cast<uint16_t>(0xD800u + (u >> 10));
                    uint16_t lo = static_cast<uint16_t>(0xDC00u + (u & 0x3FFu));
                    cmapOss << std::setw(4) << hi << std::setw(4) << lo;
                }
            }
            cmapOss << ">\n";
        }
        cmapOss << std::dec << "endbfchar\n";
    }
    cmapOss << "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    std::string cmapStr = cmapOss.str();
    std::string cmapZ = deflateBytes(cmapStr);
    std::ostringstream toUni;
    toUni << "<< /Length " << cmapZ.size() << " /Filter /FlateDecode >>\nstream\n"
          << cmapZ << "\nendstream";
    int toUniId = static_cast<int>(objects.size()) + 1;
    objects.push_back(toUni.str());

    // 5. /Type0 Font dictionary
    std::ostringstream type0;
    type0 << "<< /Type /Font /Subtype /Type0 /BaseFont /" << baseName_
          << " /Encoding /Identity-H"
          << " /DescendantFonts [" << cidId << " 0 R]"
          << " /ToUnicode " << toUniId << " 0 R >>";
    int type0Id = static_cast<int>(objects.size()) + 1;
    objects.push_back(type0.str());
    return type0Id;
}

std::string resolveBundledFontPath(const std::string& fileName, const std::string& preferredPath) {
    namespace fs = std::filesystem;
    std::vector<std::string> candidates;
    if (!preferredPath.empty()) candidates.push_back(preferredPath);
    candidates.push_back("resources/fonts/" + fileName);
    candidates.push_back("../resources/fonts/" + fileName);
    candidates.push_back("/usr/share/fonts/truetype/noto/" + fileName);
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::exists(c, ec) && fs::is_regular_file(c, ec)) {
            return c;
        }
    }
    return "";
}

} // namespace omega::export_engine
