#include "document/heading_fit.hpp"
#include "document/vector_assets.hpp"
#include "export/cmyk_pdf_writer.hpp"
#include "export/image_placement.hpp"
#include "preflight/preflight_service.hpp"
#ifdef OMEGA_QT_JPEG
#include <QImage>
#elif !defined(OMEGA_NO_JPEG)
#include <csetjmp>
#include <cstdio>
#include <jpeglib.h>
#endif

#include "core/cmyk_palettes.hpp"
#include "core/json.hpp"
#include "core/rich_text.hpp"
#include "core/sha256.hpp"
#include "export/ttf_embedder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <zlib.h>

namespace omega::export_engine {
namespace {

constexpr double kPtPerMm = 72.0 / 25.4;

inline double mmToPt(double mm) { return mm * kPtPerMm; }

uint32_t decodeUtf8At(std::string_view s, size_t i, size_t& nextOut) {
    if (i >= s.size()) { nextOut = i; return 0; }
    uint8_t c0 = static_cast<uint8_t>(s[i]);
    if (c0 < 0x80) { nextOut = i + 1; return c0; }
    if ((c0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        if ((c1 & 0xC0) == 0x80) { nextOut = i + 2; return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu); }
    }
    if ((c0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        uint8_t c2 = static_cast<uint8_t>(s[i + 2]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            nextOut = i + 3;
            return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
        }
    }
    if ((c0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        uint8_t c2 = static_cast<uint8_t>(s[i + 2]);
        uint8_t c3 = static_cast<uint8_t>(s[i + 3]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
            nextOut = i + 4;
            return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
        }
    }
    nextOut = i + 1;
    return '?';
}

uint8_t cpToWinAnsi(uint32_t cp) {
    if (cp >= 0x20 && cp <= 0x7E) return static_cast<uint8_t>(cp);
    if (cp >= 0xA0 && cp <= 0xFF) return static_cast<uint8_t>(cp);
    switch (cp) {
        case '\n': case '\r': case '\t': return ' ';
        case 0x20AC: return 0x80; // €
        case 0x2026: return 0x85; // …
        case 0x2018: return 0x91; // ‘
        case 0x2019: return 0x92; // ’
        case 0x201C: return 0x93; // “
        case 0x201D: return 0x94; // ”
        case 0x2022: return 0x95; // •
        case 0x2013: return 0x96; // –
        case 0x2014: return 0x97; // —
        case 0x2122: return 0x99; // ™
        case 0x00B0: return 0xB0; // °
        case 0x2219: return 0x95; // bullet operator
        default: return 0;
    }
}

std::string pdfEscapeWinAnsi(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size() + 8);
    size_t i = 0;
    while (i < utf8.size()) {
        size_t nextI = i;
        uint32_t cp = decodeUtf8At(utf8, i, nextI);
        i = nextI;
        uint8_t b = cpToWinAnsi(cp);
        if (b == 0) continue;
        if (b == '(' || b == ')' || b == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(b));
        } else if (b >= 32 && b <= 126) {
            out.push_back(static_cast<char>(b));
        } else {
            char oct[5];
            oct[0] = '\\';
            oct[1] = static_cast<char>('0' + ((b >> 6) & 7));
            oct[2] = static_cast<char>('0' + ((b >> 3) & 7));
            oct[3] = static_cast<char>('0' + (b & 7));
            oct[4] = '\0';
            out.append(oct, 4);
        }
    }
    return out;
}

// Standard-14 AFM advance widths (1/1000 em) for WinAnsi 0x20..0x7E
int helveticaCharWidth1000(uint8_t b, bool isBold) {
    static constexpr int16_t kReg[95] = {
        278,278,355,556,556,889,667,191,333,333,389,584,278,333,278,278, // 0x20..0x2F
        556,556,556,556,556,556,556,556,556,556,278,278,584,584,584,556, // 0x30..0x3F
        1015,667,667,722,722,667,611,778,722,278,500,667,556,833,722,778,// 0x40..0x4F
        667,778,722,667,611,722,667,944,667,667,611,278,278,278,469,556, // 0x50..0x5F
        333,556,556,500,556,556,278,556,556,222,222,500,222,833,556,556, // 0x60..0x6F
        556,556,333,500,278,556,500,722,500,500,500,334,260,334,584      // 0x70..0x7E
    };
    static constexpr int16_t kBold[95] = {
        278,333,474,556,556,889,722,238,333,333,389,584,278,333,278,278, // 0x20..0x2F
        556,556,556,556,556,556,556,556,556,556,333,333,584,584,584,611, // 0x30..0x3F
        975,722,722,722,722,667,611,778,722,278,556,722,611,833,722,778, // 0x40..0x4F
        667,778,722,667,611,722,667,944,667,667,611,333,278,333,584,556, // 0x50..0x5F
        333,556,611,556,611,556,333,611,611,278,278,556,278,889,611,611, // 0x60..0x6F
        611,611,389,556,333,611,556,778,556,556,500,389,280,389,584      // 0x70..0x7E
    };
    if (b >= 0x20 && b <= 0x7E) return isBold ? kBold[b - 0x20] : kReg[b - 0x20];
    switch (b) {
        case 0x95: return 350;  // •
        case 0x96: return 556;  // –
        case 0x97: return 1000; // —
        case 0x85: return 1000; // …
        case 0x91: case 0x92: return 222; // ‘ ’
        case 0x93: case 0x94: return isBold ? 500 : 333; // “ ”
        case 0x99: return 1000; // ™
        case 0xB0: return 400;  // °
        case 0xA9: return 737;  // ©
        case 0xD7: return 584;  // ×
        case 0xA0: return 278;  // NBSP
        default: return 556;
    }
}

bool isBoldPdfFont(const char* fontName) {
    return fontName && (fontName[1] == '2' || fontName[1] == '4');
}

std::string monthNameEn(int m) {
    static constexpr const char* kNames[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    if (m >= 1 && m <= 12) return kNames[m - 1];
    return "Month";
}

std::string weekdayShortEn(int wdSun0) {
    static constexpr const char* kNames[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    return kNames[wdSun0 % 7];
}

#ifdef OMEGA_NO_JPEG
bool decodeJpeg(const std::string&, EmbeddedRasterImage&) { return false; }
#elif defined(OMEGA_QT_JPEG)
bool decodeJpeg(const std::string& bytes, EmbeddedRasterImage& image) {
    if (!bytes.starts_with("\xff\xd8")) return false;
    auto source = QImage::fromData(reinterpret_cast<const uchar*>(bytes.data()),
                                   static_cast<int>(bytes.size()), "JPEG");
    if (source.isNull()) return false;
    image.components = 3;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (source.format() == QImage::Format_CMYK8888) image.components = 4;
#endif
    if (image.components == 3) source = source.convertToFormat(QImage::Format_RGB888);
    if (source.isNull()) return false;
    image.width = source.width();
    image.height = source.height();
    const size_t stride = size_t(image.width) * image.components;
    image.rawPixels.reserve(stride * image.height);
    for (int y = 0; y < image.height; ++y)
        image.rawPixels.append(reinterpret_cast<const char*>(source.constScanLine(y)), stride);
    return true;
}
#else
// Keep libjpeg errors local to this job. The caller owns all pixel storage.
struct JpegError {
    jpeg_error_mgr manager;
    std::jmp_buf jump;
};

bool decodeJpeg(const std::string& bytes, EmbeddedRasterImage& image) {
    if (!bytes.starts_with("\xff\xd8")) return false;
    jpeg_decompress_struct src{};
    JpegError error{};
    src.err = jpeg_std_error(&error.manager);
    error.manager.error_exit = [](j_common_ptr info) {
        std::longjmp(reinterpret_cast<JpegError*>(info->err)->jump, 1);
    };
    if (setjmp(error.jump)) {
        jpeg_destroy_decompress(&src);
        return false;
    }
    jpeg_create_decompress(&src);
    jpeg_mem_src(&src, reinterpret_cast<const unsigned char*>(bytes.data()),
                 static_cast<unsigned long>(bytes.size()));
    jpeg_read_header(&src, TRUE);
    if (size_t(src.image_width) * src.image_height > 64000000) {
        jpeg_destroy_decompress(&src);
        return false;
    }
    const bool cmyk = src.jpeg_color_space == JCS_CMYK || src.jpeg_color_space == JCS_YCCK;
    src.out_color_space = cmyk ? JCS_CMYK : JCS_RGB;
    jpeg_start_decompress(&src);
    image.width = src.output_width;
    image.height = src.output_height;
    image.components = src.output_components;
    const size_t stride = size_t(image.width) * image.components;
    image.rawPixels.resize(stride * image.height);
    while (src.output_scanline < src.output_height) {
        JSAMPROW row = reinterpret_cast<JSAMPROW>(image.rawPixels.data() + stride * src.output_scanline);
        jpeg_read_scanlines(&src, &row, 1);
    }
    if (cmyk && src.saw_Adobe_marker)
        for (char& value : image.rawPixels) value = static_cast<char>(~value);
    jpeg_finish_decompress(&src);
    jpeg_destroy_decompress(&src);
    return error.manager.num_warnings == 0;
}

#endif

bool decodeBmp(const std::string& bytes, EmbeddedRasterImage& image) {
    if (bytes.size() < 54 || !bytes.starts_with("BM")) return false;
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
    auto word = [data](size_t i) { return uint32_t(data[i]) | (uint32_t(data[i+1]) << 8); };
    auto dword = [word](size_t i) { return word(i) | (word(i+2) << 16); };
    const size_t offset = dword(10), width = dword(18), height = dword(22);
    const auto bits = word(28);
    if (dword(14) < 40 || offset < 14ull + dword(14) || offset > bytes.size() ||
        word(26) != 1 || (bits != 24 && bits != 32) || dword(30) != 0 ||
        !width || !height || width > 8192 || height > 8192) return false;
    const size_t stride = (width * (bits / 8) + 3) & ~size_t(3);
    if (height * stride > bytes.size() - offset) return false;
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    image.components = 3;
    image.rawPixels.resize(width * height * 3);
    for (size_t y = 0; y < height; ++y) {
        const auto* row = data + offset + (height - 1 - y) * stride;
        for (size_t x = 0; x < width; ++x)
            for (size_t c = 0; c < 3; ++c)
                image.rawPixels[(y * width + x) * 3 + c] = row[x * (bits / 8) + 2 - c];
    }
    return true;
}

uint32_t readBe32Png(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint8_t paethPredictor(uint8_t a, uint8_t b, uint8_t c) {
    int p = static_cast<int>(a) + static_cast<int>(b) - static_cast<int>(c);
    int pa = std::abs(p - static_cast<int>(a));
    int pb = std::abs(p - static_cast<int>(b));
    int pc = std::abs(p - static_cast<int>(c));
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

// Zero-dependency 8-bit non-interlaced PNG decoder -> 8-bit RGB (composites alpha over white).
bool tryDecodePngToRgb(const std::string& bytes, EmbeddedRasterImage& out) {
    if (bytes.size() < 33) return false;
    const auto* d = reinterpret_cast<const uint8_t*>(bytes.data());
    static constexpr uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    for (int k = 0; k < 8; ++k) if (d[k] != kSig[k]) return false;

    uint32_t w = 0, h = 0;
    uint8_t bitDepth = 0, colorType = 0, interlace = 0;
    std::string idat;
    size_t pos = 8;
    while (pos + 12 <= bytes.size()) {
        uint32_t len = readBe32Png(d + pos);
        if (pos + 12 + static_cast<size_t>(len) > bytes.size()) break;
        const uint8_t* type = d + pos + 4;
        const uint8_t* payload = d + pos + 8;
        if (type[0] == 'I' && type[1] == 'H' && type[2] == 'D' && type[3] == 'R' && len >= 13) {
            w = readBe32Png(payload);
            h = readBe32Png(payload + 4);
            bitDepth = payload[8];
            colorType = payload[9];
            interlace = payload[12];
        } else if (type[0] == 'I' && type[1] == 'D' && type[2] == 'A' && type[3] == 'T') {
            idat.append(reinterpret_cast<const char*>(payload), len);
        } else if (type[0] == 'I' && type[1] == 'E' && type[2] == 'N' && type[3] == 'D') {
            break;
        }
        pos += 12 + static_cast<size_t>(len);
    }

    if (w == 0 || h == 0 || w > 8192 || h > 8192 || bitDepth != 8 || interlace != 0 || idat.empty()) {
        return false;
    }
    int bpp = 0;
    if (colorType == 2) bpp = 3;      // RGB
    else if (colorType == 6) bpp = 4; // RGBA
    else if (colorType == 0) bpp = 1; // Gray
    else if (colorType == 4) bpp = 2; // Gray+Alpha
    else return false;

    size_t stride = static_cast<size_t>(w) * static_cast<size_t>(bpp);
    size_t expectedRaw = static_cast<size_t>(h) * (stride + 1);
    std::string raw(expectedRaw, '\0');
    uLongf destLen = static_cast<uLongf>(expectedRaw);
    if (uncompress(reinterpret_cast<Bytef*>(raw.data()), &destLen,
                   reinterpret_cast<const Bytef*>(idat.data()),
                   static_cast<uLong>(idat.size())) != Z_OK || destLen != expectedRaw) {
        return false;
    }

    std::vector<uint8_t> prev(stride, 0);
    std::vector<uint8_t> cur(stride, 0);
    out.width = static_cast<int>(w);
    out.height = static_cast<int>(h);
    out.components = 3;
    out.rawPixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
    auto* dst = reinterpret_cast<uint8_t*>(out.rawPixels.data());

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = reinterpret_cast<const uint8_t*>(raw.data()) + static_cast<size_t>(y) * (stride + 1);
        uint8_t filter = row[0];
        const uint8_t* src = row + 1;
        for (size_t x = 0; x < stride; ++x) {
            uint8_t a = (x >= static_cast<size_t>(bpp)) ? cur[x - static_cast<size_t>(bpp)] : 0;
            uint8_t b = prev[x];
            uint8_t c = (x >= static_cast<size_t>(bpp)) ? prev[x - static_cast<size_t>(bpp)] : 0;
            uint8_t v = src[x];
            switch (filter) {
                case 0: cur[x] = v; break;
                case 1: cur[x] = static_cast<uint8_t>(v + a); break;
                case 2: cur[x] = static_cast<uint8_t>(v + b); break;
                case 3: cur[x] = static_cast<uint8_t>(v + ((static_cast<int>(a) + static_cast<int>(b)) >> 1)); break;
                case 4: cur[x] = static_cast<uint8_t>(v + paethPredictor(a, b, c)); break;
                default: return false;
            }
        }
        size_t rowDst = static_cast<size_t>(y) * static_cast<size_t>(w) * 3;
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t r = 255, g = 255, bl = 255;
            if (colorType == 2) {
                r = cur[x * 3]; g = cur[x * 3 + 1]; bl = cur[x * 3 + 2];
            } else if (colorType == 6) {
                uint8_t al = cur[x * 4 + 3];
                r = static_cast<uint8_t>((cur[x * 4] * al + 255 * (255 - al)) / 255);
                g = static_cast<uint8_t>((cur[x * 4 + 1] * al + 255 * (255 - al)) / 255);
                bl = static_cast<uint8_t>((cur[x * 4 + 2] * al + 255 * (255 - al)) / 255);
            } else if (colorType == 0) {
                r = g = bl = cur[x];
            } else if (colorType == 4) {
                uint8_t gr = cur[x * 2];
                uint8_t al = cur[x * 2 + 1];
                r = g = bl = static_cast<uint8_t>((gr * al + 255 * (255 - al)) / 255);
            }
            dst[rowDst + x * 3] = r;
            dst[rowDst + x * 3 + 1] = g;
            dst[rowDst + x * 3 + 2] = bl;
        }
        std::swap(prev, cur);
    }
    return true;
}

std::string zlibDeflate(const std::string& input) {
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

const calendar::MonthGrid* findMonthForPage(const document::Page& page,
                                            const calendar::CalendarModel& calendar) {
    for (const auto& m : calendar.months) {
        std::string key = std::to_string(m.year) + "-" + (m.month < 10 ? "0" : "") + std::to_string(m.month);
        if (page.id.find(key) != std::string::npos || page.name.find(key) != std::string::npos) {
            return &m;
        }
    }
    return calendar.months.empty() ? nullptr : &calendar.months.front();
}

void setFillCmyk(std::ostringstream& s, double c, double m, double y, double k) {
    s << std::clamp(c, 0.0, 1.0) << ' ' << std::clamp(m, 0.0, 1.0) << ' '
      << std::clamp(y, 0.0, 1.0) << ' ' << std::clamp(k, 0.0, 1.0) << " k\n";
}

void setStrokeCmyk(std::ostringstream& s, double c, double m, double y, double k) {
    s << std::clamp(c, 0.0, 1.0) << ' ' << std::clamp(m, 0.0, 1.0) << ' '
      << std::clamp(y, 0.0, 1.0) << ' ' << std::clamp(k, 0.0, 1.0) << " K\n";
}

struct PdfFontPack {
    TtfFont* meitei = nullptr;  // /F5
    TtfFont* bengali = nullptr; // /F6
    TtfFont* devanagari = nullptr; // /F7
};

uint32_t peekUtf8Cp(std::string_view s, size_t i, size_t& nextOut) {
    if (i >= s.size()) { nextOut = i; return 0; }
    uint8_t c0 = static_cast<uint8_t>(s[i]);
    if (c0 < 0x80) { nextOut = i + 1; return c0; }
    if ((c0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        if ((c1 & 0xC0) == 0x80) { nextOut = i + 2; return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu); }
    }
    if ((c0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        uint8_t c2 = static_cast<uint8_t>(s[i + 2]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            nextOut = i + 3;
            return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
        }
    }
    if ((c0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint8_t c1 = static_cast<uint8_t>(s[i + 1]);
        uint8_t c2 = static_cast<uint8_t>(s[i + 2]);
        uint8_t c3 = static_cast<uint8_t>(s[i + 3]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
            nextOut = i + 4;
            return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
        }
    }
    nextOut = i + 1;
    return '?';
}

enum class ScriptRunKind { Latin, Meitei, Bengali, Devanagari };

ScriptRunKind classifyCpForPdf(uint32_t cp, const PdfFontPack* fonts) {
    if (fonts && fonts->meitei && fonts->meitei->isLoaded() &&
        ((cp >= 0xAAE0u && cp <= 0xAAFFu) || (cp >= 0xABC0u && cp <= 0xABFFu))) {
        return ScriptRunKind::Meitei;
    }
    if (fonts && fonts->bengali && fonts->bengali->isLoaded() &&
        (cp >= 0x0980u && cp <= 0x09FFu)) {
        return ScriptRunKind::Bengali;
    }
    if (fonts && fonts->devanagari && cp >= 0x0900u && cp <= 0x097Fu)
        return ScriptRunKind::Devanagari;
    return ScriptRunKind::Latin;
}

double measurePdfRunWidthPt(const char* baseFontName, double sizePt, std::string_view text,
                             const PdfFontPack* fonts, double trackingPt = 0.0, double hScale = 1.0) {
    bool bold = isBoldPdfFont(baseFontName);
    double totalPt = 0.0;
    size_t i = 0;
    while (i < text.size()) {
        size_t nextI = i;
        uint32_t cp = peekUtf8Cp(text, i, nextI);
        ScriptRunKind kind = classifyCpForPdf(cp, fonts);
        size_t runStart = i;
        size_t runEnd = nextI;
        while (runEnd < text.size()) {
            size_t lookNext = runEnd;
            uint32_t nextCp = peekUtf8Cp(text, runEnd, lookNext);
            if (classifyCpForPdf(nextCp, fonts) != kind &&
                !(kind != ScriptRunKind::Latin && (nextCp == 0x200C || nextCp == 0x200D))) break;
            runEnd = lookNext;
        }
        std::string_view run = text.substr(runStart, runEnd - runStart);
        i = runEnd;

        if (kind == ScriptRunKind::Meitei && fonts && fonts->meitei) {
            totalPt += (fonts->meitei->measureUtf8RunUnits(run) * sizePt) / 1000.0;
        } else if (kind == ScriptRunKind::Devanagari) {
            totalPt += (fonts->devanagari->measureUtf8RunUnits(run) * sizePt) / 1000.0;
        } else if (kind == ScriptRunKind::Bengali && fonts && fonts->bengali) {
            totalPt += (fonts->bengali->measureUtf8RunUnits(run) * sizePt) / 1000.0;
        } else {
            size_t j = 0;
            while (j < run.size()) {
                size_t nj = j;
                uint32_t lcp = decodeUtf8At(run, j, nj);
                j = nj;
                uint8_t b = cpToWinAnsi(lcp);
                if (b == 0) continue;
                totalPt += (static_cast<double>(helveticaCharWidth1000(b, bold)) * sizePt) / 1000.0;
                if (std::abs(trackingPt) > 0.01) totalPt += trackingPt;
            }
        }
    }
    return totalPt * hScale;
}

double drawTextRunsAt(std::ostringstream& s, const char* baseFontName, double sizePt, double xPt, double yPt,
                      std::string_view text, PdfFontPack* fonts, int renderMode = 0,
                      double trackingPt = 0.0, double hScale = 1.0, double vScale = 1.0,
                      double baselineShiftPt = 0.0, double wordSpacePt = 0.0) {
    double curX = xPt;
    double yEff = yPt + baselineShiftPt;
    bool bold = isBoldPdfFont(baseFontName);
    double tz = std::clamp(hScale * 100.0, 25.0, 400.0);
    double vs = std::clamp(vScale, 0.25, 4.0);
    bool hasTextState = (std::abs(trackingPt) > 0.01 || std::abs(wordSpacePt) > 0.01 || std::abs(tz - 100.0) > 0.5);
    if (hasTextState) s << "q\n";
    size_t i = 0;
    while (i < text.size()) {
        size_t nextI = i;
        uint32_t cp = peekUtf8Cp(text, i, nextI);
        ScriptRunKind kind = classifyCpForPdf(cp, fonts);
        size_t runStart = i;
        size_t runEnd = nextI;
        while (runEnd < text.size()) {
            size_t lookNext = runEnd;
            uint32_t nextCp = peekUtf8Cp(text, runEnd, lookNext);
            if (classifyCpForPdf(nextCp, fonts) != kind &&
                !(kind != ScriptRunKind::Latin && (nextCp == 0x200C || nextCp == 0x200D))) break;
            runEnd = lookNext;
        }
        std::string_view run = text.substr(runStart, runEnd - runStart);
        i = runEnd;

        if (kind != ScriptRunKind::Latin) {
            const bool mayek = kind == ScriptRunKind::Meitei;
            const bool hindi = kind == ScriptRunKind::Devanagari;
            TtfFont* tf = mayek ? fonts->meitei : hindi ? fonts->devanagari : fonts->bengali;
            const char* fKey = mayek ? "/F5" : hindi ? "/F7" : "/F6";
            const char* sTag = mayek ? "mtei" : hindi ? "deva" : "beng";
            double widthUnits = 0.0;
            auto glyphs = tf->shapeUtf8Run(run, sTag, widthUnits, true);
            if (!glyphs.empty()) {
                bool needsPerGlyphPos = false;
                for (const auto& g : glyphs) {
                    if (std::abs(g.xOffset1000) > 0.5 || std::abs(g.yOffset1000) > 0.5) {
                        needsPerGlyphPos = true;
                        break;
                    }
                }
                if (!needsPerGlyphPos) {
                    bool needsTjAdj = false;
                    for (const auto& g : glyphs) {
                        double rawAdv = static_cast<double>(tf->advanceWidth1000(g.gid));
                        if (std::abs(g.xAdvance1000 - rawAdv) > 1.0) {
                            needsTjAdj = true;
                            break;
                        }
                    }
                    s << "BT " << renderMode << " Tr ";
                    if (std::abs(tz - 100.0) > 0.5) s << tz << " Tz ";
                    s << fKey << ' ' << sizePt << " Tf 1 0 0 " << vs << ' ' << curX << ' ' << yEff << " Tm ";
                    if (!needsTjAdj) {
                        s << '<' << std::uppercase << std::hex << std::setfill('0');
                        for (const auto& g : glyphs) s << std::setw(4) << g.gid;
                        s << std::dec << std::setfill(' ') << "> Tj ET\n";
                    } else {
                        s << '[';
                        for (const auto& g : glyphs) {
                            double rawAdv = static_cast<double>(tf->advanceWidth1000(g.gid));
                            int adj = static_cast<int>(std::lround(rawAdv - g.xAdvance1000));
                            s << '<' << std::uppercase << std::hex << std::setfill('0')
                              << std::setw(4) << g.gid << '>' << std::dec << std::setfill(' ');
                            if (adj != 0) s << ' ' << adj << ' ';
                        }
                        s << "] TJ ET\n";
                    }
                    curX += ((widthUnits * sizePt) / 1000.0) * hScale;
                } else {
                    s << "BT " << renderMode << " Tr ";
                    if (std::abs(tz - 100.0) > 0.5) s << tz << " Tz ";
                    s << fKey << ' ' << sizePt << " Tf ";
                    double gx = curX;
                    for (const auto& g : glyphs) {
                        double oxPt = ((g.xOffset1000 * sizePt) / 1000.0) * hScale;
                        double oyPt = ((g.yOffset1000 * sizePt) / 1000.0) * vs;
                        s << "1 0 0 " << vs << ' ' << (gx + oxPt) << ' ' << (yEff + oyPt) << " Tm <"
                          << std::uppercase << std::hex << std::setfill('0') << std::setw(4) << g.gid
                          << std::dec << std::setfill(' ') << "> Tj ";
                        gx += ((g.xAdvance1000 * sizePt) / 1000.0) * hScale;
                    }
                    s << "ET\n";
                    curX = gx;
                }
            }
        } else {
            std::string esc = pdfEscapeWinAnsi(run);
            if (!esc.empty()) {
                s << "BT " << renderMode << " Tr ";
                if (std::abs(trackingPt) > 0.01) s << trackingPt << " Tc ";
                if (std::abs(wordSpacePt) > 0.01) s << wordSpacePt << " Tw ";
                if (std::abs(tz - 100.0) > 0.5) s << tz << " Tz ";
                s << '/' << baseFontName << ' ' << sizePt << " Tf 1 0 0 " << vs << ' '
                  << curX << ' ' << yEff << " Tm (" << esc << ") Tj ET\n";
                double adv = 0.0;
                size_t j = 0;
                while (j < run.size()) {
                    size_t nj = j;
                    uint32_t lcp = decodeUtf8At(run, j, nj);
                    j = nj;
                    uint8_t b = cpToWinAnsi(lcp);
                    if (b == 0) continue;
                    adv += (static_cast<double>(helveticaCharWidth1000(b, bold)) * sizePt) / 1000.0;
                    if (std::abs(trackingPt) > 0.01) adv += trackingPt;
                    if (b == ' ' && std::abs(wordSpacePt) > 0.01) adv += wordSpacePt;
                }
                curX += adv * hScale;
            }
        }
    }
    if (hasTextState) s << "Q\n";
    return curX - xPt;
}

void drawText(std::ostringstream& s, const char* fontName, double sizePt, double xPt, double yPt,
              std::string_view text, PdfFontPack* fonts = nullptr) {
    drawTextRunsAt(s, fontName, sizePt, xPt, yPt, text, fonts, 0);
}

double drawStyledText(std::ostringstream& s, const char* fontName, double sizePt, double xPt, double yPt,
                      std::string_view text, PdfFontPack* fonts,
                      const CmykTuple& fillCmyk,
                      const CmykTuple* strokeCmyk, double strokeWidthPt,
                      const CmykTuple* shadowCmyk, double shadowOffsetPt,
                      double trackingPt = 0.0, double hScale = 1.0, double vScale = 1.0,
                      double baselineShiftPt = 0.0, double wordSpacePt = 0.0) {
    if (shadowCmyk && shadowOffsetPt > 0.1) {
        s << "q\n";
        setFillCmyk(s, shadowCmyk->c, shadowCmyk->m, shadowCmyk->y, shadowCmyk->k);
        drawTextRunsAt(s, fontName, sizePt, xPt + shadowOffsetPt, yPt - shadowOffsetPt, text, fonts, 0,
                       trackingPt, hScale, vScale, baselineShiftPt, wordSpacePt);
        s << "Q\n";
    }
    if (strokeCmyk && strokeWidthPt > 0.1) {
        s << "q\n" << strokeWidthPt << " w 1 J 1 j\n";
        setStrokeCmyk(s, strokeCmyk->c, strokeCmyk->m, strokeCmyk->y, strokeCmyk->k);
        drawTextRunsAt(s, fontName, sizePt, xPt, yPt, text, fonts, 1,
                       trackingPt, hScale, vScale, baselineShiftPt, wordSpacePt);
        s << "Q\n";
    }
    setFillCmyk(s, fillCmyk.c, fillCmyk.m, fillCmyk.y, fillCmyk.k);
    return drawTextRunsAt(s, fontName, sizePt, xPt, yPt, text, fonts, 0,
                          trackingPt, hScale, vScale, baselineShiftPt, wordSpacePt);
}

void drawCircle(std::ostringstream& s, double cx, double cy, double r, bool fill, bool stroke) {
    constexpr double kKappa = 0.5522847498;
    double d = r * kKappa;
    s << (cx + r) << ' ' << cy << " m\n"
      << (cx + r) << ' ' << (cy + d) << ' ' << (cx + d) << ' ' << (cy + r) << ' ' << cx << ' ' << (cy + r) << " c\n"
      << (cx - d) << ' ' << (cy + r) << ' ' << (cx - r) << ' ' << (cy + d) << ' ' << (cx - r) << ' ' << cy << " c\n"
      << (cx - r) << ' ' << (cy - d) << ' ' << (cx - d) << ' ' << (cy - r) << ' ' << cx << ' ' << (cy - r) << " c\n"
      << (cx + d) << ' ' << (cy - r) << ' ' << (cx + r) << ' ' << (cy - d) << ' ' << (cx + r) << ' ' << cy << " c\n";
    if (fill && stroke) s << "B\n";
    else if (fill) s << "f\n";
    else if (stroke) s << "S\n";
}

void drawEllipse(std::ostringstream& s, double cx, double cy, double rx, double ry, bool fill, bool stroke) {
    constexpr double kKappa = 0.5522847498;
    double dx = rx * kKappa;
    double dy = ry * kKappa;
    s << (cx + rx) << ' ' << cy << " m\n"
      << (cx + rx) << ' ' << (cy + dy) << ' ' << (cx + dx) << ' ' << (cy + ry) << ' ' << cx << ' ' << (cy + ry) << " c\n"
      << (cx - dx) << ' ' << (cy + ry) << ' ' << (cx - rx) << ' ' << (cy + dy) << ' ' << (cx - rx) << ' ' << cy << " c\n"
      << (cx - rx) << ' ' << (cy - dy) << ' ' << (cx - dx) << ' ' << (cy - ry) << ' ' << cx << ' ' << (cy - ry) << " c\n"
      << (cx + dx) << ' ' << (cy - ry) << ' ' << (cx + rx) << ' ' << (cy - dy) << ' ' << (cx + rx) << ' ' << cy << " c\n";
    if (fill && stroke) s << "B\n";
    else if (fill) s << "f\n";
    else if (stroke) s << "S\n";
}

void drawEkadashiCrescent(std::ostringstream& s, double cx, double cy, double wPt) {
    // Stylized upward crescent matching SVG & Canvas Ekadashi indicator (teal CMYK)
    setFillCmyk(s, 0.87, 0.15, 0.52, 0.35);
    double hPt = wPt * 0.58;
    s << (cx - wPt) << ' ' << cy << " m\n"
      << (cx - wPt * 0.35) << ' ' << (cy + hPt * 1.45) << ' '
      << (cx + wPt * 0.35) << ' ' << (cy + hPt * 1.45) << ' '
      << (cx + wPt) << ' ' << cy << " c\n"
      << (cx + wPt * 0.35) << ' ' << (cy + hPt * 0.42) << ' '
      << (cx - wPt * 0.35) << ' ' << (cy + hPt * 0.42) << ' '
      << (cx - wPt) << ' ' << cy << " c\nf\n";
}

struct Coord {
    double trimX0;
    double trimY1;
    double x(double mm) const { return trimX0 + mmToPt(mm); }
    double yTop(double mm) const { return trimY1 - mmToPt(mm); }
    double yRect(double topMm, double hMm) const { return trimY1 - mmToPt(topMm + hMm); }
};

bool emitShapePathPdf(std::ostringstream& s, const Coord& co, double x, double y, double w, double h,
                      const std::string& variant) {
    document::VectorAsset custom{};
    if (auto* a = document::resolveVector(variant,custom)) {
        document::visitAsset(*a,x,y,w,h,[&](char op, const auto& coords, int count) {
            for (int i=0; i<count; i+=2)
                s << co.x(coords[i]) << ' ' << co.yTop(coords[i+1]) << ' ';
            s << (op=='M' ? 'm' : op=='L' ? 'l' : op=='C' ? 'c' : 'h') << '\n';
        });
        return true;
    }
    if (variant == "wave-bottom") {
        s << co.x(x) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w) << ' ' << co.yTop(y + h * 0.90) << " l\n"
          << co.x(x + w * 0.68) << ' ' << co.yTop(y + h * 0.72) << ' '
          << co.x(x + w * 0.32) << ' ' << co.yTop(y + h * 1.12) << ' '
          << co.x(x) << ' ' << co.yTop(y + h * 0.86) << " c\nh\n";
        return true;
    }
    if (variant == "wave-top") {
        s << co.x(x) << ' ' << co.yTop(y + h * 0.22) << " m\n"
          << co.x(x + w * 0.32) << ' ' << co.yTop(y - h * 0.14) << ' '
          << co.x(x + w * 0.68) << ' ' << co.yTop(y + h * 0.38) << ' '
          << co.x(x + w) << ' ' << co.yTop(y + h * 0.08) << " c\n"
          << co.x(x + w) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (variant == "ribbon-left") {
        double sl = std::min(w * 0.20, h * 0.48);
        s << co.x(x) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w - sl) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (variant == "ribbon-right") {
        double sl = std::min(w * 0.20, h * 0.48);
        s << co.x(x + sl) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (variant == "diagonal-tl") {
        s << co.x(x) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w * 0.58) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (variant == "diagonal-br") {
        s << co.x(x + w * 0.42) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    return false;
}

bool emitClipPathPdf(std::ostringstream& s, const Coord& co, double x, double y, double w, double h,
                     const std::string& clipShape) {
    constexpr double kKappa = 0.5522847498;
    if (clipShape == "circle") {
        double cx = co.x(x + w * 0.5), cy = co.yTop(y + h * 0.5);
        double rx = mmToPt(w * 0.5), ry = mmToPt(h * 0.5);
        double dx = rx * kKappa, dy = ry * kKappa;
        s << (cx + rx) << ' ' << cy << " m\n"
          << (cx + rx) << ' ' << (cy + dy) << ' ' << (cx + dx) << ' ' << (cy + ry) << ' ' << cx << ' ' << (cy + ry) << " c\n"
          << (cx - dx) << ' ' << (cy + ry) << ' ' << (cx - rx) << ' ' << (cy + dy) << ' ' << (cx - rx) << ' ' << cy << " c\n"
          << (cx - rx) << ' ' << (cy - dy) << ' ' << (cx - dx) << ' ' << (cy - ry) << ' ' << cx << ' ' << (cy - ry) << " c\n"
          << (cx + dx) << ' ' << (cy - ry) << ' ' << (cx + rx) << ' ' << (cy - dy) << ' ' << (cx + rx) << ' ' << cy << " c\nh\n";
        return true;
    }
    if (clipShape == "rounded") {
        double r = std::min(w, h) * 0.08;
        double d = r * kKappa;
        s << co.x(x + r) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w - r) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w - r + d) << ' ' << co.yTop(y) << ' ' << co.x(x + w) << ' ' << co.yTop(y + r - d) << ' ' << co.x(x + w) << ' ' << co.yTop(y + r) << " c\n"
          << co.x(x + w) << ' ' << co.yTop(y + h - r) << " l\n"
          << co.x(x + w) << ' ' << co.yTop(y + h - r + d) << ' ' << co.x(x + w - r + d) << ' ' << co.yTop(y + h) << ' ' << co.x(x + w - r) << ' ' << co.yTop(y + h) << " c\n"
          << co.x(x + r) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x + r - d) << ' ' << co.yTop(y + h) << ' ' << co.x(x) << ' ' << co.yTop(y + h - r + d) << ' ' << co.x(x) << ' ' << co.yTop(y + h - r) << " c\n"
          << co.x(x) << ' ' << co.yTop(y + r) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + r - d) << ' ' << co.x(x + r - d) << ' ' << co.yTop(y) << ' ' << co.x(x + r) << ' ' << co.yTop(y) << " c\nh\n";
        return true;
    }
    if (clipShape == "slant-right") {
        s << co.x(x) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w * 0.87) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (clipShape == "slant-left") {
        s << co.x(x + w * 0.13) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (clipShape == "chevron") {
        s << co.x(x + w * 0.07) << ' ' << co.yTop(y) << " m\n"
          << co.x(x + w) << ' ' << co.yTop(y) << " l\n"
          << co.x(x + w * 0.93) << ' ' << co.yTop(y + h) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    if (clipShape == "arch") {
        double r = std::min(w * 0.5, h * 0.42);
        double d = r * kKappa;
        s << co.x(x) << ' ' << co.yTop(y + h) << " m\n"
          << co.x(x) << ' ' << co.yTop(y + r) << " l\n"
          << co.x(x) << ' ' << co.yTop(y + r - d) << ' ' << co.x(x + w * 0.5 - d) << ' ' << co.yTop(y) << ' ' << co.x(x + w * 0.5) << ' ' << co.yTop(y) << " c\n"
          << co.x(x + w * 0.5 + d) << ' ' << co.yTop(y) << ' ' << co.x(x + w) << ' ' << co.yTop(y + r - d) << ' ' << co.x(x + w) << ' ' << co.yTop(y + r) << " c\n"
          << co.x(x + w) << ' ' << co.yTop(y + h) << " l\nh\n";
        return true;
    }
    return false;
}

int parseMetaIntPdf(const document::DocObject& obj, const std::string& key, int fallback) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return fallback;
    try { return std::stoi(it->second); } catch (...) { return fallback; }
}

std::string parseMetaStrPdf(const document::DocObject& obj, const std::string& key, const std::string& fallback = "") {
    auto it = obj.metadata.find(key);
    return (it != obj.metadata.end() && !it->second.empty()) ? it->second : fallback;
}

double parseMetaDoublePdf(const document::DocObject& obj, const std::string& key, double fallback) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return fallback;
    try { return std::stod(it->second); } catch (...) { return fallback; }
}

std::vector<std::string> splitLinesPdf(const std::string& text) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : text) {
        if (c == '\r') continue;
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);
    return lines;
}

CmykTuple hexToCmykPdf(const std::string& hex, const CmykTuple& fallback) {
    if (hex.size() != 7 || hex[0] != '#') return fallback;
    try {
        int r = std::stoi(hex.substr(1, 2), nullptr, 16);
        int g = std::stoi(hex.substr(3, 2), nullptr, 16);
        int b = std::stoi(hex.substr(5, 2), nullptr, 16);
        document::Color col;
        col.space = document::ColorSpace::RGB;
        col.r = static_cast<uint8_t>(std::clamp(r, 0, 255));
        col.g = static_cast<uint8_t>(std::clamp(g, 0, 255));
        col.b = static_cast<uint8_t>(std::clamp(b, 0, 255));
        CmykTuple raw = CmykPdfWriter::toCmyk(col);
        color::CmykColor limited = color::limitTotalInk({
            static_cast<uint8_t>(std::lround(raw.c * 100.0)),
            static_cast<uint8_t>(std::lround(raw.m * 100.0)),
            static_cast<uint8_t>(std::lround(raw.y * 100.0)),
            static_cast<uint8_t>(std::lround(raw.k * 100.0))
        }, 300);
        return {limited.c / 100.0, limited.m / 100.0, limited.y / 100.0, limited.k / 100.0};
    } catch (...) {
        return fallback;
    }
}

CmykTuple normalizeTextFillCmyk(
    const document::Color& col,
    double fontSizePt,
    const std::string& kOnlyMeta,
    const CmykPdfOptions& opts,
    int& convertedCountOut
) {
    CmykTuple raw = CmykPdfWriter::toCmyk(col);
    if (kOnlyMeta == "0") return raw;
    const bool shouldEnforce = (kOnlyMeta == "1") ||
                               (opts.enforceKOnlyBlackText && fontSizePt > 0.0 && fontSizePt <= opts.kOnlyBlackMaxPt);
    if (!shouldEnforce) return raw;

    if (col.space == document::ColorSpace::RGB) {
        int mx = std::max({static_cast<int>(col.r), static_cast<int>(col.g), static_cast<int>(col.b)});
        int mn = std::min({static_cast<int>(col.r), static_cast<int>(col.g), static_cast<int>(col.b)});
        if ((mx - mn) <= 36 && mx <= 80) {
            double lum = (0.299 * col.r + 0.587 * col.g + 0.114 * col.b) / 255.0;
            double kVal = (mx == 0) ? 1.0 : std::clamp(1.0 - lum, 0.70, 1.0);
            if (raw.c > 0.01 || raw.m > 0.01 || raw.y > 0.01) {
                ++convertedCountOut;
            }
            return {0.0, 0.0, 0.0, kVal};
        }
    } else if (col.space == document::ColorSpace::CMYK) {
        double mxC = std::max({raw.c, raw.m, raw.y});
        double mnC = std::min({raw.c, raw.m, raw.y});
        if (raw.k >= 0.65 && (mxC - mnC) <= 0.15 && (raw.c > 0.01 || raw.m > 0.01 || raw.y > 0.01)) {
            ++convertedCountOut;
            double kVal = std::clamp(raw.k + 0.25 * (raw.c + raw.m + raw.y) / 3.0, 0.75, 1.0);
            return {0.0, 0.0, 0.0, kVal};
        }
    }
    return raw;
}

struct PdfGridStyle {
    bool isMini = false;
    bool monthBadge = false;
    std::string weekdayBg;
    std::string sunHeaderBg;

    double monthSizePt = 0.0;
    bool monthBold = true;
    bool monthItalic = false;
    std::string monthColor;
    std::string monthAlign;
    double monthOffsetXMm = 0.0, monthOffsetYMm = 0.0, monthRotDeg = 0.0;

    double subMonthSizePt = 0.0;
    bool subMonthItalic = false;
    std::string subMonthColor;
    std::string subMonthAlign;
    double subMonthOffsetXMm = 0.0, subMonthOffsetYMm = 0.0, subMonthRotDeg = 0.0;

    double weekdaySizePt = 0.0;
    bool weekdayBold = true;
    bool weekdayItalic = false;
    std::string weekdayColor;
    std::string sunColor;
    std::string weekdayAlign;
    double weekdayOffsetXMm = 0.0, weekdayOffsetYMm = 0.0, weekdayRotDeg = 0.0;

    double dateSizePt = 0.0;
    bool dateBold = true;
    bool dateItalic = false;
    std::string dateColor;
    std::string dateSunColor;
    std::string dateAlign;
    double dateOffsetXMm = 0.0, dateOffsetYMm = 0.0, dateRotDeg = 0.0;

    double thabanSizePt = 0.0;
    std::string thabanColor;
    std::string thabanAlign;
    double thabanOffsetXMm = 0.0, thabanOffsetYMm = 0.0, thabanRotDeg = 0.0;

    double holidaySizePt = 0.0;
    bool holidayBold = true;
    std::string holidayColor;
    std::string holidayAlign;
    double holidayOffsetXMm = 0.0, holidayOffsetYMm = 0.0, holidayRotDeg = 0.0;
};

const char* pdfFontKey(bool bold, bool italic) {
    if (bold && italic) return "F4";
    if (bold) return "F2";
    if (italic) return "F3";
    return "F1";
}

void drawTextWithRot(std::ostringstream& s, const char* fn, double pt,
                     double xPt, double yPt, double rotDeg,
                     const std::string& txt, PdfFontPack* fonts) {
    if (std::abs(rotDeg) > 0.05) {
        double rad = -rotDeg * 3.14159265358979323846 / 180.0;
        double cs = std::cos(rad), sn = std::sin(rad);
        s << "q " << cs << ' ' << sn << ' ' << -sn << ' ' << cs << ' '
          << (xPt - cs * xPt + sn * yPt) << ' ' << (yPt - sn * xPt - cs * yPt) << " cm\n";
        drawText(s, fn, pt, xPt, yPt, txt, fonts);
        s << "Q\n";
    } else {
        drawText(s, fn, pt, xPt, yPt, txt, fonts);
    }
}

std::string toAsciiUpperPdf(std::string s) {
    for (char& ch : s) {
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    }
    return s;
}

void drawCalendarGridPdf(std::ostringstream& s, const Coord& co,
                         double gx, double gy, double gw, double gh,
                         const calendar::MonthGrid& month,
                         const CmykPdfOptions& opts,
                         const CmykTuple& accent,
                         const PdfGridStyle& style = {},
                         PdfFontPack* fonts = nullptr) {
    double headerH = style.isMini ? std::max(3.5, gh * 0.145) : std::max(7.0, gh * 0.14);
    double dowH = style.isMini
                      ? std::max(3.0, gh * 0.11)
                      : std::max(opts.bilingualWeekdays ? 7.5 : 5.5, gh * (opts.bilingualWeekdays ? 0.12 : 0.10));
    double bodyY = gy + headerH + dowH;
    double bodyH = std::max(1.0, gh - headerH - dowH);

    // Header band
    setFillCmyk(s, accent.c, accent.m, accent.y, accent.k);
    s << co.x(gx) << ' ' << co.yRect(gy, headerH) << ' ' << mmToPt(gw) << ' ' << mmToPt(headerH) << " re f\n";
    double badgeW = style.monthBadge ? std::max(headerH * 1.15, std::min(gw * 0.16, 16.0)) : 0.0;
    CmykTuple mCol = style.monthColor.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.0}
                                              : hexToCmykPdf(style.monthColor, {0.0, 0.0, 0.0, 0.0});
    const char* mFn = pdfFontKey(style.monthBold, style.monthItalic);
    double hdrPt = (style.monthSizePt > 0.5)
                       ? std::clamp(style.monthSizePt, 4.0, 120.0)
                       : std::max(style.isMini ? 4.2 : 6.0, mmToPt(headerH * 0.52));
    if (style.monthBadge) {
        setFillCmyk(s, std::min(1.0, accent.c + 0.12), std::min(1.0, accent.m + 0.12),
                    std::min(1.0, accent.y + 0.12), std::min(1.0, accent.k + 0.25));
        s << co.x(gx) << ' ' << co.yRect(gy, headerH) << ' ' << mmToPt(badgeW) << ' ' << mmToPt(headerH) << " re f\n";
        setFillCmyk(s, mCol.c, mCol.m, mCol.y, mCol.k);
        std::string bTxt = (month.month < 10 ? "0" : "") + std::to_string(month.month);
        drawText(s, mFn, hdrPt, co.x(gx + badgeW * 0.22), co.yTop(gy + headerH * 0.69), bTxt, fonts);
    }
    setFillCmyk(s, mCol.c, mCol.m, mCol.y, mCol.k);
    std::string mLabel = opts.primaryDict.lookup("month." + std::to_string(month.month), monthNameEn(month.month));
    std::string hdrTxt = style.isMini ? mLabel : (mLabel + " " + std::to_string(month.year));
    double mEstW = measurePdfRunWidthPt(mFn, hdrPt, hdrTxt, fonts) / kPtPerMm;
    double mPadMm = style.isMini ? 1.8 : 3.5;
    double mXMm = gx + badgeW + mPadMm;
    if (style.monthAlign == "center") mXMm = gx + badgeW + (gw - badgeW - mEstW) * 0.5;
    else if (style.monthAlign == "right") mXMm = gx + gw - mEstW - mPadMm;
    mXMm += style.monthOffsetXMm;
    double mYMm = gy + headerH * 0.68 + style.monthOffsetYMm;
    drawTextWithRot(s, mFn, hdrPt, co.x(mXMm), co.yTop(mYMm), style.monthRotDeg, hdrTxt, fonts);

    // Optional bilingual lunar month subtitle on header right
    bool useMteiHeader = (opts.secondaryWeekdayLocale == localization::LocaleId::MniMtei);
    if (opts.bilingualWeekdays && !style.isMini && fonts &&
        ((useMteiHeader && fonts->meitei && fonts->meitei->isLoaded()) ||
         (!useMteiHeader && fonts->bengali && fonts->bengali->isLoaded()))) {
        static constexpr const char* kMNamesBeng[12] = {
            "জানুয়ারী","ফেব্রুয়ারী","মার্চ","এপ্রিল","মে","জুন",
            "জুলাই","আগস্ট","সেপ্টেম্বর","অক্টোবর","নভেম্বর","ডিসেম্বর"
        };
        static constexpr const char* kMNamesMtei[12] = {
            "ꯖꯥꯅꯨꯋꯥꯔꯤ","ꯐꯦꯕ꯭ꯔꯨꯋꯥꯔꯤ","ꯃꯥꯔ꯭ꯆ","ꯑꯦꯄ꯭ꯔꯤꯜ","ꯃꯦ","ꯖꯨꯟ",
            "ꯖꯨꯂꯥꯏ","ꯑꯣꯒꯁ꯭ꯠ","ꯁꯦꯞꯇꯦꯝꯕꯔ","ꯑꯣꯛꯇꯣꯕꯔ","ꯅꯚꯦꯝꯕꯔ","ꯗꯤꯁꯦꯝꯕꯔ"
        };
        if (month.month >= 1 && month.month <= 12) {
            std::string secLbl = useMteiHeader ? kMNamesMtei[month.month - 1] : kMNamesBeng[month.month - 1];
            double secPt = (style.subMonthSizePt > 0.5)
                               ? std::clamp(style.subMonthSizePt, 4.0, 72.0)
                               : std::max(4.5, mmToPt(headerH * 0.34));
            CmykTuple smCol = style.subMonthColor.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.0}
                                                          : hexToCmykPdf(style.subMonthColor, {0.0, 0.0, 0.0, 0.0});
            setFillCmyk(s, smCol.c, smCol.m, smCol.y, smCol.k);
            double smXMm = gx + gw * 0.62 + style.subMonthOffsetXMm;
            double smYMm = gy + headerH * 0.68 + style.subMonthOffsetYMm;
            drawTextWithRot(s, style.subMonthItalic ? "F3" : "F1", secPt,
                            co.x(smXMm), co.yTop(smYMm), style.subMonthRotDeg, secLbl, fonts);
        }
    }

    // Weekday strip
    double cellW = gw / 7.0;
    double cellH = bodyH / static_cast<double>(std::max(1, month.rows));
    CmykTuple wdBg = hexToCmykPdf(style.weekdayBg, {0.04, 0.02, 0.0, 0.03});
    setFillCmyk(s, wdBg.c, wdBg.m, wdBg.y, wdBg.k);
    s << co.x(gx) << ' ' << co.yRect(gy + headerH, dowH) << ' ' << mmToPt(gw) << ' ' << mmToPt(dowH) << " re f\n";
    int startDow = static_cast<int>(month.firstWeekday);
    bool hasSunBg = !style.sunHeaderBg.empty();
    CmykTuple sunBg = hasSunBg ? hexToCmykPdf(style.sunHeaderBg, {0.0, 0.90, 0.85, 0.12}) : CmykTuple{};
    static constexpr const char* kBengDow[7] = {
        "নোংমাইজিং", "নিংথৌকাবা", "লৈপাকপোকপা", "য়ুমশকৈশা", "শগোলশেল", "ইরাই", "থাংজ"
    };
    static constexpr const char* kMteiDow[7] = {
        "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "ꯅꯤꯡꯊꯧꯀꯥꯕ", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "ꯌꯨꯝꯁꯀꯩꯁ", "ꯁꯒꯣꯜꯁꯦꯜ", "ꯏꯔꯥꯏ", "ꯊꯥꯡꯖ"
    };
    bool showBilingDow = opts.bilingualWeekdays && !style.isMini && fonts &&
                         ((useMteiHeader && fonts->meitei && fonts->meitei->isLoaded()) ||
                          (!useMteiHeader && fonts->bengali && fonts->bengali->isLoaded()));
    double dowPt = (style.weekdaySizePt > 0.5)
                       ? std::clamp(style.weekdaySizePt, 3.0, 48.0)
                       : std::max(style.isMini ? 2.8 : 4.0, mmToPt(dowH * (showBilingDow ? 0.34 : 0.44)));
    const char* wdFn = pdfFontKey(style.weekdayBold, style.weekdayItalic);
    CmykTuple wdCol = style.weekdayColor.empty() ? CmykTuple{0.25, 0.15, 0.0, 0.78}
                                                 : hexToCmykPdf(style.weekdayColor, {0.25, 0.15, 0.0, 0.78});
    CmykTuple sunCol = style.sunColor.empty() ? CmykTuple{0.0, 0.92, 0.85, 0.15}
                                              : hexToCmykPdf(style.sunColor, {0.0, 0.92, 0.85, 0.15});
    for (int c = 0; c < 7; ++c) {
        int wd = (startDow + c) % 7;
        if (wd == 0 && hasSunBg) {
            setFillCmyk(s, sunBg.c, sunBg.m, sunBg.y, sunBg.k);
            s << co.x(gx + c * cellW) << ' ' << co.yRect(gy + headerH, dowH) << ' ' << mmToPt(cellW) << ' ' << mmToPt(dowH) << " re f\n";
        }
        std::string wLabel = opts.primaryDict.lookup("weekday." + std::to_string(wd) + ".short", weekdayShortEn(wd));
        if (wd == 0 && hasSunBg) setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
        else if (wd == 0) setFillCmyk(s, sunCol.c, sunCol.m, sunCol.y, sunCol.k);
        else setFillCmyk(s, wdCol.c, wdCol.m, wdCol.y, wdCol.k);
        if (showBilingDow) {
            drawTextWithRot(s, wdFn, dowPt,
                            co.x(gx + c * cellW + cellW * 0.26 + style.weekdayOffsetXMm),
                            co.yTop(gy + headerH + dowH * 0.44 + style.weekdayOffsetYMm),
                            style.weekdayRotDeg, wLabel, fonts);
            double subPt = (style.weekdaySizePt > 0.5)
                               ? std::max(3.0, dowPt * 0.78)
                               : std::max(3.2, std::min(mmToPt(dowH * 0.28), mmToPt(cellW * 0.14)));
            drawTextWithRot(s, style.weekdayItalic ? "F3" : "F1", subPt,
                            co.x(gx + c * cellW + cellW * 0.14 + style.weekdayOffsetXMm),
                            co.yTop(gy + headerH + dowH * 0.84 + style.weekdayOffsetYMm),
                            style.weekdayRotDeg, useMteiHeader ? kMteiDow[wd] : kBengDow[wd], fonts);
        } else {
            drawTextWithRot(s, wdFn, dowPt,
                            co.x(gx + c * cellW + cellW * (style.isMini ? 0.14 : 0.22) + style.weekdayOffsetXMm),
                            co.yTop(gy + headerH + dowH * 0.68 + style.weekdayOffsetYMm),
                            style.weekdayRotDeg, wLabel, fonts);
        }
    }

    // Cells
    setStrokeCmyk(s, 0.08, 0.04, 0.0, 0.18);
    s << (style.isMini ? "0.25 w\n" : "0.4 w\n");
    CmykTuple dCol = style.dateColor.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.95}
                                             : hexToCmykPdf(style.dateColor, {0.0, 0.0, 0.0, 0.95});
    CmykTuple dSunCol = style.dateSunColor.empty() ? CmykTuple{0.0, 0.92, 0.85, 0.15}
                                                   : hexToCmykPdf(style.dateSunColor, {0.0, 0.92, 0.85, 0.15});
    CmykTuple thCol = style.thabanColor.empty() ? CmykTuple{0.15, 0.08, 0.0, 0.68}
                                                : hexToCmykPdf(style.thabanColor, {0.15, 0.08, 0.0, 0.68});
    CmykTuple holCol = style.holidayColor.empty() ? CmykTuple{0.0, 0.92, 0.85, 0.15}
                                                  : hexToCmykPdf(style.holidayColor, {0.0, 0.92, 0.85, 0.15});
    double numPt = (style.dateSizePt > 0.5)
                       ? std::clamp(style.dateSizePt, 3.5, 96.0)
                       : std::max(style.isMini ? 3.2 : 4.5,
                                  std::min(mmToPt(cellH * (style.isMini ? 0.48 : 0.38)), mmToPt(cellW * 0.34)));
    for (const auto& cell : month.cells) {
        double cx = gx + cell.col * cellW;
        double cy = bodyY + cell.row * cellH;
        int wd = calendar::weekdaySundayZero(cell.date);
        bool isSun = (wd == 0);
        bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

        if (cell.isContext) {
            if (opts.showAdjacentDates) setFillCmyk(s, 0.02, 0.01, 0.0, 0.02);
            else setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
        } else if (hasHol) {
            setFillCmyk(s, 0.0, 0.07, 0.05, 0.0);
        } else if (isSun) {
            setFillCmyk(s, 0.0, 0.04, 0.07, 0.0);
        } else {
            setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
        }
        s << co.x(cx) << ' ' << co.yRect(cy, cellH) << ' ' << mmToPt(cellW) << ' ' << mmToPt(cellH) << " re B\n";

        if (cell.isContext && !opts.showAdjacentDates) continue;

        if (cell.isContext) setFillCmyk(s, 0.0, 0.0, 0.0, 0.35);
        else if (isSun || hasHol) setFillCmyk(s, dSunCol.c, dSunCol.m, dSunCol.y, dSunCol.k);
        else setFillCmyk(s, dCol.c, dCol.m, dCol.y, dCol.k);

        std::string dayStr = std::to_string(cell.date.day);
        double dEstW = static_cast<double>(dayStr.size()) * (numPt / kPtPerMm) * 0.52;
        double dXMm = cx + cellW * (style.isMini ? 0.22 : 0.12);
        if (style.dateAlign == "center") dXMm = cx + (cellW - dEstW) * 0.5;
        else if (style.dateAlign == "right") dXMm = cx + cellW - dEstW - cellW * 0.10;
        dXMm += style.dateOffsetXMm;
        double dYMm = cy + cellH * (style.isMini ? 0.62 : 0.44) + style.dateOffsetYMm;
        drawTextWithRot(s, pdfFontKey(style.dateBold && !cell.isContext, style.dateItalic), numPt,
                        co.x(dXMm), co.yTop(dYMm), style.dateRotDeg, dayStr, fonts);

        if (opts.showThaban && !cell.isContext && !cell.thaban.empty()) {
            const auto& te = cell.thaban[0];
            if (!style.isMini) {
                std::string tLabel;
                if (opts.thabanScript == localization::LocaleId::MniMtei && !te.displayMtei.empty()) tLabel = te.displayMtei;
                else if (opts.thabanScript == localization::LocaleId::MniBeng && !te.displayBeng.empty()) tLabel = te.displayBeng;
                else tLabel = !te.rawLabel.empty() ? te.rawLabel : (!te.displayMtei.empty() ? te.displayMtei : te.displayBeng);
                if (!tLabel.empty()) {
                    setFillCmyk(s, thCol.c, thCol.m, thCol.y, thCol.k);
                    double tPt = (style.thabanSizePt > 0.5)
                                     ? std::clamp(style.thabanSizePt, 3.0, 36.0)
                                     : std::max(3.2, std::min(mmToPt(cellH * 0.13), mmToPt(cellW * 0.11)));
                    double ty = hasHol ? (cy + cellH - std::max(4.6, cellH * 0.20)) : (cy + cellH - 1.8);
                    drawText(s, "F1", tPt, co.x(cx + cellW * 0.08), co.yTop(ty), tLabel, fonts);
                }
            }
            if (!te.phase.empty()) {
                const auto& phase = te.phase;
                bool isFull = phase.find("Purnima") != std::string::npos || phase.find("Full") != std::string::npos;
                bool isNew = phase.find("Thashi") != std::string::npos || phase.find("New") != std::string::npos;
                bool isEkadashi = phase.find("Ekadashi") != std::string::npos;
                double mr = style.isMini ? std::min(0.85, cellH * 0.11) : 1.2;
                if (isFull || isNew) {
                    setStrokeCmyk(s, 0.0, 0.0, 0.0, 0.95);
                    if (isNew) setFillCmyk(s, 0.0, 0.0, 0.0, 0.95);
                    else setFillCmyk(s, 0.0, 0.0, 0.0, 0.0);
                    s << (style.isMini ? "0.3 w\n" : "0.5 w\n");
                    drawCircle(s, co.x(cx + cellW - mr - 0.8), co.yTop(cy + mr + 0.8), mmToPt(mr), true, true);
                } else if (isEkadashi) {
                    drawEkadashiCrescent(s, co.x(cx + cellW - (style.isMini ? 1.8 : 3.0)),
                                         co.yTop(cy + (style.isMini ? 1.8 : 3.0)),
                                         mmToPt(style.isMini ? 1.0 : 1.6));
                }
            }
        }
        if (hasHol && !style.isMini) {
            setFillCmyk(s, holCol.c, holCol.m, holCol.y, holCol.k);
            std::string hName = cell.holidays[0].nameEn;
            if (hName.size() > 15) hName = hName.substr(0, 14) + ".";
            double hPt = (style.holidaySizePt > 0.5)
                             ? std::clamp(style.holidaySizePt, 3.0, 36.0)
                             : std::max(3.2, std::min(mmToPt(cellH * 0.13), mmToPt(cellW * 0.11)));
            drawText(s, style.holidayBold ? "F2" : "F1", hPt, co.x(cx + cellW * 0.08), co.yTop(cy + cellH - 1.5), hName, fonts);
        }
    }
}

void drawLegendPdf(std::ostringstream& s, const Coord& co,
                   double x, double y, double w, double h,
                   const document::DocObject& obj,
                   const CmykTuple& accent,
                   const calendar::CalendarModel& calendar,
                   const calendar::MonthGrid* month) {
    std::string lStyle = parseMetaStrPdf(obj, "legendStyle");
    if (lStyle.empty() && obj.id == "cover-holidays") lStyle = "table";

    double ltPt = parseMetaDoublePdf(obj, "legTitleSizePt", 0.0);
    bool ltBold = (parseMetaStrPdf(obj, "legTitleBold", "1") == "1");
    bool ltItalic = (parseMetaStrPdf(obj, "legTitleItalic", "0") == "1");
    std::string ltColHex = parseMetaStrPdf(obj, "legTitleColor");
    const char* ltFn = pdfFontKey(ltBold, ltItalic);

    double lbPt = parseMetaDoublePdf(obj, "legBodySizePt", 0.0);
    bool lbBold = (parseMetaStrPdf(obj, "legBodyBold", "0") == "1");
    bool lbItalic = (parseMetaStrPdf(obj, "legBodyItalic", "0") == "1");
    std::string lbColHex = parseMetaStrPdf(obj, "legBodyColor");
    const char* lbFn = pdfFontKey(lbBold, lbItalic);

    if (lStyle == "inline") {
        setFillCmyk(s, 0.03, 0.01, 0.0, 0.02);
        setStrokeCmyk(s, 0.10, 0.05, 0.0, 0.16);
        s << "0.35 w\n" << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";
        std::string strip;
        if (month) {
            for (const auto& cell : month->cells) {
                if (cell.isContext || cell.holidays.empty()) continue;
                for (const auto& hEntry : cell.holidays) {
                    if (!strip.empty()) strip += "  |  ";
                    strip += std::to_string(cell.date.day) + " " + hEntry.nameEn;
                }
            }
        }
        if (strip.empty()) strip = "No public holidays this month";
        double fPt = (lbPt > 0.5) ? std::clamp(lbPt, 3.5, 48.0) : std::clamp(mmToPt(h * 0.34), 3.8, 7.0);
        size_t maxChars = static_cast<size_t>(std::max(12.0, ((w - 4.0) * kPtPerMm) / (fPt * 0.56)));
        if (strip.size() > maxChars) strip = strip.substr(0, maxChars - 2) + "..";
        CmykTuple c = lbColHex.empty() ? CmykTuple{0.0, 0.90, 0.85, 0.18} : hexToCmykPdf(lbColHex, {0.0, 0.90, 0.85, 0.18});
        setFillCmyk(s, c.c, c.m, c.y, c.k);
        drawText(s, lbPt > 0.5 ? lbFn : "F2", fPt, co.x(x + 2.0), co.yTop(y + h * 0.62), strip);
        return;
    }

    if (lStyle == "advisory") {
        setFillCmyk(s, 0.0, 0.0, 0.10, 0.0);
        setStrokeCmyk(s, accent.c, accent.m, accent.y, accent.k);
        s << "0.7 w\n" << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";
        double pillH = std::clamp(h * 0.14, 5.0, 9.0);
        setFillCmyk(s, accent.c, accent.m, accent.y, accent.k);
        s << co.x(x) << ' ' << co.yRect(y, pillH) << ' ' << mmToPt(w) << ' ' << mmToPt(pillH) << " re f\n";
        CmykTuple tc = ltColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.0} : hexToCmykPdf(ltColHex, {0.0, 0.0, 0.0, 0.0});
        setFillCmyk(s, tc.c, tc.m, tc.y, tc.k);
        double tPt = (ltPt > 0.5) ? std::clamp(ltPt, 4.0, 48.0) : std::clamp(mmToPt(pillH * 0.45), 5.0, 10.0);
        drawText(s, ltFn, tPt, co.x(x + 2.5), co.yTop(y + pillH * 0.68), obj.name);
        auto lines = splitLinesPdf(obj.text);
        double availH = std::max(4.0, h - pillH - 3.0);
        double rowStep = std::clamp(availH / std::max<size_t>(1, lines.size() + 1), 2.8, 7.5);
        double fPt = (lbPt > 0.5) ? std::clamp(lbPt, 3.5, 48.0) : std::clamp(mmToPt(rowStep * 0.46), 4.5, 10.0);
        double stepY = std::max(rowStep, (fPt / kPtPerMm) * 1.25);
        double ly = y + pillH + stepY * 0.85;
        CmykTuple bc = lbColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.88} : hexToCmykPdf(lbColHex, {0.0, 0.0, 0.0, 0.88});
        setFillCmyk(s, bc.c, bc.m, bc.y, bc.k);
        for (const auto& ln : lines) {
            if (ln.empty() || ly > y + h - 1.5) continue;
            drawText(s, lbFn, fPt, co.x(x + 2.8), co.yTop(ly), "- " + ln);
            ly += stepY;
        }
        return;
    }

    if (lStyle == "multicolumn") {
        setFillCmyk(s, accent.c, accent.m, accent.y, accent.k);
        s << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re f\n";
        double hdrH = std::clamp(h * 0.14, 4.5, 7.5);
        CmykTuple tc = ltColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.0} : hexToCmykPdf(ltColHex, {0.0, 0.0, 0.0, 0.0});
        setFillCmyk(s, tc.c, tc.m, tc.y, tc.k);
        double tPt = (ltPt > 0.5) ? std::clamp(ltPt, 4.0, 48.0) : std::clamp(mmToPt(hdrH * 0.50), 5.5, 10.0);
        drawText(s, ltFn, tPt, co.x(x + 2.8), co.yTop(y + hdrH * 0.72), obj.name);
        std::vector<std::string> entries;
        for (const auto& m : calendar.months) {
            for (const auto& cell : m.cells) {
                if (cell.isContext || cell.holidays.empty()) continue;
                for (const auto& hEntry : cell.holidays) {
                    std::string e = std::to_string(cell.date.day) + " " + monthNameEn(m.month).substr(0, 3) + ": " + hEntry.nameEn;
                    if (e.size() > 28) e = e.substr(0, 27) + ".";
                    entries.push_back(e);
                }
            }
        }
        int cols = (w > 260.0) ? 4 : ((w > 150.0) ? 3 : 2);
        double colW = (w - 6.0) / cols;
        double bodyH = std::max(4.0, h - hdrH - 2.0);
        int perCol = std::max(1, static_cast<int>((entries.size() + cols - 1) / cols));
        double rowStep = std::clamp(bodyH / perCol, 2.1, 4.0);
        double fPt = (lbPt > 0.5) ? std::clamp(lbPt, 3.0, 36.0) : std::clamp(mmToPt(rowStep * 0.62), 3.8, 7.5);
        double stepY = std::max(rowStep, (fPt / kPtPerMm) * 1.18);
        CmykTuple bc = lbColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.0} : hexToCmykPdf(lbColHex, {0.0, 0.0, 0.0, 0.0});
        setFillCmyk(s, bc.c, bc.m, bc.y, bc.k);
        for (size_t idx = 0; idx < entries.size(); ++idx) {
            int c = static_cast<int>(idx) / perCol;
            int r = static_cast<int>(idx) % perCol;
            if (c >= cols) break;
            double ey = y + hdrH + 2.0 + r * stepY + stepY * 0.5;
            if (ey > y + h - 1.0) continue;
            drawText(s, lbFn, fPt, co.x(x + 2.8 + c * colW), co.yTop(ey), entries[idx]);
        }
        return;
    }

    setFillCmyk(s, 0.03, 0.01, 0.0, 0.02);
    setStrokeCmyk(s, 0.10, 0.05, 0.0, 0.16);
    s << "0.5 w\n" << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";

    if (lStyle == "table") {
        setFillCmyk(s, 0.88, 0.65, 0.0, 0.25);
        s << co.x(x) << ' ' << co.yRect(y, 6.0) << ' ' << mmToPt(w) << ' ' << mmToPt(6.0) << " re f\n";
        CmykTuple tc = ltColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.0} : hexToCmykPdf(ltColHex, {0.0, 0.0, 0.0, 0.0});
        setFillCmyk(s, tc.c, tc.m, tc.y, tc.k);
        double tPt = (ltPt > 0.5) ? std::clamp(ltPt, 4.0, 48.0) : mmToPt(2.8);
        drawText(s, ltFn, tPt, co.x(x + 3.0), co.yTop(y + 4.1), "PUBLIC HOLIDAYS & FESTIVALS");

        double ly = y + 9.2;
        setFillCmyk(s, 0.20, 0.12, 0.0, 0.72);
        drawText(s, "F2", mmToPt(2.0), co.x(x + 2.5), co.yTop(ly), "#");
        drawText(s, "F2", mmToPt(2.0), co.x(x + 10.0), co.yTop(ly), "Holiday");
        drawText(s, "F2", mmToPt(2.0), co.x(x + w * 0.64), co.yTop(ly), "Date");
        drawText(s, "F2", mmToPt(2.0), co.x(x + w * 0.82), co.yTop(ly), "Type");
        ly += 3.8;
        double bPt = (lbPt > 0.5) ? std::clamp(lbPt, 3.0, 36.0) : mmToPt(1.9);
        double stepY = std::max(3.2, (bPt / kPtPerMm) * 1.45);
        CmykTuple bc = lbColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.85} : hexToCmykPdf(lbColHex, {0.0, 0.0, 0.0, 0.85});
        int sl = 1;
        for (const auto& m : calendar.months) {
            for (const auto& cell : m.cells) {
                if (cell.isContext || cell.holidays.empty()) continue;
                for (const auto& hEntry : cell.holidays) {
                    if (ly > y + h - 2.0) break;
                    if (sl % 2 == 0) {
                        setFillCmyk(s, 0.06, 0.04, 0.0, 0.0);
                        s << co.x(x + 1.0) << ' ' << co.yRect(ly - stepY * 0.72, stepY) << ' ' << mmToPt(w - 2.0) << ' ' << mmToPt(stepY) << " re f\n";
                    }
                    std::string hn = hEntry.nameEn;
                    if (hn.size() > 30) hn = hn.substr(0, 29) + ".";
                    std::string ds = std::to_string(cell.date.day) + " " + monthNameEn(m.month).substr(0, 3);
                    std::string cat = hEntry.category.empty() ? "Holiday" : hEntry.category;
                    if (cat.size() > 10) cat = cat.substr(0, 10);
                    setFillCmyk(s, bc.c, bc.m, bc.y, bc.k);
                    drawText(s, lbFn, bPt, co.x(x + 2.5), co.yTop(ly), std::to_string(sl));
                    drawText(s, lbFn, bPt, co.x(x + 10.0), co.yTop(ly), hn);
                    setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
                    drawText(s, "F2", bPt, co.x(x + w * 0.64), co.yTop(ly), ds);
                    setFillCmyk(s, 0.0, 0.0, 0.0, 0.65);
                    drawText(s, "F1", std::max(3.0, bPt * 0.95), co.x(x + w * 0.82), co.yTop(ly), cat);
                    ly += stepY;
                    ++sl;
                }
            }
        }
    } else {
        CmykTuple tc = ltColHex.empty() ? CmykTuple{0.20, 0.12, 0.0, 0.72} : hexToCmykPdf(ltColHex, {0.20, 0.12, 0.0, 0.72});
        setFillCmyk(s, tc.c, tc.m, tc.y, tc.k);
        double tPt = (ltPt > 0.5) ? std::clamp(ltPt, 4.0, 48.0) : mmToPt(2.8);
        drawText(s, ltFn, tPt, co.x(x + 2.5), co.yTop(y + (tPt / kPtPerMm) * 1.45), "HOLIDAYS & EVENTS");
        if (!month) return;
        double bPt = (lbPt > 0.5) ? std::clamp(lbPt, 3.0, 36.0) : mmToPt(2.2);
        double stepY = std::max(3.7, (bPt / kPtPerMm) * 1.5);
        double ly = y + (tPt / kPtPerMm) * 1.45 + stepY * 1.05;
        CmykTuple bc = lbColHex.empty() ? CmykTuple{0.0, 0.0, 0.0, 0.88} : hexToCmykPdf(lbColHex, {0.0, 0.0, 0.0, 0.88});
        int shown = 0;
        for (const auto& cell : month->cells) {
            if (cell.isContext || cell.holidays.empty()) continue;
            for (const auto& hEntry : cell.holidays) {
                if (ly > y + h - 2.0 || shown >= 8) break;
                setFillCmyk(s, 0.0, 0.92, 0.85, 0.15);
                drawCircle(s, co.x(x + 3.5), co.yTop(ly - (bPt / kPtPerMm) * 0.35), mmToPt(0.8), true, false);
                setFillCmyk(s, bc.c, bc.m, bc.y, bc.k);
                std::string label = std::to_string(cell.date.day) + " - " + hEntry.nameEn;
                if (label.size() > 36) label = label.substr(0, 35) + ".";
                drawText(s, lbFn, bPt, co.x(x + 5.8), co.yTop(ly), label);
                ly += stepY;
                ++shown;
            }
        }
    }
}

void drawMarks(std::ostringstream& s, const CmykPageBoxesPt& b, double bleedPt,
               bool crop, bool reg, bool colorBar) {
    setStrokeCmyk(s, 1.0, 1.0, 1.0, 1.0);
    setFillCmyk(s, 1.0, 1.0, 1.0, 1.0);
    s << "0.5 w\n";
    double len = mmToPt(6.0);
    double gap = bleedPt + mmToPt(1.5);

    if (crop) {
        auto line = [&](double x1, double y1, double x2, double y2) {
            s << x1 << ' ' << y1 << " m " << x2 << ' ' << y2 << " l S\n";
        };
        line(b.trimX0 - gap - len, b.trimY0, b.trimX0 - gap, b.trimY0);
        line(b.trimX0, b.trimY0 - gap - len, b.trimX0, b.trimY0 - gap);
        line(b.trimX1 + gap, b.trimY0, b.trimX1 + gap + len, b.trimY0);
        line(b.trimX1, b.trimY0 - gap - len, b.trimX1, b.trimY0 - gap);
        line(b.trimX0 - gap - len, b.trimY1, b.trimX0 - gap, b.trimY1);
        line(b.trimX0, b.trimY1 + gap, b.trimX0, b.trimY1 + gap + len);
        line(b.trimX1 + gap, b.trimY1, b.trimX1 + gap + len, b.trimY1);
        line(b.trimX1, b.trimY1 + gap, b.trimX1, b.trimY1 + gap + len);
    }

    if (reg) {
        auto target = [&](double cx, double cy) {
            double r = mmToPt(2.0);
            double arm = mmToPt(3.4);
            drawCircle(s, cx, cy, r, false, true);
            s << (cx - arm) << ' ' << cy << " m " << (cx + arm) << ' ' << cy << " l S\n";
            s << cx << ' ' << (cy - arm) << " m " << cx << ' ' << (cy + arm) << " l S\n";
        };
        double mx = (b.trimX0 + b.trimX1) * 0.5;
        double my = (b.trimY0 + b.trimY1) * 0.5;
        double off = bleedPt + mmToPt(5.0);
        target(mx, b.trimY1 + off);
        target(mx, b.trimY0 - off);
        target(b.trimX0 - off, my);
        target(b.trimX1 + off, my);
    }

    if (colorBar) {
        static constexpr double kSwatches[8][4] = {
            {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1},
            {1,1,0,0}, {0,1,1,0}, {1,0,1,0}, {0,0,0,0.5}
        };
        double bw = mmToPt(6.0);
        double bh = mmToPt(3.2);
        double sx = b.trimX0 + mmToPt(12.0);
        double sy = b.trimY1 + bleedPt + mmToPt(3.2);
        setStrokeCmyk(s, 0.0, 0.0, 0.0, 0.8);
        s << "0.3 w\n";
        for (int i = 0; i < 8; ++i) {
            setFillCmyk(s, kSwatches[i][0], kSwatches[i][1], kSwatches[i][2], kSwatches[i][3]);
            s << (sx + i * bw) << ' ' << sy << ' ' << bw << ' ' << bh << " re B\n";
        }
    }
}

} // namespace

CmykTuple CmykPdfWriter::toCmyk(const document::Color& col) {
    if (col.space == document::ColorSpace::CMYK) {
        return {std::clamp(col.c, 0.0, 1.0), std::clamp(col.m, 0.0, 1.0),
                std::clamp(col.y, 0.0, 1.0), std::clamp(col.k, 0.0, 1.0)};
    }
    double r = std::clamp(col.r / 255.0, 0.0, 1.0);
    double g = std::clamp(col.g / 255.0, 0.0, 1.0);
    double b = std::clamp(col.b / 255.0, 0.0, 1.0);
    double k = 1.0 - std::max({r, g, b});
    if (k >= 0.9999) return {0.0, 0.0, 0.0, 1.0};
    return {(1.0 - r - k) / (1.0 - k), (1.0 - g - k) / (1.0 - k), (1.0 - b - k) / (1.0 - k), k};
}

std::string CmykPrepressReport::toJson() const {
    core::JsonValue root(core::JsonValue::Object{});
    root["ok"] = ok;
    root["pageCount"] = pageCount;
    root["embeddedImageCount"] = embeddedImageCount;
    root["embeddedUnicodeFontCount"] = embeddedUnicodeFontCount;
    root["colorSpace"] = std::string("DeviceCMYK");
    root["usesDeviceCmyk"] = usesDeviceCmyk;
    root["hasMediaBox"] = hasMediaBox;
    root["hasBleedBox"] = hasBleedBox;
    root["hasTrimBox"] = hasTrimBox;
    root["hasRegistrationMarks"] = hasRegistrationMarks;
    root["hasColorBar"] = hasColorBar;
    root["outputPath"] = outputPath;
    root["sha256"] = sha256;
    if (!error.empty()) root["error"] = error;

    core::JsonValue::Array boxes;
    for (const auto& b : pageBoxes) {
        core::JsonValue item(core::JsonValue::Object{});
        item["mediaWidthPt"] = b.mediaW;
        item["mediaHeightPt"] = b.mediaH;
        item["trimWidthMm"] = (b.trimX1 - b.trimX0) / kPtPerMm;
        item["trimHeightMm"] = (b.trimY1 - b.trimY0) / kPtPerMm;
        item["bleedWidthMm"] = (b.bleedX1 - b.bleedX0) / kPtPerMm;
        item["bleedHeightMm"] = (b.bleedY1 - b.bleedY0) / kPtPerMm;
        boxes.push_back(std::move(item));
    }
    root["pages"] = std::move(boxes);
    return root.dump(true);
}

std::string CmykPdfWriter::exportDocumentBytes(
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const CmykPdfOptions& opts,
    CmykPrepressReport& reportOut
) {
    reportOut = CmykPrepressReport{};
    if (doc.pages.empty()) {
        reportOut.error = "Document has no pages to export.";
        return "";
    }

    // 1: Catalog, 2: Pages, 3: F1 Helvetica, 4: F2 Helvetica-Bold, 5: F3 Helvetica-Oblique, 6: F4 Helvetica-BoldOblique
    std::vector<std::string> objects;
    objects.resize(6);

    TtfFont meiteiFont;
    TtfFont bengaliFont;
    TtfFont devanagariFont;
    auto dPath = resolveBundledFontPath("NotoSansDevanagari-Regular.ttf", opts.devanagariFontPath);
    if (!dPath.empty()) devanagariFont.loadFromFile(dPath, "OmegaNotoDevanagari");
    std::string mPath = resolveBundledFontPath("NotoSansMeeteiMayek-Regular.ttf", opts.meiteiFontPath);
    std::string bPath = resolveBundledFontPath("NotoSansBengali-Regular.ttf", opts.bengaliFontPath);
    if (!mPath.empty()) meiteiFont.loadFromFile(mPath, "OmegaNotoMeeteiMayek");
    if (!bPath.empty()) bengaliFont.loadFromFile(bPath, "OmegaNotoBengali");
    PdfFontPack fontPack{meiteiFont.isLoaded() ? &meiteiFont : nullptr,
                         bengaliFont.isLoaded() ? &bengaliFont : nullptr,
                         devanagariFont.isLoaded() ? &devanagariFont : nullptr};

    // Cache embedded image XObject IDs by assetPath so repeated logos are stored only once.
    std::map<std::string, int> embeddedXObjIds;
    std::map<int, std::pair<int, int>> imageSizes;
    auto ensureImageXObject = [&](const std::string& assetPath) -> int {
        if (assetPath.empty()) return 0;
        if (auto it = embeddedXObjIds.find(assetPath); it != embeddedXObjIds.end()) return it->second;

        EmbeddedRasterImage decoded;
        const EmbeddedRasterImage* img = nullptr;
        if (auto ri = opts.rasterImages.find(assetPath); ri != opts.rasterImages.end()) {
            img = &ri->second;
        } else if (auto ai = doc.assets.find(assetPath); ai != doc.assets.end()) {
            if (decodeJpeg(ai->second, decoded) || decodeBmp(ai->second, decoded) ||
                tryDecodePngToRgb(ai->second, decoded)) img = &decoded;
        }
        if (!img || img->width <= 0 || img->height <= 0 ||
            (img->components != 3 && img->components != 4) ||
            img->rawPixels.size() != size_t(img->width) * img->height * img->components) return 0;

        std::string converted;
        if (img->components == 3) {
            converted.reserve(size_t(img->width) * img->height * 4);
            const auto* rgb = reinterpret_cast<const unsigned char*>(img->rawPixels.data());
            for (size_t i = 0; i < img->rawPixels.size(); i += 3) {
                document::Color pixel;
                pixel.space = document::ColorSpace::RGB;
                pixel.r = rgb[i]; pixel.g = rgb[i+1]; pixel.b = rgb[i+2];
                auto ink = CmykPdfWriter::toCmyk(pixel);
                for (double v : {ink.c, ink.m, ink.y, ink.k})
                    converted.push_back(static_cast<char>(std::lround(v * 255)));
            }
        }
        auto compressed = zlibDeflate(img->components == 4 ? img->rawPixels : converted);
        if (compressed.empty()) return 0;
        std::ostringstream xobj;
        xobj << "<< /Type /XObject /Subtype /Image /Width " << img->width
             << " /Height " << img->height << " /ColorSpace /DeviceCMYK"
             << " /BitsPerComponent 8 /Filter /FlateDecode /Length " << compressed.size()
             << " >>\nstream\n" << compressed << "\nendstream";
        objects.push_back(xobj.str());
        ++reportOut.embeddedImageCount;
        const auto id = static_cast<int>(objects.size());
        imageSizes[id] = {img->width, img->height};
        return embeddedXObjIds[assetPath] = id;
    };

    std::vector<int> pageObjIds;
    pageObjIds.reserve(doc.pages.size());

    for (size_t pi = 0; pi < doc.pages.size(); ++pi) {
        const auto& page = doc.pages[pi];
        double trimWMm = document::umToMm(page.boxes.trimBox.w);
        double trimHMm = document::umToMm(page.boxes.trimBox.h);
        double bleedMm = opts.includeBleed ? document::umToMm(page.boxes.bleedUm) : 0.0;
        double marginMm = (opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar)
                              ? (bleedMm + 12.0)
                              : bleedMm;

        double trimW = mmToPt(trimWMm);
        double trimH = mmToPt(trimHMm);
        double bleedPt = mmToPt(bleedMm);
        double marginPt = mmToPt(marginMm);

        CmykPageBoxesPt boxes;
        boxes.mediaW = trimW + 2.0 * marginPt;
        boxes.mediaH = trimH + 2.0 * marginPt;
        boxes.trimX0 = marginPt;
        boxes.trimY0 = marginPt;
        boxes.trimX1 = marginPt + trimW;
        boxes.trimY1 = marginPt + trimH;
        boxes.bleedX0 = marginPt - bleedPt;
        boxes.bleedY0 = marginPt - bleedPt;
        boxes.bleedX1 = marginPt + trimW + bleedPt;
        boxes.bleedY1 = marginPt + trimH + bleedPt;
        reportOut.pageBoxes.push_back(boxes);

        Coord co{boxes.trimX0, boxes.trimY1};
        std::ostringstream cs;
        cs << std::fixed << std::setprecision(3);
        cs << "q\n";

        setFillCmyk(cs, 0.0, 0.0, 0.0, 0.0);
        cs << boxes.bleedX0 << ' ' << boxes.bleedY0 << ' '
           << (boxes.bleedX1 - boxes.bleedX0) << ' ' << (boxes.bleedY1 - boxes.bleedY0) << " re f\n";

        std::vector<const document::DocObject*> sorted;
        for (const auto& o : page.objects) {
            if (o.visible) sorted.push_back(&o);
        }
        std::sort(sorted.begin(), sorted.end(),
                  [](const document::DocObject* a, const document::DocObject* b) {
                      return a->zOrder < b->zOrder;
                  });

        const calendar::MonthGrid* month = findMonthForPage(page, calendar);
        std::map<std::string, int> pageXObjects;

        for (const auto* obj : sorted) {
            double x = document::umToMm(obj->bounds.x);
            double y = document::umToMm(obj->bounds.y);
            double w = document::umToMm(obj->bounds.w);
            double h = document::umToMm(obj->bounds.h);
            CmykTuple fc = toCmyk(obj->fill);

            double objRotDeg = parseMetaDoublePdf(*obj, "rotationDeg", 0.0);
            bool hasObjRot = std::abs(objRotDeg) > 0.05;
            if (hasObjRot) {
                double cxPt = co.x(x + w * 0.5);
                double cyPt = co.yTop(y + h * 0.5);
                double rad = -objRotDeg * 3.14159265358979323846 / 180.0;
                double csVal = std::cos(rad), snVal = std::sin(rad);
                cs << "q " << csVal << ' ' << snVal << ' ' << -snVal << ' ' << csVal << ' '
                   << (cxPt - csVal * cxPt + snVal * cyPt) << ' '
                   << (cyPt - snVal * cxPt - csVal * cyPt) << " cm\n";
            }

            switch (obj->kind) {
                case document::ObjectKind::Rect: {
                    std::string sv = parseMetaStrPdf(*obj, "shapeVariant");
                    bool noFill = (parseMetaStrPdf(*obj, "noFill", "0") == "1");
                    if (!noFill) setFillCmyk(cs, fc.c, fc.m, fc.y, fc.k);
                    bool hasStroke = obj->stroke.has_value();
                    if (hasStroke) {
                        CmykTuple sc = toCmyk(*obj->stroke);
                        setStrokeCmyk(cs, sc.c, sc.m, sc.y, sc.k);
                        cs << std::max(0.25, mmToPt(document::umToMm(obj->strokeWidthUm))) << " w\n";
                    }
                    const char* paintOp = (!noFill && hasStroke) ? "B\n"
                                        : (!noFill ? "f\n"
                                                   : (hasStroke ? "S\n" : nullptr));
                    if (paintOp) {
                        if (!sv.empty() && emitShapePathPdf(cs, co, x, y, w, h, sv)) {
                            if (!noFill && (sv.starts_with("curve:") || document::findAsset(sv))) cs << (hasStroke ? "B*\n" : "f*\n");
                            else cs << paintOp;
                        } else {
                            cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h)
                               << " re " << paintOp;
                        }
                    }
                    break;
                }
                case document::ObjectKind::Ellipse: {
                    bool noFill = (parseMetaStrPdf(*obj, "noFill", "0") == "1");
                    bool hasStroke = obj->stroke.has_value();
                    if (!noFill) setFillCmyk(cs, fc.c, fc.m, fc.y, fc.k);
                    if (hasStroke) {
                        CmykTuple sc = toCmyk(*obj->stroke);
                        setStrokeCmyk(cs, sc.c, sc.m, sc.y, sc.k);
                        cs << std::max(0.25, mmToPt(document::umToMm(obj->strokeWidthUm))) << " w\n";
                    }
                    if (!noFill || hasStroke) {
                        drawEllipse(cs, co.x(x + w * 0.5), co.yTop(y + h * 0.5),
                                    mmToPt(w * 0.5), mmToPt(h * 0.5), !noFill, hasStroke);
                    }
                    break;
                }
                case document::ObjectKind::Text:
                case document::ObjectKind::VariableText: {
                    bool isBold = (obj->variableKey == "company_name" &&
                                   obj->metadata.find("fontBold") == obj->metadata.end()) ||
                                  parseMetaStrPdf(*obj, "fontBold", "0") == "1";
                    bool isItalic = parseMetaStrPdf(*obj, "fontItalic", "0") == "1";
                    bool isUnderline = parseMetaStrPdf(*obj, "fontUnderline", "0") == "1";
                    bool isStrike = parseMetaStrPdf(*obj, "fontStrike", "0") == "1";
                    bool isUpper = parseMetaStrPdf(*obj, "textUppercase", "0") == "1";
                    bool isSmallCaps = parseMetaStrPdf(*obj, "textSmallCaps", "0") == "1";
                    int superSub = static_cast<int>(std::lround(parseMetaDoublePdf(*obj, "textSuperSub", 0.0)));
                    double lineHeightPct = std::clamp(parseMetaDoublePdf(*obj, "lineHeightPct", 120.0), 80.0, 250.0);
                    double trackingPct = std::clamp(parseMetaDoublePdf(*obj, "letterSpacing", 0.0), -25.0, 100.0);
                    double hScale = std::clamp(parseMetaDoublePdf(*obj, "textHScale", 100.0), 50.0, 200.0) / 100.0;
                    double vScale = std::clamp(parseMetaDoublePdf(*obj, "textVScale", 100.0), 50.0, 200.0) / 100.0;
                    double baselineShiftPt = std::clamp(parseMetaDoublePdf(*obj, "baselineShiftPt", 0.0), -40.0, 40.0);
                    double padMm = std::clamp(parseMetaDoublePdf(*obj, "textPadMm", 0.0), 0.0, 20.0);
                    std::string warpMode = parseMetaStrPdf(*obj, "textWarp", "none");
                    double warpBend = std::clamp(parseMetaDoublePdf(*obj, "textWarpBend", 0.0), -60.0, 60.0);
                    std::string vAlignStr = parseMetaStrPdf(*obj, "textVAlign", "middle");
                    const char* fn = pdfFontKey(isBold, isItalic);

                    std::string bgHex = parseMetaStrPdf(*obj, "textBgColor");
                    if (!bgHex.empty()) {
                        CmykTuple bgc = hexToCmykPdf(bgHex, {0, 0, 0, 0});
                        setFillCmyk(cs, bgc.c, bgc.m, bgc.y, bgc.k);
                        cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re f\n";
                    }

                    double txBoxX = x + padMm;
                    double txBoxY = y + padMm;
                    double txBoxW = std::max(2.0, w - 2.0 * padMm);
                    double txBoxH = std::max(2.0, h - 2.0 * padMm);

                    std::string strokeHex = parseMetaStrPdf(*obj, "textStrokeColor");
                    double strokeMm = parseMetaDoublePdf(*obj, "textStrokeWidthMm", 0.0);
                    std::string shadowHex = parseMetaStrPdf(*obj, "textShadowColor");
                    double shadowMm = parseMetaDoublePdf(*obj, "textShadowOffsetMm", 0.0);
                    bool useStroke = (!strokeHex.empty() && strokeMm > 0.05);
                    bool useShadow = (!shadowHex.empty() && shadowMm > 0.05);
                    CmykTuple sc = useStroke ? hexToCmykPdf(strokeHex, {0, 0, 0, 0}) : CmykTuple{};
                    CmykTuple shc = useShadow ? hexToCmykPdf(shadowHex, {0, 0, 0, 0.8}) : CmykTuple{};

                    std::string rawTxt = isUpper ? toAsciiUpperPdf(obj->text) : obj->text;
                    auto lines = splitLinesPdf(rawTxt);
                    double autoLineH = txBoxH / static_cast<double>(std::max<size_t>(1, lines.size()));
                    double explicitPt = document::headingSize(*obj,parseMetaDoublePdf(*obj, "fontSizePt", 0.0));
                    double fpt = 12.0;
                    if (explicitPt > 0.5) {
                        fpt = std::clamp(explicitPt, 4.0, 200.0);
                    } else {
                        fpt = std::max(4.0, mmToPt(autoLineH * 0.54));
                        size_t maxLen = 0;
                        for (const auto& ln : lines) {
                            size_t gCnt = 0;
                            for (unsigned char ch : ln) if ((ch & 0xC0) != 0x80) ++gCnt;
                            maxLen = std::max(maxLen, gCnt);
                        }
                        if (maxLen > 0 && txBoxW > 2.0) {
                            double maxPt = mmToPt((txBoxW * 0.94) / (static_cast<double>(maxLen) * (isBold ? 0.58 : 0.52)));
                            if (fpt > maxPt) fpt = std::max(4.0, maxPt);
                        }
                    }
                    double fMm = fpt / kPtPerMm;
                    std::string textMode = parseMetaStrPdf(*obj, "textMode", "paragraph");
                    std::string writingMode = parseMetaStrPdf(*obj, "writingMode", "horizontal-tb");
                    std::string pathMode = parseMetaStrPdf(*obj, "textPathMode", "none");
                    double pathOffPct = std::clamp(parseMetaDoublePdf(*obj, "textPathOffsetPct", 0.0), -50.0, 50.0);
                    fc = normalizeTextFillCmyk(obj->fill, fpt, parseMetaStrPdf(*obj, "kOnlyBlack"), opts,
                                               reportOut.kOnlyBlackConvertedCount);

                    auto richSpans = richtext::parseSpans(parseMetaStrPdf(*obj, "richRuns"));
                    bool useWarp = (!warpMode.empty() && warpMode != "none" && std::abs(warpBend) > 0.5 && lines.size() == 1);
                    auto applyEffectiveCase = [&](const std::string& src, bool smallCapsFlag) -> std::string {
                        return (smallCapsFlag && !isUpper) ? toAsciiUpperPdf(src) : src;
                    };
                    auto runEffectiveMetrics = [&](double basePt, int ssMode, bool scFlag, double& ptOut, double& bsOut) {
                        ptOut = basePt;
                        bsOut = baselineShiftPt;
                        if (ssMode == 1) { ptOut *= 0.62; bsOut += basePt * 0.34; }
                        else if (ssMode == 2) { ptOut *= 0.62; bsOut -= basePt * 0.16; }
                        if (scFlag && !isUpper) ptOut *= 0.78;
                    };

                    if (writingMode == "vertical-rl") {
                        double effPt = fpt, effBs = baselineShiftPt;
                        runEffectiveMetrics(fpt, superSub, isSmallCaps, effPt, effBs);
                        double trPt = effPt * (trackingPct / 100.0);
                        double fMmV = effPt / kPtPerMm;
                        double gStepMm = fMmV * (lineHeightPct / 100.0);
                        double colStepMm = std::max(fMmV * 1.15, gStepMm);
                        double startColXMm = txBoxX + txBoxW - fMmV * 0.6;
                        for (size_t li = 0; li < lines.size(); ++li) {
                            std::string outLn = applyEffectiveCase(lines[li], isSmallCaps);
                            std::vector<std::string> gs;
                            size_t gi = 0;
                            while (gi < outLn.size()) {
                                size_t nj = gi;
                                decodeUtf8At(outLn, gi, nj);
                                gs.push_back(outLn.substr(gi, nj - gi));
                                gi = nj;
                            }
                            double colXMm = startColXMm - static_cast<double>(li) * colStepMm;
                            double totalColHMm = static_cast<double>(gs.size()) * gStepMm;
                            double startYMm = txBoxY + fMmV * 0.85;
                            if (vAlignStr == "middle") startYMm = txBoxY + (txBoxH - totalColHMm) * 0.5 + fMmV * 0.85;
                            else if (vAlignStr == "bottom") startYMm = txBoxY + txBoxH - totalColHMm + fMmV * 0.85;
                            for (size_t idx = 0; idx < gs.size(); ++idx) {
                                double gw = measurePdfRunWidthPt(fn, effPt, gs[idx], &fontPack, trPt, hScale);
                                double gxPt = co.x(colXMm) - gw * 0.5;
                                double gyPt = co.yTop(startYMm + static_cast<double>(idx) * gStepMm) + effBs;
                                drawStyledText(cs, fn, effPt, gxPt, gyPt, gs[idx], &fontPack, fc,
                                               useStroke ? &sc : nullptr, mmToPt(strokeMm),
                                               useShadow ? &shc : nullptr, mmToPt(shadowMm),
                                               trPt, hScale, vScale, 0.0, 0.0);
                            }
                        }
                        break;
                    }

                    if (pathMode != "none" && !lines.empty()) {
                        double effPt = fpt, effBs = baselineShiftPt;
                        runEffectiveMetrics(fpt, superSub, isSmallCaps, effPt, effBs);
                        double trPt = effPt * (trackingPct / 100.0);
                        std::string outLn = applyEffectiveCase(lines[0], isSmallCaps);
                        std::vector<std::string> gs;
                        size_t gi = 0;
                        while (gi < outLn.size()) {
                            size_t nj = gi;
                            decodeUtf8At(outLn, gi, nj);
                            gs.push_back(outLn.substr(gi, nj - gi));
                            gi = nj;
                        }
                        if (!gs.empty()) {
                            constexpr double kPi = 3.14159265358979323846;
                            std::vector<double> gWidths;
                            double totalLenPt = 0.0;
                            gWidths.reserve(gs.size());
                            for (const auto& g : gs) {
                                double gw = measurePdfRunWidthPt(fn, effPt, g, &fontPack, trPt, hScale);
                                gWidths.push_back(gw);
                                totalLenPt += gw;
                            }
                            bool isTop = (pathMode == "arc_up" || pathMode == "circle_top");
                            bool isCircle = (pathMode == "circle_top" || pathMode == "circle_bottom");
                            double cxMm = txBoxX + txBoxW * 0.5;
                            double cyMm = txBoxY + txBoxH * 0.5;
                            double rMm = isCircle ? std::max(4.0, std::min(txBoxW, txBoxH) * 0.42)
                                                  : std::max(8.0, std::max(txBoxW * 0.58, txBoxH * 1.1));
                            double arcCyMm = isCircle ? cyMm : (isTop ? (txBoxY + txBoxH + rMm - txBoxH * 0.85)
                                                                      : (txBoxY - rMm + txBoxH * 0.85));
                            double rPt = mmToPt(rMm);
                            double cxPt = co.x(cxMm);
                            double arcCyPt = co.yTop(arcCyMm);
                            double totalAng = std::clamp(totalLenPt / rPt, 0.05, 1.85 * kPi);
                            double shiftAng = (pathOffPct / 100.0) * kPi;
                            // PDF y-axis points up: top of circle is +pi/2, bottom is -pi/2
                            double midAng = isTop ? (kPi * 0.5 - shiftAng) : (-kPi * 0.5 - shiftAng);
                            double startAng = isTop ? (midAng + totalAng * 0.5) : (midAng - totalAng * 0.5);
                            double cursorPt = 0.0;
                            for (size_t idx = 0; idx < gs.size(); ++idx) {
                                double gw = gWidths[idx];
                                double frac = (totalLenPt > 0.1) ? ((cursorPt + gw * 0.5) / totalLenPt) : 0.5;
                                double ang = isTop ? (startAng - frac * totalAng) : (startAng + frac * totalAng);
                                double gxPt = cxPt + rPt * std::cos(ang);
                                double gyPt = arcCyPt + rPt * std::sin(ang) + effBs;
                                double rotRad = isTop ? (ang - kPi * 0.5) : (ang + kPi * 0.5);
                                double csA = std::cos(rotRad), snA = std::sin(rotRad);
                                cs << "q " << csA << ' ' << snA << ' ' << -snA << ' ' << csA << ' '
                                   << (gxPt - csA * gxPt + snA * gyPt) << ' ' << (gyPt - snA * gxPt - csA * gyPt) << " cm\n";
                                drawStyledText(cs, fn, effPt, gxPt - gw * 0.5, gyPt, gs[idx], &fontPack, fc,
                                               useStroke ? &sc : nullptr, mmToPt(strokeMm),
                                               useShadow ? &shc : nullptr, mmToPt(shadowMm),
                                               trPt, hScale, vScale, 0.0, 0.0);
                                cs << "Q\n";
                                cursorPt += gw;
                            }
                            break;
                        }
                    }

                    if (textMode != "point" && richSpans.empty() && !useWarp && txBoxW > 2.0 && txBoxH >= fMm * 1.85) {
                        double effPt = fpt, effBs = baselineShiftPt;
                        runEffectiveMetrics(fpt, superSub, isSmallCaps, effPt, effBs);
                        double trPt = effPt * (trackingPct / 100.0);
                        double maxWPt = mmToPt(txBoxW) * 1.01;
                        std::vector<std::string> wrapped;
                        for (const auto& para : lines) {
                            std::string measuredPara = applyEffectiveCase(para, isSmallCaps);
                            if (para.find(' ') == std::string::npos ||
                                measurePdfRunWidthPt(fn, effPt, measuredPara, &fontPack, trPt, hScale) <= maxWPt) {
                                wrapped.push_back(para);
                                continue;
                            }
                            std::string cur;
                            size_t pos = 0;
                            while (pos < para.size()) {
                                while (pos < para.size() && para[pos] == ' ') ++pos;
                                if (pos >= para.size()) break;
                                size_t end = para.find(' ', pos);
                                if (end == std::string::npos) end = para.size();
                                std::string word = para.substr(pos, end - pos);
                                std::string candidate = cur.empty() ? word : (cur + " " + word);
                                std::string measCand = applyEffectiveCase(candidate, isSmallCaps);
                                if (!cur.empty() && measurePdfRunWidthPt(fn, effPt, measCand, &fontPack, trPt, hScale) > maxWPt) {
                                    wrapped.push_back(cur);
                                    cur = word;
                                } else {
                                    cur = std::move(candidate);
                                }
                                pos = end;
                            }
                            if (!cur.empty()) wrapped.push_back(cur);
                        }
                        if (!wrapped.empty()) lines = std::move(wrapped);
                    }

                    double fMmWrap = fpt / kPtPerMm;
                    double lineStepMm = fMmWrap * (lineHeightPct / 100.0);
                    double blockH = (lines.size() <= 1)
                                        ? fMmWrap
                                        : ((static_cast<double>(lines.size()) - 1.0) * lineStepMm + fMmWrap);
                    double baseY0 = txBoxY + (txBoxH - blockH) * 0.5 + fMmWrap * 0.80;
                    if (vAlignStr == "top") baseY0 = txBoxY + fMmWrap * 0.88;
                    else if (vAlignStr == "bottom") baseY0 = txBoxY + txBoxH - blockH + fMmWrap * 0.80;

                    std::string alignStr = parseMetaStrPdf(*obj, "textAlign", "left");
                    if (useWarp) {
                        // Place each UTF-8 glyph along the Photoshop warp curve with tangent rotation
                        double effPt = fpt, effBs = baselineShiftPt;
                        runEffectiveMetrics(fpt, superSub, isSmallCaps, effPt, effBs);
                        std::string warpedText = applyEffectiveCase(lines[0], isSmallCaps);
                        double trPt = effPt * (trackingPct / 100.0);
                        std::vector<std::string> glyphs;
                        size_t gi = 0;
                        while (gi < warpedText.size()) {
                            size_t nj = gi;
                            decodeUtf8At(warpedText, gi, nj);
                            glyphs.push_back(warpedText.substr(gi, nj - gi));
                            gi = nj;
                        }
                        double totalWPt = 0.0;
                        std::vector<double> gWidths;
                        gWidths.reserve(glyphs.size());
                        for (const auto& g : glyphs) {
                            double gw = measurePdfRunWidthPt(fn, effPt, g, &fontPack, trPt, hScale);
                            gWidths.push_back(gw);
                            totalWPt += gw;
                        }
                        double startXPt = co.x(txBoxX);
                        if (alignStr == "center") startXPt = co.x(txBoxX) + (mmToPt(txBoxW) - totalWPt) * 0.5;
                        else if (alignStr == "right") startXPt = co.x(txBoxX + txBoxW) - totalWPt;
                        double baseYPt = co.yTop(baseY0) + effBs;
                        double bendNorm = warpBend / 100.0;
                        double ampPt = std::max(8.0, mmToPt(txBoxH) * 0.85) * bendNorm;
                        constexpr double kPi = 3.14159265358979323846;
                        double cursorX = startXPt;
                        for (size_t idx = 0; idx < glyphs.size(); ++idx) {
                            double gw = gWidths[idx];
                            double t = (totalWPt > 0.1) ? ((cursorX + gw * 0.5 - startXPt) / totalWPt) : 0.5;
                            double dy = 0.0, slope = 0.0;
                            if (warpMode == "arc" || warpMode == "arch") {
                                double u = t * 2.0 - 1.0;
                                dy = ampPt * (1.0 - u * u);
                                slope = (totalWPt > 1.0) ? (-4.0 * ampPt * u / totalWPt) : 0.0;
                            } else if (warpMode == "flag") {
                                dy = ampPt * std::sin(t * 2.0 * kPi);
                                slope = (totalWPt > 1.0) ? (ampPt * 2.0 * kPi * std::cos(t * 2.0 * kPi) / totalWPt) : 0.0;
                            } else if (warpMode == "wave") {
                                dy = ampPt * 0.7 * std::sin(t * 3.0 * kPi);
                                slope = (totalWPt > 1.0) ? (ampPt * 0.7 * 3.0 * kPi * std::cos(t * 3.0 * kPi) / totalWPt) : 0.0;
                            } else if (warpMode == "rise") {
                                dy = ampPt * (t - 0.5) * 1.4;
                                slope = (totalWPt > 1.0) ? (ampPt * 1.4 / totalWPt) : 0.0;
                            }
                            double ang = (warpMode == "arch") ? 0.0 : std::atan(slope);
                            double csA = std::cos(ang), snA = std::sin(ang);
                            double gx = cursorX + gw * 0.5;
                            double gy = baseYPt + dy;
                            cs << "q " << csA << ' ' << snA << ' ' << -snA << ' ' << csA << ' '
                               << (gx - csA * gx + snA * gy) << ' ' << (gy - snA * gx - csA * gy) << " cm\n";
                            drawStyledText(cs, fn, effPt, cursorX, gy, glyphs[idx], &fontPack, fc,
                                           useStroke ? &sc : nullptr, mmToPt(strokeMm),
                                           useShadow ? &shc : nullptr, mmToPt(shadowMm),
                                           trPt, hScale, vScale, 0.0, 0.0);
                            cs << "Q\n";
                            cursorX += gw;
                        }
                        break;
                    }

                    int lineCpOffset = 0;
                    for (size_t li = 0; li < lines.size(); ++li) {
                        double lyMm = baseY0 + static_cast<double>(li) * lineStepMm;
                        double lineYPt = co.yTop(lyMm);
                        if (richSpans.empty()) {
                            double effPt = fpt, effBs = baselineShiftPt;
                            runEffectiveMetrics(fpt, superSub, isSmallCaps, effPt, effBs);
                            std::string outLine = applyEffectiveCase(lines[li], isSmallCaps);
                            double trPt = effPt * (trackingPct / 100.0);
                            double exactWPt = measurePdfRunWidthPt(fn, effPt, outLine, &fontPack, trPt, hScale);
                            double wordSpacePt = 0.0;
                            if (alignStr == "justify" && li + 1 < lines.size() && exactWPt < mmToPt(txBoxW)) {
                                int spaces = 0;
                                for (char ch : outLine) if (ch == ' ') ++spaces;
                                if (spaces > 0) wordSpacePt = (mmToPt(txBoxW) - exactWPt) / (spaces * hScale);
                            }
                            double txPt = co.x(txBoxX);
                            if (alignStr == "center") txPt = co.x(txBoxX) + (mmToPt(txBoxW) - exactWPt) * 0.5;
                            else if (alignStr == "right") txPt = co.x(txBoxX + txBoxW) - exactWPt;
                            double drawnPt = drawStyledText(cs, fn, effPt, txPt, lineYPt,
                                                            outLine, &fontPack, fc,
                                                            useStroke ? &sc : nullptr, mmToPt(strokeMm),
                                                            useShadow ? &shc : nullptr, mmToPt(shadowMm),
                                                            trPt, hScale, vScale, effBs, wordSpacePt);
                            if (isUnderline || isStrike) {
                                setStrokeCmyk(cs, fc.c, fc.m, fc.y, fc.k);
                                double ruleW = std::max(0.4, effPt * 0.055);
                                cs << ruleW << " w\n";
                                double lineLenPt = std::max(2.0, drawnPt);
                                if (isUnderline) {
                                    double uy = lineYPt + effBs - effPt * 0.14;
                                    cs << txPt << ' ' << uy << " m " << (txPt + lineLenPt) << ' ' << uy << " l S\n";
                                }
                                if (isStrike) {
                                    double sy = lineYPt + effBs + effPt * 0.28;
                                    cs << txPt << ' ' << sy << " m " << (txPt + lineLenPt) << ' ' << sy << " l S\n";
                                }
                            }
                        } else {
                            auto runs = richtext::resolveLineRuns(
                                lines[li], lineCpOffset, richSpans, "", fpt, isBold, isItalic, isUnderline,
                                obj->fontFamily, baselineShiftPt, superSub, isSmallCaps);
                            // Pass 1: measure exact total width across all runs with AFM/TTF metrics
                            double totalLineWPt = 0.0;
                            struct RunMetrics { double effPt; double effBs; double trPt; const char* rFn; std::string txt; double advPt; };
                            std::vector<RunMetrics> rMetrics;
                            rMetrics.reserve(runs.size());
                            for (const auto& rn : runs) {
                                double basePt = (rn.sizePt > 0.5) ? std::clamp(rn.sizePt, 4.0, 200.0) : fpt;
                                double effPt = basePt, effBs = rn.baselineShiftPt;
                                if (rn.superSub == 1) { effPt *= 0.62; effBs += basePt * 0.34; }
                                else if (rn.superSub == 2) { effPt *= 0.62; effBs -= basePt * 0.16; }
                                if (rn.smallCaps && !isUpper) effPt *= 0.78;
                                double trPt = effPt * (trackingPct / 100.0);
                                const char* rFn = pdfFontKey(rn.bold, rn.italic);
                                std::string rTxt = applyEffectiveCase(rn.text, rn.smallCaps);
                                double wPt = measurePdfRunWidthPt(rFn, effPt, rTxt, &fontPack, trPt, hScale);
                                totalLineWPt += wPt;
                                rMetrics.push_back({effPt, effBs, trPt, rFn, std::move(rTxt), wPt});
                            }
                            double runXPt = co.x(txBoxX);
                            if (alignStr == "center") runXPt = co.x(txBoxX) + (mmToPt(txBoxW) - totalLineWPt) * 0.5;
                            else if (alignStr == "right") runXPt = co.x(txBoxX + txBoxW) - totalLineWPt;
                            // Pass 2: draw each run sequentially at exact measured advance
                            for (size_t ri = 0; ri < runs.size(); ++ri) {
                                const auto& rn = runs[ri];
                                const auto& rm = rMetrics[ri];
                                CmykTuple rc = rn.colorHex.empty() ? fc : hexToCmykPdf(rn.colorHex, fc);
                                double drawnPt = drawStyledText(cs, rm.rFn, rm.effPt, runXPt, lineYPt,
                                                                rm.txt, &fontPack, rc,
                                                                useStroke ? &sc : nullptr, mmToPt(strokeMm),
                                                                useShadow ? &shc : nullptr, mmToPt(shadowMm),
                                                                rm.trPt, hScale, vScale, rm.effBs, 0.0);
                                if (rn.underline || isStrike) {
                                    setStrokeCmyk(cs, rc.c, rc.m, rc.y, rc.k);
                                    cs << std::max(0.4, rm.effPt * 0.055) << " w\n";
                                    double rLen = std::max(1.0, drawnPt);
                                    if (rn.underline) {
                                        double uy = lineYPt + rm.effBs - rm.effPt * 0.14;
                                        cs << runXPt << ' ' << uy << " m " << (runXPt + rLen) << ' ' << uy << " l S\n";
                                    }
                                    if (isStrike) {
                                        double sy = lineYPt + rm.effBs + rm.effPt * 0.28;
                                        cs << runXPt << ' ' << sy << " m " << (runXPt + rLen) << ' ' << sy << " l S\n";
                                    }
                                }
                                runXPt += (drawnPt > 0.01) ? drawnPt : rm.advPt;
                            }
                        }
                        lineCpOffset += richtext::utf8CodepointLength(lines[li]) + 1;
                    }
                    break;
                }
                case document::ObjectKind::Image: {
                    int xObjId = ensureImageXObject(obj->assetPath);
                    if (!xObjId && !obj->assetPath.empty()) {
                        reportOut.error = "Cannot decode artwork: " + obj->assetPath;
#ifdef OMEGA_NO_JPEG
                        auto asset = doc.assets.find(obj->assetPath);
                        if (asset != doc.assets.end() && asset->second.starts_with("\xff\xd8"))
                            reportOut.error = "JPEG support unavailable. Use PNG or rebuild with libjpeg: " + obj->assetPath;
#endif
                        return {};
                    }
                    std::string clipShape = parseMetaStrPdf(*obj, "clipShape");
                    bool flipH = (parseMetaStrPdf(*obj, "flipH", "0") == "1");
                    bool flipV = (parseMetaStrPdf(*obj, "flipV", "0") == "1");
                    if (xObjId > 0) {
                        std::string imName = "Im" + std::to_string(pageXObjects.size() + 1);
                        pageXObjects[imName] = xObjId;
                        cs << "q\n";
                        if (!clipShape.empty() && emitClipPathPdf(cs, co, x, y, w, h, clipShape)) {
                            cs << "W n\n";
                        }
                        cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' '
                           << mmToPt(h) << " re W n\n";
                        const auto [pw, ph] = imageSizes.at(xObjId);
                        auto box = placeImage(*obj, x, y, w, h, pw, ph);
                        if (flipH) box.x = 2*x + w - box.x - box.width;
                        if (flipV) box.y = 2*y + h - box.y - box.height;
                        double wPt = mmToPt(box.width);
                        double hPt = mmToPt(box.height);
                        double xPt = co.x(box.x);
                        double yPt = co.yRect(box.y, box.height);
                        double sx = flipH ? -wPt : wPt;
                        double tx = flipH ? (xPt + wPt) : xPt;
                        double sy = flipV ? -hPt : hPt;
                        double ty = flipV ? (yPt + hPt) : yPt;
                        cs << sx << " 0 0 " << sy << ' '
                           << tx << ' ' << ty << " cm /" << imName << " Do Q\n";
                    } else {
                        setFillCmyk(cs, 0.06, 0.03, 0.0, 0.08);
                        setStrokeCmyk(cs, 0.15, 0.08, 0.0, 0.25);
                        cs << "[3 2] 0 d 0.6 w\n";
                        if (!clipShape.empty() && emitClipPathPdf(cs, co, x, y, w, h, clipShape)) {
                            cs << "B\n";
                        } else {
                            cs << co.x(x) << ' ' << co.yRect(y, h) << ' ' << mmToPt(w) << ' ' << mmToPt(h) << " re B\n";
                        }
                        cs << "[] 0 d\n";
                    }
                    break;
                }
                case document::ObjectKind::CalendarGrid: {
                    int mpp = parseMetaIntPdf(*obj, "monthsPerPage", 1);
                    int gCols = parseMetaIntPdf(*obj, "gridCols", 0);
                    int gRows = parseMetaIntPdf(*obj, "gridRows", 0);
                    int step = std::max(1, parseMetaIntPdf(*obj, "monthStep", 1));
                    bool hasStartOffset = (obj->metadata.find("startMonthOffset") != obj->metadata.end() &&
                                           !obj->metadata.at("startMonthOffset").empty());
                    int startIdx = hasStartOffset
                                       ? parseMetaIntPdf(*obj, "startMonthOffset", 0)
                                       : (parseMetaIntPdf(*obj, "sheetIndex", static_cast<int>(pi)) * mpp);
                    PdfGridStyle pStyle;
                    pStyle.monthBadge = (parseMetaStrPdf(*obj, "monthBadge", "0") == "1");
                    pStyle.weekdayBg = parseMetaStrPdf(*obj, "weekdayBg");
                    pStyle.sunHeaderBg = parseMetaStrPdf(*obj, "sunHeaderBg");
                    pStyle.monthSizePt = parseMetaDoublePdf(*obj, "calMonthSizePt", 0.0);
                    pStyle.monthBold = (parseMetaStrPdf(*obj, "calMonthBold", "1") == "1");
                    pStyle.monthItalic = (parseMetaStrPdf(*obj, "calMonthItalic", "0") == "1");
                    pStyle.monthColor = parseMetaStrPdf(*obj, "calMonthColor");
                    pStyle.subMonthSizePt = parseMetaDoublePdf(*obj, "calSubMonthSizePt", 0.0);
                    pStyle.subMonthItalic = (parseMetaStrPdf(*obj, "calSubMonthItalic", "0") == "1");
                    pStyle.subMonthColor = parseMetaStrPdf(*obj, "calSubMonthColor");
                    pStyle.weekdaySizePt = parseMetaDoublePdf(*obj, "calWeekdaySizePt", 0.0);
                    pStyle.weekdayBold = (parseMetaStrPdf(*obj, "calWeekdayBold", "1") == "1");
                    pStyle.weekdayItalic = (parseMetaStrPdf(*obj, "calWeekdayItalic", "0") == "1");
                    pStyle.weekdayColor = parseMetaStrPdf(*obj, "calWeekdayColor");
                    pStyle.sunColor = parseMetaStrPdf(*obj, "calSunColor");
                    pStyle.dateSizePt = parseMetaDoublePdf(*obj, "calDateSizePt", 0.0);
                    pStyle.dateBold = (parseMetaStrPdf(*obj, "calDateBold", "1") == "1");
                    pStyle.dateItalic = (parseMetaStrPdf(*obj, "calDateItalic", "0") == "1");
                    pStyle.dateColor = parseMetaStrPdf(*obj, "calDateColor");
                    pStyle.dateSunColor = parseMetaStrPdf(*obj, "calDateSunColor");
                    pStyle.thabanSizePt = parseMetaDoublePdf(*obj, "calThabanSizePt", 0.0);
                    pStyle.thabanColor = parseMetaStrPdf(*obj, "calThabanColor");
                    pStyle.holidaySizePt = parseMetaDoublePdf(*obj, "calHolidaySizePt", 0.0);
                    pStyle.holidayBold = (parseMetaStrPdf(*obj, "calHolidayBold", "1") == "1");
                    pStyle.holidayColor = parseMetaStrPdf(*obj, "calHolidayColor");
                    auto loadSubPosPdf = [&](const std::string& pfx, std::string& al, double& oxm, double& oym, double& rdg) {
                        al = parseMetaStrPdf(*obj, pfx + "Align");
                        oxm = parseMetaDoublePdf(*obj, pfx + "OffsetXMm", 0.0);
                        oym = parseMetaDoublePdf(*obj, pfx + "OffsetYMm", 0.0);
                        rdg = parseMetaDoublePdf(*obj, pfx + "RotDeg", 0.0);
                    };
                    loadSubPosPdf("calMonth",    pStyle.monthAlign,    pStyle.monthOffsetXMm,    pStyle.monthOffsetYMm,    pStyle.monthRotDeg);
                    loadSubPosPdf("calSubMonth", pStyle.subMonthAlign, pStyle.subMonthOffsetXMm, pStyle.subMonthOffsetYMm, pStyle.subMonthRotDeg);
                    loadSubPosPdf("calWeekday",  pStyle.weekdayAlign,  pStyle.weekdayOffsetXMm,  pStyle.weekdayOffsetYMm,  pStyle.weekdayRotDeg);
                    loadSubPosPdf("calDate",     pStyle.dateAlign,     pStyle.dateOffsetXMm,     pStyle.dateOffsetYMm,     pStyle.dateRotDeg);
                    loadSubPosPdf("calThaban",   pStyle.thabanAlign,   pStyle.thabanOffsetXMm,   pStyle.thabanOffsetYMm,   pStyle.thabanRotDeg);
                    loadSubPosPdf("calHoliday",  pStyle.holidayAlign,  pStyle.holidayOffsetXMm,  pStyle.holidayOffsetYMm,  pStyle.holidayRotDeg);

                    if ((mpp > 1 || hasStartOffset) && !calendar.months.empty()) {
                        if (gCols <= 0 || gRows <= 0) {
                            if (mpp == 12) { gCols = (w > h) ? 4 : 3; gRows = (w > h) ? 3 : 4; }
                            else if (mpp == 6) { gCols = (w > h * 1.1) ? 3 : (w > h * 0.65 ? 2 : 1); gRows = (mpp + gCols - 1) / gCols; }
                            else if (mpp == 4) { gCols = (w > h * 0.75) ? 2 : 1; gRows = (mpp + gCols - 1) / gCols; }
                            else { gCols = 1; gRows = mpp; }
                        }
                        double gap = (mpp >= 6) ? 2.5 : 3.5;
                        double cellW = (w - gap * (gCols - 1)) / gCols;
                        double cellH = (h - gap * (gRows - 1)) / gRows;
                        pStyle.isMini = (mpp >= 4 || cellW < 95.0 || cellH < 62.0);
                        for (int i = 0; i < mpp; ++i) {
                            int idx = startIdx + i * step;
                            if (idx < 0 || static_cast<size_t>(idx) >= calendar.months.size()) break;
                            int r = i / gCols;
                            int c = i % gCols;
                            drawCalendarGridPdf(cs, co, x + c * (cellW + gap), y + r * (cellH + gap),
                                                cellW, cellH, calendar.months[static_cast<size_t>(idx)], opts, fc, pStyle, &fontPack);
                        }
                    } else if (month) {
                        drawCalendarGridPdf(cs, co, x, y, w, h, *month, opts, fc, pStyle, &fontPack);
                    }
                    break;
                }
                case document::ObjectKind::Legend:
                    drawLegendPdf(cs, co, x, y, w, h, *obj, fc, calendar, month);
                    break;
                case document::ObjectKind::FinishingMark:
                    if (opts.includeBindingMarks) {
                        setStrokeCmyk(cs, 0.0, 0.0, 0.0, 0.45);
                        cs << "[2 2] 0 d 0.4 w\n";
                        drawCircle(cs, co.x(x + w * 0.5), co.yTop(y + h * 0.5),
                                   mmToPt(std::min(w, h) * 0.5), false, true);
                        cs << "[] 0 d\n";
                    }
                    break;
                default:
                    break;
            }
            if (hasObjRot) {
                cs << "Q\n";
            }
        }

        if (opts.includeFoldLines && doc.productType == document::ProductType::Desk) {
            setStrokeCmyk(cs, 0.85, 0.10, 0.0, 0.0);
            cs << "[4 3] 0 d 0.5 w\n";
            double fy = co.yTop(12.0);
            cs << boxes.trimX0 << ' ' << fy << " m " << boxes.trimX1 << ' ' << fy << " l S\n";
            cs << "[] 0 d\n";
        }

        if (opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar) {
            drawMarks(cs, boxes, bleedPt, opts.includeCropMarks,
                      opts.includeRegistrationMarks, opts.includeColorBar);
        }

        cs << "Q\n";
        std::string streamData = cs.str();

        int contentObjId = static_cast<int>(objects.size()) + 1;
        std::ostringstream contentObj;
        contentObj << "<< /Length " << streamData.size() << " >>\nstream\n"
                   << streamData << "endstream";
        objects.push_back(contentObj.str());

        int pageObjId = static_cast<int>(objects.size()) + 1;
        pageObjIds.push_back(pageObjId);

        std::ostringstream xobjRes;
        if (!pageXObjects.empty()) {
            xobjRes << " /XObject << ";
            for (const auto& [name, id] : pageXObjects) {
                xobjRes << '/' << name << ' ' << id << " 0 R ";
            }
            xobjRes << ">>";
        }

        std::ostringstream pageObj;
        pageObj << std::fixed << std::setprecision(3)
                << "<< /Type /Page /Parent 2 0 R\n"
                << "   /MediaBox [0 0 " << boxes.mediaW << ' ' << boxes.mediaH << "]\n"
                << "   /BleedBox [" << boxes.bleedX0 << ' ' << boxes.bleedY0 << ' '
                << boxes.bleedX1 << ' ' << boxes.bleedY1 << "]\n"
                << "   /TrimBox [" << boxes.trimX0 << ' ' << boxes.trimY0 << ' '
                << boxes.trimX1 << ' ' << boxes.trimY1 << "]\n"
                << "   /Resources << /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R /F4 6 0 R{{EXTRA_FONTS}} >>" << xobjRes.str() << " >>\n"
                << "   /Contents " << contentObjId << " 0 R\n>>";
        objects.push_back(pageObj.str());
    }

    // Emit used Unicode TrueType /Type0 fonts (/F5 Meitei Mayek, /F6 Bengali, /F7 Devanagari) and patch page resources
    std::string extraFontRefs;
    if (meiteiFont.isLoaded() && meiteiFont.hasUsedGlyphs()) {
        int f5Id = meiteiFont.emitPdfObjects(objects);
        extraFontRefs += " /F5 " + std::to_string(f5Id) + " 0 R";
        ++reportOut.embeddedUnicodeFontCount;
    }
    if (bengaliFont.isLoaded() && bengaliFont.hasUsedGlyphs()) {
        int f6Id = bengaliFont.emitPdfObjects(objects);
        extraFontRefs += " /F6 " + std::to_string(f6Id) + " 0 R";
        ++reportOut.embeddedUnicodeFontCount;
    }
    if (devanagariFont.isLoaded() && devanagariFont.hasUsedGlyphs()) {
        int f7Id = devanagariFont.emitPdfObjects(objects);
        extraFontRefs += " /F7 " + std::to_string(f7Id) + " 0 R";
        ++reportOut.embeddedUnicodeFontCount;
    }
    const std::string token = "{{EXTRA_FONTS}}";
    for (int pid : pageObjIds) {
        auto& pStr = objects[static_cast<size_t>(pid - 1)];
        size_t pos = pStr.find(token);
        if (pos != std::string::npos) {
            pStr.replace(pos, token.size(), extraFontRefs);
        }
    }

    objects[0] = "<< /Type /Catalog /Pages 2 0 R >>";
    std::ostringstream kids;
    kids << "<< /Type /Pages /Kids [";
    for (int id : pageObjIds) kids << id << " 0 R ";
    kids << "] /Count " << pageObjIds.size() << " >>";
    objects[1] = kids.str();
    objects[2] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>";
    objects[3] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>";
    objects[4] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Oblique /Encoding /WinAnsiEncoding >>";
    objects[5] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-BoldOblique /Encoding /WinAnsiEncoding >>";

    std::ostringstream pdf;
    pdf << "%PDF-1.6\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    offsets.reserve(objects.size() + 1);
    offsets.push_back(0);
    for (size_t i = 0; i < objects.size(); ++i) {
        offsets.push_back(static_cast<size_t>(pdf.tellp()));
        pdf << (i + 1) << " 0 obj\n" << objects[i] << "\nendobj\n";
    }
    size_t xrefPos = static_cast<size_t>(pdf.tellp());
    pdf << "xref\n0 " << (objects.size() + 1) << "\n";
    pdf << "0000000000 65535 f \n";
    for (size_t i = 1; i <= objects.size(); ++i) {
        pdf << std::setw(10) << std::setfill('0') << offsets[i] << " 00000 n \n";
    }
    pdf << "trailer\n<< /Size " << (objects.size() + 1) << " /Root 1 0 R >>\n";
    pdf << "startxref\n" << xrefPos << "\n%%EOF\n";

    std::string outBytes = pdf.str();
    reportOut.ok = true;
    reportOut.pageCount = static_cast<int>(pageObjIds.size());
    reportOut.hasHarfBuzzShaping = TtfFont::isHarfBuzzEnabled();
    reportOut.usesDeviceCmyk = true;
    reportOut.hasMediaBox = true;
    reportOut.hasBleedBox = true;
    reportOut.hasTrimBox = true;
    reportOut.hasRegistrationMarks = opts.includeRegistrationMarks;
    reportOut.hasColorBar = opts.includeColorBar;
    reportOut.sha256 = core::sha256Hex(outBytes);
    return outBytes;
}

CmykPrepressReport CmykPdfWriter::exportDocumentToFile(
    const std::string& pdfPath,
    const document::Document& doc,
    const calendar::CalendarModel& calendar,
    const CmykPdfOptions& opts,
    const std::string& jsonReportPath
) {
    CmykPrepressReport report;
    const auto checks = preflight::PreflightService::check(doc, calendar);
    for (const auto& finding : checks.findings) {
        if (finding.severity == preflight::FindingSeverity::Error) {
            report.error = finding.code + " " + finding.location + ": " + finding.message;
            return report;
        }
    }
    std::string bytes = exportDocumentBytes(doc, calendar, opts, report);
    report.outputPath = pdfPath;
    if (!report.ok) return report;

    std::ofstream ofs(pdfPath, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        report.ok = false;
        report.error = "Failed to open CMYK PDF output path: " + pdfPath;
        return report;
    }
    ofs.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    ofs.close();
    if (!ofs.good()) {
        report.ok = false;
        report.error = "Write error while saving CMYK PDF: " + pdfPath;
        return report;
    }

    if (!jsonReportPath.empty()) {
        std::ofstream jfs(jsonReportPath, std::ios::binary | std::ios::trunc);
        if (jfs) {
            std::string json = report.toJson();
            jfs.write(json.data(), static_cast<std::streamsize>(json.size()));
            jfs.close();
        }
        if (!jfs) {
            report.ok = false;
            report.error = "Cannot write prepress report: " + jsonReportPath;
        }
    }
    return report;
}

} // namespace omega::export_engine
