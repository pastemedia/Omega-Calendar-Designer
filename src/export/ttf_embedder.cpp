#include "export/ttf_embedder.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <zlib.h>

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

bool TtfFont::loadFromFile(const std::string& path, const std::string& pdfBaseName) {
    loaded_ = false;
    rawBytes_.clear();
    advanceWidths_.clear();
    cmap_.clear();
    usedGidToCp_.clear();
    baseName_ = pdfBaseName;

    if (path.empty()) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    rawBytes_.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (rawBytes_.size() < 64) return false;

    loaded_ = parseTables();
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

std::string TtfFont::encodeUtf8RunToHex(std::string_view utf8, double& widthUnitsOut) {
    widthUnitsOut = 0.0;
    std::vector<uint32_t> cps;
    cps.reserve(utf8.size());
    size_t i = 0;
    bool hasBengali = false;
    while (i < utf8.size()) {
        uint32_t cp = decodeNextUtf8(utf8, i);
        if (cp >= 0x0980u && cp <= 0x09FFu) hasBengali = true;
        cps.push_back(cp);
    }
    if (hasBengali) {
        cps = shapeBengaliVisualOrder(cps);
    }
    std::ostringstream oss;
    oss << '<' << std::uppercase << std::hex << std::setfill('0');
    for (uint32_t cp : cps) {
        uint16_t gid = glyphForCodepoint(cp);
        if (gid != 0) {
            usedGidToCp_[gid] = cp;
        }
        widthUnitsOut += static_cast<double>(advanceWidth1000(gid));
        oss << std::setw(4) << gid;
    }
    oss << '>';
    return oss.str();
}

double TtfFont::measureUtf8RunUnits(std::string_view utf8) const {
    std::vector<uint32_t> cps;
    cps.reserve(utf8.size());
    size_t i = 0;
    bool hasBengali = false;
    while (i < utf8.size()) {
        uint32_t cp = decodeNextUtf8(utf8, i);
        if (cp >= 0x0980u && cp <= 0x09FFu) hasBengali = true;
        cps.push_back(cp);
    }
    if (hasBengali) cps = shapeBengaliVisualOrder(cps);
    double widthUnits = 0.0;
    for (uint32_t cp : cps) {
        widthUnits += static_cast<double>(advanceWidth1000(glyphForCodepoint(cp)));
    }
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
    for (const auto& [gid, cp] : usedGidToCp_) {
        (void)cp;
        widths << gid << " [" << advanceWidth1000(gid) << "] ";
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

    // 4. /ToUnicode CMap (chunked into <=100 beginbfchar blocks)
    std::ostringstream cmapOss;
    cmapOss << "/CIDInit /ProcSet findresource begin\n"
            << "12 dict begin\n"
            << "begincmap\n"
            << "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
            << "/CMapName /" << baseName_ << "-ToUnicode def\n"
            << "/CMapType 2 def\n"
            << "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";

    std::vector<std::pair<uint16_t, uint32_t>> entries(usedGidToCp_.begin(), usedGidToCp_.end());
    for (size_t start = 0; start < entries.size(); start += 100) {
        size_t cnt = std::min<size_t>(100, entries.size() - start);
        cmapOss << cnt << " beginbfchar\n" << std::uppercase << std::hex << std::setfill('0');
        for (size_t j = 0; j < cnt; ++j) {
            uint16_t gid = entries[start + j].first;
            uint32_t cp = entries[start + j].second;
            cmapOss << '<' << std::setw(4) << gid << "> <";
            if (cp <= 0xFFFFu) {
                cmapOss << std::setw(4) << cp;
            } else {
                uint32_t u = cp - 0x10000u;
                uint16_t hi = static_cast<uint16_t>(0xD800u + (u >> 10));
                uint16_t lo = static_cast<uint16_t>(0xDC00u + (u & 0x3FFu));
                cmapOss << std::setw(4) << hi << std::setw(4) << lo;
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
