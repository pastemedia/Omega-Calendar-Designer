#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace omega::datasets {

struct CsvRow {
    int lineNumber = 1; // 1-based physical starting line number
    std::vector<std::string> fields;
};

struct CsvParseOptions {
    char delimiter = ',';
    size_t maxBytes = 64u * 1024u * 1024u; // 64 MiB default safety limit
    size_t maxRows = 250000;
};

struct CsvParseResult {
    bool ok = false;
    bool hadUtf8Bom = false;
    std::vector<std::string> headers;
    std::vector<CsvRow> rows;
    std::string error;
    int errorLine = 0;
};

// RFC 4180 UTF-8 / UTF-8 BOM CSV parser with multiline quoted fields and safety bounds.
CsvParseResult parseCsv(std::string_view input, const CsvParseOptions& opts = {});

// Spreadsheet-safe CSV cell escaping (prefixes formula-leading chars with '\'').
std::string escapeCsvCellForExport(std::string_view raw, char delimiter = ',');

} // namespace omega::datasets
