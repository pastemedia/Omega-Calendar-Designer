#pragma once

#include "document/document_model.hpp"

#include <cstddef>
#include <string>

namespace omega::document {

struct OcalSecurityLimits {
    size_t maxEntries = 2048;
    size_t maxEntryUncompressedBytes = 128u * 1024u * 1024u; // 128 MiB per entry
    size_t maxTotalUncompressedBytes = 512u * 1024u * 1024u; // 512 MiB total
};

class OcalArchive {
public:
    // Atomic save (writes to temp file then renames) with manifest SHA-256 hashes.
    static bool save(const std::string& filePath, const Document& doc, std::string& errorOut);

    // Safe load: rejects path traversal, absolute paths, decompression bombs, and hash mismatches.
    static bool load(
        const std::string& filePath,
        Document& docOut,
        std::string& errorOut,
        const OcalSecurityLimits& limits = {}
    );

    // Helper exposed for security testing (SEC-01)
    static bool isSafeArchivePath(const std::string& entryName);
};

} // namespace omega::document
