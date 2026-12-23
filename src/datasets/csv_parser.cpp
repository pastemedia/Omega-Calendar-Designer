#include "datasets/csv_parser.hpp"

namespace omega::datasets {

CsvParseResult parseCsv(std::string_view input, const CsvParseOptions& opts) {
    CsvParseResult res;
    if (input.size() > opts.maxBytes) {
        res.error = "CSV exceeds maximum allowed size";
        return res;
    }

    size_t pos = 0;
    if (input.size() >= 3 &&
        static_cast<unsigned char>(input[0]) == 0xEF &&
        static_cast<unsigned char>(input[1]) == 0xBB &&
        static_cast<unsigned char>(input[2]) == 0xBF) {
        res.hadUtf8Bom = true;
        pos = 3;
    }

    std::vector<CsvRow> allRows;
    int currentLine = 1;

    while (pos < input.size()) {
        CsvRow row;
        row.lineNumber = currentLine;

        bool rowEnded = false;
        bool sawAnyChar = false;

        while (!rowEnded) {
            std::string field;
            if (pos < input.size() && input[pos] == '"') {
                sawAnyChar = true;
                ++pos; // skip opening quote
                bool closed = false;
                while (pos < input.size()) {
                    char c = input[pos++];
                    if (c == '"') {
                        if (pos < input.size() && input[pos] == '"') {
                            field.push_back('"');
                            ++pos;
                        } else {
                            closed = true;
                            break;
                        }
                    } else {
                        if (c == '\n') ++currentLine;
                        else if (c == '\r') {
                            if (pos < input.size() && input[pos] == '\n') {
                                field.push_back(c);
                                field.push_back(input[pos++]);
                                ++currentLine;
                                continue;
                            }
                            ++currentLine;
                        }
                        field.push_back(c);
                    }
                }
                if (!closed) {
                    res.error = "Unterminated quoted field";
                    res.errorLine = row.lineNumber;
                    return res;
                }
                // After closing quote, expect delimiter, newline, or EOF
                if (pos < input.size()) {
                    char next = input[pos];
                    if (next == opts.delimiter) {
                        ++pos;
                        row.fields.push_back(std::move(field));
                        continue;
                    } else if (next == '\r') {
                        ++pos;
                        if (pos < input.size() && input[pos] == '\n') ++pos;
                        ++currentLine;
                        row.fields.push_back(std::move(field));
                        rowEnded = true;
                    } else if (next == '\n') {
                        ++pos;
                        ++currentLine;
                        row.fields.push_back(std::move(field));
                        rowEnded = true;
                    } else {
                        res.error = "Unexpected character after closing quote";
                        res.errorLine = currentLine;
                        return res;
                    }
                } else {
                    row.fields.push_back(std::move(field));
                    rowEnded = true;
                }
            } else {
                while (pos < input.size()) {
                    char c = input[pos];
                    if (c == opts.delimiter) {
                        sawAnyChar = true;
                        ++pos;
                        row.fields.push_back(std::move(field));
                        field.clear();
                        break;
                    } else if (c == '\r') {
                        ++pos;
                        if (pos < input.size() && input[pos] == '\n') ++pos;
                        ++currentLine;
                        row.fields.push_back(std::move(field));
                        rowEnded = true;
                        break;
                    } else if (c == '\n') {
                        ++pos;
                        ++currentLine;
                        row.fields.push_back(std::move(field));
                        rowEnded = true;
                        break;
                    } else {
                        sawAnyChar = true;
                        field.push_back(c);
                        ++pos;
                    }
                }
                if (!rowEnded && pos >= input.size()) {
                    row.fields.push_back(std::move(field));
                    rowEnded = true;
                }
            }
        }

        // Skip trailing completely blank line
        if (!sawAnyChar && row.fields.size() == 1 && row.fields[0].empty()) {
            continue;
        }

        allRows.push_back(std::move(row));
        if (allRows.size() > opts.maxRows) {
            res.error = "CSV exceeds maximum allowed row count";
            res.errorLine = currentLine;
            return res;
        }
    }

    if (allRows.empty()) {
        res.ok = true;
        return res;
    }

    res.headers = std::move(allRows.front().fields);
    allRows.erase(allRows.begin());
    res.rows = std::move(allRows);
    res.ok = true;
    return res;
}

std::string escapeCsvCellForExport(std::string_view raw, char delimiter) {
    std::string safe(raw);
    if (!safe.empty()) {
        char first = safe[0];
        if (first == '=' || first == '+' || first == '-' || first == '@' || first == '\t' || first == '\r') {
            safe.insert(safe.begin(), '\'');
        }
    }

    bool needsQuote = false;
    for (char c : safe) {
        if (c == delimiter || c == '"' || c == '\n' || c == '\r') {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote) return safe;

    std::string out;
    out.reserve(safe.size() + 2);
    out.push_back('"');
    for (char c : safe) {
        if (c == '"') out.push_back('"');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

} // namespace omega::datasets
