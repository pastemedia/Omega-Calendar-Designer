#include "document/ocal_archive.hpp"

#include "core/json.hpp"
#include "core/sha256.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>
#include <zlib.h>

namespace omega::document {
namespace {

void writeLe16(std::string& out, uint16_t v) {
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8) & 0xFFu));
}

void writeLe32(std::string& out, uint32_t v) {
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8) & 0xFFu));
    out.push_back(static_cast<char>((v >> 16) & 0xFFu));
    out.push_back(static_cast<char>((v >> 24) & 0xFFu));
}

uint16_t readLe16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t computeCrc32(const std::string& data) {
    uLong crc = crc32(0L, Z_NULL, 0);
    if (!data.empty()) {
        crc = crc32(crc, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size()));
    }
    return static_cast<uint32_t>(crc);
}

bool deflateRaw(const std::string& in, std::string& out) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        return false;
    }
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
    zs.avail_in = static_cast<uInt>(in.size());

    char buf[16384];
    out.clear();
    int ret = Z_OK;
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = deflate(&zs, Z_FINISH);
        if (out.size() < zs.total_out) {
            out.append(buf, zs.total_out - out.size());
        }
    } while (ret == Z_OK);

    deflateEnd(&zs);
    return ret == Z_STREAM_END;
}

bool inflateRawBounded(
    const uint8_t* data,
    size_t compSize,
    size_t maxOut,
    std::string& out,
    std::string& errorOut
) {
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        errorOut = "zlib inflateInit2 failed";
        return false;
    }
    zs.next_in = const_cast<Bytef*>(data);
    zs.avail_in = static_cast<uInt>(compSize);

    char buf[16384];
    out.clear();
    int ret = Z_OK;
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = inflate(&zs, 0);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&zs);
            errorOut = "Corrupt deflate stream in .ocal archive";
            return false;
        }
        size_t produced = zs.total_out - out.size();
        if (out.size() + produced > maxOut) {
            inflateEnd(&zs);
            errorOut = "Decompression limit exceeded (possible zip bomb)";
            return false;
        }
        out.append(buf, produced);
    } while (ret == Z_OK);

    inflateEnd(&zs);
    return true;
}

struct CdEntry {
    std::string name;
    uint32_t crc = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localOffset = 0;
};

bool writeZipBytes(const std::map<std::string, std::string>& files, std::string& zipOut) {
    zipOut.clear();
    std::vector<CdEntry> entries;

    for (const auto& [name, content] : files) {
        if (!OcalArchive::isSafeArchivePath(name)) return false;
        std::string comp;
        if (!deflateRaw(content, comp)) return false;

        CdEntry e;
        e.name = name;
        e.crc = computeCrc32(content);
        e.compSize = static_cast<uint32_t>(comp.size());
        e.uncompSize = static_cast<uint32_t>(content.size());
        e.localOffset = static_cast<uint32_t>(zipOut.size());

        // Local File Header
        writeLe32(zipOut, 0x04034b50u);
        writeLe16(zipOut, 20); // version needed
        writeLe16(zipOut, 0);  // flags
        writeLe16(zipOut, 8);  // method = deflate
        writeLe16(zipOut, 0);  // mod time
        writeLe16(zipOut, 0);  // mod date
        writeLe32(zipOut, e.crc);
        writeLe32(zipOut, e.compSize);
        writeLe32(zipOut, e.uncompSize);
        writeLe16(zipOut, static_cast<uint16_t>(name.size()));
        writeLe16(zipOut, 0); // extra length
        zipOut += name;
        zipOut += comp;

        entries.push_back(std::move(e));
    }

    uint32_t cdOffset = static_cast<uint32_t>(zipOut.size());
    for (const auto& e : entries) {
        writeLe32(zipOut, 0x02014b50u);
        writeLe16(zipOut, 20); // version made by
        writeLe16(zipOut, 20); // version needed
        writeLe16(zipOut, 0);  // flags
        writeLe16(zipOut, 8);  // method = deflate
        writeLe16(zipOut, 0);
        writeLe16(zipOut, 0);
        writeLe32(zipOut, e.crc);
        writeLe32(zipOut, e.compSize);
        writeLe32(zipOut, e.uncompSize);
        writeLe16(zipOut, static_cast<uint16_t>(e.name.size()));
        writeLe16(zipOut, 0); // extra
        writeLe16(zipOut, 0); // comment
        writeLe16(zipOut, 0); // disk
        writeLe16(zipOut, 0); // internal attr
        writeLe32(zipOut, 0); // external attr
        writeLe32(zipOut, e.localOffset);
        zipOut += e.name;
    }

    uint32_t cdSize = static_cast<uint32_t>(zipOut.size()) - cdOffset;
    writeLe32(zipOut, 0x06054b50u); // EOCD
    writeLe16(zipOut, 0);
    writeLe16(zipOut, 0);
    writeLe16(zipOut, static_cast<uint16_t>(entries.size()));
    writeLe16(zipOut, static_cast<uint16_t>(entries.size()));
    writeLe32(zipOut, cdSize);
    writeLe32(zipOut, cdOffset);
    writeLe16(zipOut, 0); // comment len
    return true;
}

bool readZipBytes(
    const std::string& zipData,
    const OcalSecurityLimits& limits,
    std::map<std::string, std::string>& filesOut,
    std::string& errorOut
) {
    filesOut.clear();
    if (zipData.size() < 22) {
        errorOut = "File is too small to be a valid .ocal ZIP archive";
        return false;
    }

    const uint8_t* raw = reinterpret_cast<const uint8_t*>(zipData.data());
    size_t eocdPos = std::string::npos;
    size_t searchStart = zipData.size() > 65557 ? zipData.size() - 65557 : 0;
    for (size_t i = zipData.size() - 22; ; --i) {
        if (readLe32(raw + i) == 0x06054b50u) {
            eocdPos = i;
            break;
        }
        if (i == searchStart) break;
    }
    if (eocdPos == std::string::npos) {
        errorOut = "ZIP End of Central Directory not found";
        return false;
    }

    uint16_t entryCount = readLe16(raw + eocdPos + 10);
    uint32_t cdSize = readLe32(raw + eocdPos + 12);
    uint32_t cdOffset = readLe32(raw + eocdPos + 16);

    if (entryCount > limits.maxEntries) {
        errorOut = "Archive exceeds maximum allowed entry count";
        return false;
    }
    if (static_cast<size_t>(cdOffset) + cdSize > zipData.size()) {
        errorOut = "Corrupt ZIP central directory bounds";
        return false;
    }

    size_t pos = cdOffset;
    size_t totalUncomp = 0;

    for (uint16_t i = 0; i < entryCount; ++i) {
        if (pos + 46 > zipData.size() || readLe32(raw + pos) != 0x02014b50u) {
            errorOut = "Corrupt ZIP central directory entry";
            return false;
        }
        uint16_t method = readLe16(raw + pos + 10);
        uint32_t expectedCrc = readLe32(raw + pos + 16);
        uint32_t compSize = readLe32(raw + pos + 20);
        uint32_t uncompSize = readLe32(raw + pos + 24);
        uint16_t nameLen = readLe16(raw + pos + 28);
        uint16_t extraLen = readLe16(raw + pos + 30);
        uint16_t commentLen = readLe16(raw + pos + 32);
        uint32_t localOffset = readLe32(raw + pos + 42);

        if (pos + 46 + nameLen + extraLen + commentLen > zipData.size()) {
            errorOut = "Truncated ZIP central directory entry";
            return false;
        }

        std::string name(zipData.data() + pos + 46, nameLen);
        pos += 46 + nameLen + extraLen + commentLen;

        if (!OcalArchive::isSafeArchivePath(name)) {
            errorOut = "Rejected unsafe path in .ocal archive: " + name;
            return false;
        }
        if (uncompSize > limits.maxEntryUncompressedBytes) {
            errorOut = "Archive entry exceeds max uncompressed size: " + name;
            return false;
        }

        if (size_t(localOffset) + 30 > zipData.size() || readLe32(raw + localOffset) != 0x04034b50u) {
            errorOut = "Corrupt local file header for: " + name;
            return false;
        }
        uint16_t lNameLen = readLe16(raw + localOffset + 26);
        uint16_t lExtraLen = readLe16(raw + localOffset + 28);
        size_t dataOffset = size_t(localOffset) + 30 + lNameLen + lExtraLen;
        if (dataOffset + compSize > zipData.size()) {
            errorOut = "Truncated entry payload for: " + name;
            return false;
        }

        std::string content;
        if (method == 0) {
            if (compSize > limits.maxEntryUncompressedBytes) {
                errorOut = "Stored entry exceeds size limit: " + name;
                return false;
            }
            content.assign(zipData.data() + dataOffset, compSize);
        } else if (method == 8) {
            if (!inflateRawBounded(raw + dataOffset, compSize,
                                   limits.maxEntryUncompressedBytes, content, errorOut)) {
                return false;
            }
        } else {
            errorOut = "Unsupported ZIP compression method";
            return false;
        }

        totalUncomp += content.size();
        if (totalUncomp > limits.maxTotalUncompressedBytes) {
            errorOut = "Archive exceeds total uncompressed size limit";
            return false;
        }
        if (content.size() != uncompSize || computeCrc32(content) != expectedCrc) {
            errorOut = "CRC-32 mismatch for archive entry: " + name;
            return false;
        }
        if (!filesOut.emplace(std::move(name), std::move(content)).second) {
            errorOut = "Duplicate archive entry";
            return false;
        }
    }

    return true;
}

} // namespace

bool OcalArchive::isSafeArchivePath(const std::string& entryName) {
    if (entryName.empty()) return false;
    if (entryName[0] == '/' || entryName[0] == '\\') return false;
    if (entryName.find(':') != std::string::npos) return false; // Windows drive letters
    if (entryName.find('\0') != std::string::npos) return false;

    size_t start = 0;
    while (start <= entryName.size()) {
        size_t sep = entryName.find_first_of("/\\", start);
        std::string seg = entryName.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
        if (seg == "..") return false;
        if (sep == std::string::npos) break;
        start = sep + 1;
    }
    return true;
}

bool OcalArchive::save(const std::string& filePath, const Document& doc, std::string& errorOut) {
    std::map<std::string, std::string> files;
    std::string docJson = doc.toJson().dump(true);
    files["document.json"] = docJson;

    if (!doc.holidayCsv.empty()) files["calendar/holidays.csv"] = doc.holidayCsv;
    if (!doc.thabanCsv.empty()) files["calendar/thaban.csv"] = doc.thabanCsv;
    for (const auto& [path, bytes] : doc.assets) {
        if (!isSafeArchivePath(path) || !path.starts_with("assets/")) {
            errorOut = "Unsafe asset path: " + path;
            return false;
        }
        files[path] = bytes;
    }

    core::JsonValue manifest = core::JsonValue::Object{};
    manifest["schemaVersion"] = doc.schemaVersion;
    manifest["documentId"] = doc.documentId;
    manifest["title"] = doc.title;
    manifest["revision"] = doc.revision;
    manifest["holidayDatasetHash"] = doc.holidayDatasetHash;
    manifest["thabanDatasetHash"] = doc.thabanDatasetHash;
    core::JsonValue hashes = core::JsonValue::Object{};
    for (const auto& [k, v] : files) {
        hashes[k] = core::sha256Hex(v);
    }
    manifest["files"] = std::move(hashes);
    files["manifest.json"] = manifest.dump(true);

    std::string zipBytes;
    if (!writeZipBytes(files, zipBytes)) {
        errorOut = "Failed to compress .ocal ZIP container";
        return false;
    }

    std::filesystem::path target(filePath);
    std::filesystem::path tmp = filePath + ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            errorOut = "Failed to open temp file for atomic save: " + tmp.string();
            return false;
        }
        ofs.write(zipBytes.data(), static_cast<std::streamsize>(zipBytes.size()));
        ofs.flush();
        if (!ofs.good()) {
            errorOut = "Failed writing temp .ocal file";
            return false;
        }
    }

    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        errorOut = "Atomic rename failed: " + ec.message();
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

bool OcalArchive::load(
    const std::string& filePath,
    Document& docOut,
    std::string& errorOut,
    const OcalSecurityLimits& limits
) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) {
        errorOut = "Failed to open .ocal file: " + filePath;
        return false;
    }
    std::string zipBytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

    std::map<std::string, std::string> files;
    if (!readZipBytes(zipBytes, limits, files, errorOut)) return false;

    auto mIt = files.find("manifest.json");
    if (mIt == files.end()) {
        errorOut = "Missing manifest.json in .ocal archive";
        return false;
    }
    auto mParsed = core::parseJson(mIt->second);
    if (!mParsed.ok() || !mParsed.value->isObject() || !mParsed.value->contains("files") ||
        !mParsed.value->at("files").isObject()) {
        errorOut = "Invalid manifest.json in .ocal archive";
        return false;
    }
    const auto& fileHashes = mParsed.value->at("files").asObject();
    if (fileHashes.contains("manifest.json") || fileHashes.size() != files.size() - 1) {
        errorOut = "Manifest must cover every project entry exactly once";
        return false;
    }
    for (const auto& [name, hashVal] : fileHashes) {
        auto fIt = files.find(name);
        if (fIt == files.end()) {
            errorOut = "Manifest references missing file: " + name;
            return false;
        }
        if (core::sha256Hex(fIt->second) != hashVal.asStringOr()) {
            errorOut = "SHA-256 hash mismatch for file: " + name;
            return false;
        }
    }

    auto dIt = files.find("document.json");
    if (dIt == files.end()) {
        errorOut = "Missing document.json in .ocal archive";
        return false;
    }
    auto dParsed = core::parseJson(dIt->second);
    if (!dParsed.ok()) {
        errorOut = "Invalid document.json: " + dParsed.error;
        return false;
    }

    auto docOpt = Document::fromJson(*dParsed.value, errorOut);
    if (!docOpt) return false;
    docOut = std::move(*docOpt);

    if (auto it = files.find("calendar/holidays.csv"); it != files.end()) {
        docOut.holidayCsv = it->second;
    }
    if (auto it = files.find("calendar/thaban.csv"); it != files.end()) {
        docOut.thabanCsv = it->second;
    }
    for (const auto& [name, bytes] : files) {
        if (name.rfind("assets/", 0) == 0) {
            docOut.assets[name] = bytes;
        }
    }
    return true;
}

} // namespace omega::document
