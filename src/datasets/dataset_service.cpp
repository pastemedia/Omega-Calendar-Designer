#include "datasets/dataset_service.hpp"

#include "core/json.hpp"
#include "core/sha256.hpp"
#include "datasets/csv_parser.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <sqlite3.h>
#include <sstream>

namespace omega::datasets {
namespace {

const char* kSchemaSql = R"SQL(
PRAGMA foreign_keys = ON;
CREATE TABLE IF NOT EXISTS datasets (
    id TEXT PRIMARY KEY,
    kind TEXT NOT NULL CHECK(kind IN ('holiday', 'thaban')),
    year INTEGER NOT NULL,
    revision INTEGER NOT NULL,
    sha256 TEXT NOT NULL,
    source TEXT,
    status TEXT NOT NULL CHECK(status IN ('draft', 'validated', 'reviewed', 'approved', 'archived')),
    raw_csv BLOB NOT NULL,
    mapping_json TEXT NOT NULL,
    reviewer TEXT,
    approved_at TEXT,
    UNIQUE(kind, year, revision)
);
CREATE TABLE IF NOT EXISTS holidays (
    id TEXT PRIMARY KEY,
    dataset_id TEXT NOT NULL REFERENCES datasets(id),
    date TEXT NOT NULL,
    name_en TEXT,
    name_mni_mtei TEXT,
    name_mni_beng TEXT,
    name_hi TEXT,
    category TEXT,
    color TEXT,
    region TEXT,
    source TEXT,
    priority INTEGER DEFAULT 0,
    row_number INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS holidays_by_date ON holidays(dataset_id, date);
CREATE TABLE IF NOT EXISTS lunar_dates (
    id TEXT PRIMARY KEY,
    dataset_id TEXT NOT NULL REFERENCES datasets(id),
    gregorian_date TEXT NOT NULL,
    lunar_month_id TEXT,
    lunar_month_mtei TEXT,
    lunar_month_beng TEXT,
    lunar_day TEXT,
    phase TEXT,
    display_mtei TEXT,
    display_beng TEXT,
    raw_label TEXT,
    remarks TEXT,
    source TEXT,
    entry_order INTEGER NOT NULL DEFAULT 0,
    is_intercalary INTEGER,
    row_number INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS lunar_by_date ON lunar_dates(dataset_id, gregorian_date, entry_order);
CREATE TABLE IF NOT EXISTS translations (
    locale TEXT NOT NULL,
    key TEXT NOT NULL,
    value TEXT NOT NULL,
    revision INTEGER NOT NULL,
    PRIMARY KEY(locale, key, revision)
);
CREATE TABLE IF NOT EXISTS templates (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    version INTEGER NOT NULL,
    manifest_json TEXT NOT NULL,
    path TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS import_history (
    id TEXT PRIMARY KEY,
    dataset_id TEXT REFERENCES datasets(id),
    imported_at TEXT NOT NULL,
    report_json TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS validation_errors (
    id TEXT PRIMARY KEY,
    dataset_id TEXT REFERENCES datasets(id),
    row_number INTEGER,
    severity TEXT NOT NULL,
    code TEXT NOT NULL,
    message TEXT NOT NULL,
    resolution TEXT
);
)SQL";

std::string trim(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

bool isValidHexColor(std::string_view s) {
    if (s.empty()) return true;
    if (s.size() != 7 || s[0] != '#') return false;
    for (size_t i = 1; i < 7; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

std::string normalizeHeaderKey(std::string_view sv) {
    std::string t = trim(sv);
    std::string out;
    out.reserve(t.size());
    bool lastSep = false;
    for (unsigned char c : t) {
        if (c == ' ' || c == '-' || c == '_' || c == '.' || c == '/') {
            if (!out.empty() && !lastSep) {
                out.push_back('_');
                lastSep = true;
            }
        } else {
            out.push_back(static_cast<char>(std::tolower(c)));
            lastSep = false;
        }
    }
    if (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

int parseMonthNameAbbrev(std::string_view tok) {
    static constexpr const char* kMonths[12] = {
        "jan", "feb", "mar", "apr", "may", "jun",
        "jul", "aug", "sep", "oct", "nov", "dec"
    };
    if (tok.size() < 3) return 0;
    char low[3] = {
        static_cast<char>(std::tolower(static_cast<unsigned char>(tok[0]))),
        static_cast<char>(std::tolower(static_cast<unsigned char>(tok[1]))),
        static_cast<char>(std::tolower(static_cast<unsigned char>(tok[2])))
    };
    for (int i = 0; i < 12; ++i) {
        if (low[0] == kMonths[i][0] && low[1] == kMonths[i][1] && low[2] == kMonths[i][2]) {
            return i + 1;
        }
    }
    return 0;
}

std::optional<calendar::CivilDate> parseDateWithFormat(std::string_view s, DateFormat fmt) {
    std::string t = trim(s);
    if (t.empty()) return std::nullopt;
    if (fmt == DateFormat::IsoYmd) {
        if (auto iso = calendar::CivilDate::parseIso(t)) return iso;
    }

    // Split on '-', '/', or '.' into 3 tokens
    std::vector<std::string> parts;
    std::string cur;
    for (char c : t) {
        if (c == '-' || c == '/' || c == '.' || c == ' ') {
            if (!cur.empty()) {
                parts.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    if (parts.size() != 3) return std::nullopt;

    auto toPositiveInt = [](const std::string& p) -> std::optional<int> {
        if (p.empty() || p.size() > 4) return std::nullopt;
        int val = 0;
        for (char c : p) {
            if (c < '0' || c > '9') return std::nullopt;
            val = val * 10 + (c - '0');
        }
        return val;
    };

    // Case 1: 4-digit year first (YYYY-M-D or YYYY/MM/DD or YYYY-Jan-01)
    if (parts[0].size() == 4) {
        auto y = toPositiveInt(parts[0]);
        auto m = toPositiveInt(parts[1]);
        if (!m) {
            int mn = parseMonthNameAbbrev(parts[1]);
            if (mn > 0) m = mn;
        }
        auto d = toPositiveInt(parts[2]);
        if (!y || !m || !d) return std::nullopt;
        calendar::CivilDate dt{*y, *m, *d};
        return calendar::isValidCivilDate(dt) ? std::optional<calendar::CivilDate>(dt) : std::nullopt;
    }

    // Case 2: 4-digit year last (DD/MM/YYYY, DD-MM-YYYY, DD-Jan-2027, or explicit MM/DD/YYYY)
    if (parts[2].size() == 4) {
        auto y = toPositiveInt(parts[2]);
        if (!y) return std::nullopt;
        int namedMonth = parseMonthNameAbbrev(parts[1]);
        if (namedMonth > 0) {
            auto d = toPositiveInt(parts[0]);
            if (!d) return std::nullopt;
            calendar::CivilDate dt{*y, namedMonth, *d};
            return calendar::isValidCivilDate(dt) ? std::optional<calendar::CivilDate>(dt) : std::nullopt;
        }
        auto p1 = toPositiveInt(parts[0]);
        auto p2 = toPositiveInt(parts[1]);
        if (!p1 || !p2) return std::nullopt;
        calendar::CivilDate dt;
        dt.year = *y;
        if (fmt == DateFormat::ExplicitMdy) {
            dt.month = *p1;
            dt.day = *p2;
        } else {
            // Default to DD/MM/YYYY (standard Indian & international format); fall back to MM/DD if p2 > 12
            if (*p2 <= 12) {
                dt.day = *p1;
                dt.month = *p2;
            } else {
                dt.month = *p1;
                dt.day = *p2;
            }
        }
        return calendar::isValidCivilDate(dt) ? std::optional<calendar::CivilDate>(dt) : std::nullopt;
    }

    return std::nullopt;
}

std::string serializeColumnMap(const ColumnMap& m) {
    core::JsonValue root = core::JsonValue::Object{};
    core::JsonValue mapObj = core::JsonValue::Object{};
    for (const auto& [k, v] : m.canonicalToSource) {
        mapObj[k] = v;
    }
    root["canonicalToSource"] = std::move(mapObj);
    root["dateFormat"] = static_cast<int>(m.dateFormat);
    return root.dump(false);
}

void bindTextOrNull(sqlite3_stmt* stmt, int idx, const std::string& val) {
    if (val.empty()) sqlite3_bind_null(stmt, idx);
    else sqlite3_bind_text(stmt, idx, val.c_str(), static_cast<int>(val.size()), SQLITE_TRANSIENT);
}

std::string colText(sqlite3_stmt* stmt, int col) {
    const unsigned char* p = sqlite3_column_text(stmt, col);
    if (!p) return "";
    return reinterpret_cast<const char*>(p);
}

std::string makeDatasetId(DatasetKind kind, int year, int rev, const std::string& sha) {
    std::ostringstream oss;
    oss << toString(kind) << '-' << year << "-r" << rev << '-' << sha.substr(0, 8);
    return oss.str();
}

} // namespace

bool ImportReport::hasErrors() const {
    return std::any_of(findings.begin(), findings.end(),
                       [](const ValidationFinding& f) { return f.severity == Severity::Error; });
}

bool ImportReport::hasWarnings() const {
    return std::any_of(findings.begin(), findings.end(),
                       [](const ValidationFinding& f) { return f.severity == Severity::Warning; });
}

std::string toString(DatasetKind k) {
    return k == DatasetKind::Holiday ? "holiday" : "thaban";
}

std::string toString(DatasetStatus s) {
    switch (s) {
        case DatasetStatus::Draft: return "draft";
        case DatasetStatus::Validated: return "validated";
        case DatasetStatus::Reviewed: return "reviewed";
        case DatasetStatus::Approved: return "approved";
        case DatasetStatus::Archived: return "archived";
    }
    return "draft";
}

DatasetService::DatasetService() = default;
DatasetService::~DatasetService() { close(); }

bool DatasetService::open(const std::string& dbPath, std::string& errorOut) {
    close();
    if (sqlite3_open(dbPath.c_str(), &db_) != SQLITE_OK) {
        errorOut = db_ ? sqlite3_errmsg(db_) : "Failed to open SQLite database";
        close();
        return false;
    }
    return execSql(kSchemaSql, errorOut);
}

void DatasetService::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool DatasetService::execSql(const std::string& sql, std::string& errorOut) {
    char* errmsg = nullptr;
    int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        errorOut = errmsg ? errmsg : sqlite3_errmsg(db_);
        if (errmsg) sqlite3_free(errmsg);
        return false;
    }
    return true;
}

int DatasetService::nextRevisionNumber(DatasetKind kind, int year) const {
    const char* sql = "SELECT COALESCE(MAX(revision), 0) + 1 FROM datasets WHERE kind=? AND year=?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return 1;
    std::string k = toString(kind);
    sqlite3_bind_text(stmt, 1, k.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, year);
    int next = 1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        next = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return next;
}

ImportReport DatasetService::previewImport(
    std::string_view csvBytes,
    const ColumnMap& mapping,
    DatasetKind kind,
    int year,
    std::string_view source
) {
    ImportReport report;
    report.kind = kind;
    report.year = year;
    report.source = std::string(source);
    report.rawCsv = std::string(csvBytes);
    report.sha256 = core::sha256Hex(csvBytes);
    report.mapping = mapping;

    auto parsed = parseCsv(csvBytes);
    if (!parsed.ok) {
        report.findings.push_back({parsed.errorLine, Severity::Error, "CSV_PARSE", parsed.error});
        return report;
    }

    std::map<std::string, size_t> headerIdx;
    std::map<std::string, size_t> normHeaderIdx;
    for (size_t i = 0; i < parsed.headers.size(); ++i) {
        std::string exact = trim(parsed.headers[i]);
        headerIdx[exact] = i;
        std::string norm = normalizeHeaderKey(exact);
        if (!norm.empty() && normHeaderIdx.find(norm) == normHeaderIdx.end()) {
            normHeaderIdx[norm] = i;
        }
    }

    auto resolveCol = [&](const std::string& canonical) -> std::optional<size_t> {
        if (auto it = mapping.canonicalToSource.find(canonical); it != mapping.canonicalToSource.end()) {
            if (auto hi = headerIdx.find(it->second); hi != headerIdx.end()) return hi->second;
            if (auto ni = normHeaderIdx.find(normalizeHeaderKey(it->second)); ni != normHeaderIdx.end()) return ni->second;
        }
        if (auto hi = headerIdx.find(canonical); hi != headerIdx.end()) return hi->second;
        if (auto ni = normHeaderIdx.find(normalizeHeaderKey(canonical)); ni != normHeaderIdx.end()) return ni->second;
        return std::nullopt;
    };

    auto getField = [&](const CsvRow& row, const std::string& canonical) -> std::string {
        auto idx = resolveCol(canonical);
        if (!idx || *idx >= row.fields.size()) return "";
        return trim(row.fields[*idx]);
    };

    auto resolveColAny = [&](std::initializer_list<const char*> candidates) -> std::optional<size_t> {
        for (const char* name : candidates) {
            if (auto idx = resolveCol(name)) return idx;
        }
        return std::nullopt;
    };

    auto getFieldAny = [&](const CsvRow& row, std::initializer_list<const char*> candidates) -> std::string {
        auto idx = resolveColAny(candidates);
        if (!idx || *idx >= row.fields.size()) return "";
        return trim(row.fields[*idx]);
    };

    auto isBlankCsvRow = [](const CsvRow& row) -> bool {
        for (const auto& f : row.fields) {
            if (!trim(f).empty()) return false;
        }
        return true;
    };

    if (kind == DatasetKind::Holiday) {
        auto dateCol = resolveColAny({"date", "Date", "gregorian_date", "cal_date", "day_date"});
        if (!dateCol && parsed.headers.size() >= 2 && parseDateWithFormat(parsed.headers[0], mapping.dateFormat).has_value() == false) {
            // Check if first row's column 0 parses as a valid date
            if (!parsed.rows.empty() && !parsed.rows[0].fields.empty() &&
                parseDateWithFormat(parsed.rows[0].fields[0], mapping.dateFormat).has_value()) {
                dateCol = size_t(0);
            }
        }
        if (!dateCol) {
            report.findings.push_back({1, Severity::Error, "MISSING_COL", "Missing required 'date' / 'Date' column"});
            return report;
        }
        std::set<std::string> seenExact;
        for (const auto& row : parsed.rows) {
            if (isBlankCsvRow(row)) continue;
            std::string dateStr = (*dateCol < row.fields.size()) ? trim(row.fields[*dateCol]) : "";
            auto dt = parseDateWithFormat(dateStr, mapping.dateFormat);
            if (!dt) {
                report.findings.push_back({row.lineNumber, Severity::Error, "INVALID_DATE",
                                           "Invalid or ambiguous date: '" + dateStr + "'"});
                continue;
            }
            calendar::HolidayEntry e;
            e.date = *dt;
            e.nameEn = getFieldAny(row, {"name_en", "Holiday_Name", "holiday_name", "holiday", "name",
                                         "event", "event_name", "title", "occasion", "festival", "observance"});
            e.nameMniMtei = getFieldAny(row, {"name_mni_mtei", "holiday_meitei_mayek", "meitei_mayek", "mayek", "Thaban_Meitei_Mayek"});
            e.nameMniBeng = getFieldAny(row, {"name_mni_beng", "holiday_bengali", "bengali", "bangla", "Thaban_Bengali"});
            e.nameHi = getFieldAny(row, {"name_hi", "name_hindi", "hindi"});
            if (e.nameEn.empty() && e.nameMniMtei.empty() && e.nameMniBeng.empty() && e.nameHi.empty() &&
                parsed.headers.size() == 2 && row.fields.size() >= 2 && *dateCol == 0) {
                e.nameEn = trim(row.fields[1]);
            }
            e.category = getFieldAny(row, {"category", "Category", "type"});
            e.color = trim(getFieldAny(row, {"color", "Color"}));
            e.region = getFieldAny(row, {"region", "Region"});
            if (e.region.empty() && !report.source.empty()) e.region = "Manipur";
            e.source = getFieldAny(row, {"source", "Source", "Notes", "notes"});
            e.eventId = getFieldAny(row, {"event_id", "eventId"});
            e.rowNumber = row.lineNumber;
            std::string prio = trim(getFieldAny(row, {"priority", "Priority"}));
            if (!prio.empty()) {
                try { e.priority = std::stoi(prio); } catch (...) { e.priority = 0; }
            }

            if (e.color.empty()) {
                if (e.category.find("General") != std::string::npos) e.color = "#B91C1C";
                else if (e.category.find("Restricted") != std::string::npos) e.color = "#D97706";
                else if (e.category.find("Public") != std::string::npos || e.category.find("N.I.") != std::string::npos) e.color = "#1D4ED8";
                else e.color = "#C00000";
            }

            if (e.nameEn.empty() && e.nameMniMtei.empty() && e.nameMniBeng.empty() && e.nameHi.empty()) {
                report.findings.push_back({row.lineNumber, Severity::Error, "MISSING_NAME",
                                           "At least one localized holiday name is required"});
                continue;
            }
            if (!isValidHexColor(e.color)) {
                report.findings.push_back({row.lineNumber, Severity::Error, "INVALID_COLOR",
                                           "Invalid hex color: '" + e.color + "'"});
                continue;
            }
            if (e.date.year != year) {
                report.findings.push_back({row.lineNumber, Severity::Warning, "YEAR_MISMATCH",
                                           "Date year " + std::to_string(e.date.year) +
                                               " differs from dataset year " + std::to_string(year)});
            }

            std::string sig = e.date.toIsoString() + "|" + e.nameEn + "|" + e.nameMniMtei + "|" +
                              e.nameMniBeng + "|" + e.nameHi + "|" + e.category;
            if (!seenExact.insert(sig).second) {
                report.findings.push_back({row.lineNumber, Severity::Warning, "DUPLICATE_ROW",
                                           "Exact duplicate holiday row skipped/flagged"});
                continue;
            }
            report.holidays.push_back(std::move(e));
        }
    } else {
        auto dateCol = resolveColAny({"gregorian_date", "Date", "date", "cal_date", "day_date"});
        if (!dateCol && parsed.headers.size() >= 2 &&
            !parsed.rows.empty() && !parsed.rows[0].fields.empty() &&
            parseDateWithFormat(parsed.rows[0].fields[0], mapping.dateFormat).has_value()) {
            dateCol = size_t(0);
        }
        if (!dateCol) {
            report.findings.push_back({1, Severity::Error, "MISSING_COL",
                                       "Missing required 'gregorian_date' / 'Date' column"});
            return report;
        }
        std::set<std::string> seenExact;
        std::map<calendar::CivilDate, int> dateOrderCounter;
        for (const auto& row : parsed.rows) {
            if (isBlankCsvRow(row)) continue;
            std::string dateStr = (*dateCol < row.fields.size()) ? trim(row.fields[*dateCol]) : "";
            auto dt = parseDateWithFormat(dateStr, mapping.dateFormat);
            if (!dt) {
                report.findings.push_back({row.lineNumber, Severity::Error, "INVALID_DATE",
                                           "Invalid or ambiguous gregorian_date: '" + dateStr + "'"});
                continue;
            }
            calendar::LunarEntry e;
            e.gregorianDate = *dt;
            e.lunarMonthId = getFieldAny(row, {"lunar_month_id", "lunar_month", "thaban_month"});
            e.lunarMonthMtei = getFieldAny(row, {"lunar_month_mtei"});
            e.lunarMonthBeng = getFieldAny(row, {"lunar_month_beng"});
            e.lunarDay = getFieldAny(row, {"lunar_day", "thaban_day", "tithi_day"});
            e.phase = getFieldAny(row, {"phase", "Lunar_Event", "lunar_event"});
            e.displayMtei = getFieldAny(row, {"display_mtei", "Thaban_Meitei_Mayek", "meitei_mayek", "mayek", "mtei"});
            e.displayBeng = getFieldAny(row, {"display_beng", "Thaban_Bengali", "bengali", "bangla", "beng"});
            e.rawLabel = getFieldAny(row, {"raw_label", "Thaban_English", "thaban", "english", "lunar_date", "tithi", "label"});
            if (e.rawLabel.empty() && e.displayMtei.empty() && e.displayBeng.empty() &&
                parsed.headers.size() == 2 && row.fields.size() >= 2 && *dateCol == 0) {
                e.rawLabel = trim(row.fields[1]);
            }
            e.remarks = getFieldAny(row, {"remarks", "Calendar_Observance", "calendar_observance", "notes"});
            e.source = getFieldAny(row, {"source", "Source"});
            e.rowNumber = row.lineNumber;

            std::string orderStr = trim(getField(row, "entry_order"));
            if (!orderStr.empty()) {
                try { e.entryOrder = std::stoi(orderStr); } catch (...) { e.entryOrder = dateOrderCounter[*dt]++; }
            } else {
                e.entryOrder = dateOrderCounter[*dt]++;
            }

            std::string interStr = trim(getField(row, "is_intercalary"));
            if (!interStr.empty()) {
                if (interStr == "1" || interStr == "true" || interStr == "TRUE" || interStr == "yes") {
                    e.isIntercalary = true;
                } else if (interStr == "0" || interStr == "false" || interStr == "FALSE" || interStr == "no") {
                    e.isIntercalary = false;
                }
            }

            bool hasLabel = !e.rawLabel.empty() || !e.displayMtei.empty() || !e.displayBeng.empty() ||
                            (!e.lunarDay.empty() && (!e.lunarMonthId.empty() || !e.lunarMonthMtei.empty() || !e.lunarMonthBeng.empty()));
            if (!hasLabel) {
                report.findings.push_back({row.lineNumber, Severity::Error, "MISSING_LUNAR_LABEL",
                                           "Thaban row requires a display label, raw_label, or structured month/day"});
                continue;
            }

            // Duplicate identical entries are flagged; multiple distinct entries / repeated lunar days are preserved.
            std::string sig = e.gregorianDate.toIsoString() + "|" + e.rawLabel + "|" +
                              e.displayMtei + "|" + e.displayBeng + "|" + e.lunarMonthId + "|" + e.lunarDay;
            if (!seenExact.insert(sig).second) {
                report.findings.push_back({row.lineNumber, Severity::Warning, "DUPLICATE_ENTRY",
                                           "Identical Thaban entry detected on same Gregorian date"});
                continue;
            }
            report.thaban.push_back(std::move(e));
        }
    }

    return report;
}

std::optional<DatasetRevision> DatasetService::commitImport(
    const ImportReport& report,
    CommitPolicy policy,
    std::string& errorOut
) {
    if (!db_) {
        errorOut = "Database is not open";
        return std::nullopt;
    }
    if (report.hasErrors() && policy == CommitPolicy::AllOrNothing) {
        errorOut = "Import contains validation errors; all-or-nothing commit aborted";
        return std::nullopt;
    }

    int rev = nextRevisionNumber(report.kind, report.year);
    std::string id = makeDatasetId(report.kind, report.year, rev, report.sha256);
    std::string statusStr = report.hasErrors() ? "draft" : "validated";
    std::string kindStr = toString(report.kind);
    std::string mapJson = serializeColumnMap(report.mapping);

    if (!execSql("BEGIN TRANSACTION;", errorOut)) return std::nullopt;

    auto rollback = [&]() {
        std::string ignore;
        execSql("ROLLBACK;", ignore);
    };

    const char* insDs =
        "INSERT INTO datasets (id, kind, year, revision, sha256, source, status, raw_csv, mapping_json) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, insDs, -1, &stmt, nullptr) != SQLITE_OK) {
        errorOut = sqlite3_errmsg(db_);
        rollback();
        return std::nullopt;
    }
    sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, kindStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, report.year);
    sqlite3_bind_int(stmt, 4, rev);
    sqlite3_bind_text(stmt, 5, report.sha256.c_str(), -1, SQLITE_TRANSIENT);
    bindTextOrNull(stmt, 6, report.source);
    sqlite3_bind_text(stmt, 7, statusStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_blob(stmt, 8, report.rawCsv.data(), static_cast<int>(report.rawCsv.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, mapJson.c_str(), -1, SQLITE_TRANSIENT);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        errorOut = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        rollback();
        return std::nullopt;
    }
    sqlite3_finalize(stmt);

    if (report.kind == DatasetKind::Holiday) {
        const char* insHol =
            "INSERT INTO holidays (id, dataset_id, date, name_en, name_mni_mtei, name_mni_beng, "
            "name_hi, category, color, region, source, priority, row_number) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
        if (sqlite3_prepare_v2(db_, insHol, -1, &stmt, nullptr) != SQLITE_OK) {
            errorOut = sqlite3_errmsg(db_);
            rollback();
            return std::nullopt;
        }
        for (size_t i = 0; i < report.holidays.size(); ++i) {
            const auto& h = report.holidays[i];
            std::string hid = id + "-h" + std::to_string(i + 1);
            std::string dt = h.date.toIsoString();
            sqlite3_reset(stmt);
            sqlite3_bind_text(stmt, 1, hid.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, dt.c_str(), -1, SQLITE_TRANSIENT);
            bindTextOrNull(stmt, 4, h.nameEn);
            bindTextOrNull(stmt, 5, h.nameMniMtei);
            bindTextOrNull(stmt, 6, h.nameMniBeng);
            bindTextOrNull(stmt, 7, h.nameHi);
            bindTextOrNull(stmt, 8, h.category);
            bindTextOrNull(stmt, 9, h.color);
            bindTextOrNull(stmt, 10, h.region);
            bindTextOrNull(stmt, 11, h.source);
            sqlite3_bind_int(stmt, 12, h.priority);
            sqlite3_bind_int(stmt, 13, h.rowNumber);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                errorOut = sqlite3_errmsg(db_);
                sqlite3_finalize(stmt);
                rollback();
                return std::nullopt;
            }
        }
        sqlite3_finalize(stmt);
    } else {
        const char* insLun =
            "INSERT INTO lunar_dates (id, dataset_id, gregorian_date, lunar_month_id, "
            "lunar_month_mtei, lunar_month_beng, lunar_day, phase, display_mtei, display_beng, "
            "raw_label, remarks, source, entry_order, is_intercalary, row_number) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
        if (sqlite3_prepare_v2(db_, insLun, -1, &stmt, nullptr) != SQLITE_OK) {
            errorOut = sqlite3_errmsg(db_);
            rollback();
            return std::nullopt;
        }
        for (size_t i = 0; i < report.thaban.size(); ++i) {
            const auto& l = report.thaban[i];
            std::string lid = id + "-l" + std::to_string(i + 1);
            std::string dt = l.gregorianDate.toIsoString();
            sqlite3_reset(stmt);
            sqlite3_bind_text(stmt, 1, lid.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, dt.c_str(), -1, SQLITE_TRANSIENT);
            bindTextOrNull(stmt, 4, l.lunarMonthId);
            bindTextOrNull(stmt, 5, l.lunarMonthMtei);
            bindTextOrNull(stmt, 6, l.lunarMonthBeng);
            bindTextOrNull(stmt, 7, l.lunarDay);
            bindTextOrNull(stmt, 8, l.phase);
            bindTextOrNull(stmt, 9, l.displayMtei);
            bindTextOrNull(stmt, 10, l.displayBeng);
            bindTextOrNull(stmt, 11, l.rawLabel);
            bindTextOrNull(stmt, 12, l.remarks);
            bindTextOrNull(stmt, 13, l.source);
            sqlite3_bind_int(stmt, 14, l.entryOrder);
            if (l.isIntercalary.has_value()) sqlite3_bind_int(stmt, 15, *l.isIntercalary ? 1 : 0);
            else sqlite3_bind_null(stmt, 15);
            sqlite3_bind_int(stmt, 16, l.rowNumber);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                errorOut = sqlite3_errmsg(db_);
                sqlite3_finalize(stmt);
                rollback();
                return std::nullopt;
            }
        }
        sqlite3_finalize(stmt);
    }

    if (!execSql("COMMIT;", errorOut)) {
        rollback();
        return std::nullopt;
    }

    DatasetRevision out;
    out.id = id;
    out.kind = report.kind;
    out.year = report.year;
    out.revision = rev;
    out.sha256 = report.sha256;
    out.source = report.source;
    out.status = report.hasErrors() ? DatasetStatus::Draft : DatasetStatus::Validated;
    return out;
}

std::optional<DatasetRevision> DatasetService::approve(
    const std::string& datasetId,
    const std::string& reviewer,
    const std::string& timestampIso,
    std::string& errorOut
) {
    auto existing = getRevision(datasetId);
    if (!existing) {
        errorOut = "Dataset revision not found: " + datasetId;
        return std::nullopt;
    }
    if (existing->status == DatasetStatus::Approved || existing->status == DatasetStatus::Archived) {
        errorOut = "Approved or archived datasets are immutable";
        return std::nullopt;
    }
    if (reviewer.empty()) {
        errorOut = "Reviewer name is required for approval";
        return std::nullopt;
    }
    const char* sql = "UPDATE datasets SET status='approved', reviewer=?, approved_at=? WHERE id=?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        errorOut = sqlite3_errmsg(db_);
        return std::nullopt;
    }
    sqlite3_bind_text(stmt, 1, reviewer.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, timestampIso.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, datasetId.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        errorOut = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        return std::nullopt;
    }
    sqlite3_finalize(stmt);
    return getRevision(datasetId);
}

std::optional<DatasetRevision> DatasetService::getRevision(const std::string& datasetId) const {
    if (!db_) return std::nullopt;
    const char* sql =
        "SELECT id, kind, year, revision, sha256, source, status, reviewer, approved_at "
        "FROM datasets WHERE id=?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return std::nullopt;
    sqlite3_bind_text(stmt, 1, datasetId.c_str(), -1, SQLITE_TRANSIENT);
    std::optional<DatasetRevision> res;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        DatasetRevision r;
        r.id = colText(stmt, 0);
        r.kind = colText(stmt, 1) == "holiday" ? DatasetKind::Holiday : DatasetKind::Thaban;
        r.year = sqlite3_column_int(stmt, 2);
        r.revision = sqlite3_column_int(stmt, 3);
        r.sha256 = colText(stmt, 4);
        r.source = colText(stmt, 5);
        std::string st = colText(stmt, 6);
        if (st == "validated") r.status = DatasetStatus::Validated;
        else if (st == "reviewed") r.status = DatasetStatus::Reviewed;
        else if (st == "approved") r.status = DatasetStatus::Approved;
        else if (st == "archived") r.status = DatasetStatus::Archived;
        else r.status = DatasetStatus::Draft;
        r.reviewer = colText(stmt, 7);
        r.approvedAt = colText(stmt, 8);
        res = std::move(r);
    }
    sqlite3_finalize(stmt);
    return res;
}

std::vector<calendar::HolidayEntry> DatasetService::loadHolidays(const std::string& datasetId) const {
    std::vector<calendar::HolidayEntry> out;
    if (!db_) return out;
    const char* sql =
        "SELECT date, name_en, name_mni_mtei, name_mni_beng, name_hi, category, color, "
        "region, source, priority, row_number FROM holidays WHERE dataset_id=? ORDER BY date, priority;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_text(stmt, 1, datasetId.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        auto dt = calendar::CivilDate::parseIso(colText(stmt, 0));
        if (!dt) continue;
        calendar::HolidayEntry h;
        h.date = *dt;
        h.nameEn = colText(stmt, 1);
        h.nameMniMtei = colText(stmt, 2);
        h.nameMniBeng = colText(stmt, 3);
        h.nameHi = colText(stmt, 4);
        h.category = colText(stmt, 5);
        h.color = colText(stmt, 6);
        h.region = colText(stmt, 7);
        h.source = colText(stmt, 8);
        h.priority = sqlite3_column_int(stmt, 9);
        h.rowNumber = sqlite3_column_int(stmt, 10);
        out.push_back(std::move(h));
    }
    sqlite3_finalize(stmt);
    return out;
}

std::vector<calendar::LunarEntry> DatasetService::loadThaban(const std::string& datasetId) const {
    std::vector<calendar::LunarEntry> out;
    if (!db_) return out;
    const char* sql =
        "SELECT gregorian_date, lunar_month_id, lunar_month_mtei, lunar_month_beng, lunar_day, "
        "phase, display_mtei, display_beng, raw_label, remarks, source, entry_order, is_intercalary, row_number "
        "FROM lunar_dates WHERE dataset_id=? ORDER BY gregorian_date, entry_order;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;
    sqlite3_bind_text(stmt, 1, datasetId.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        auto dt = calendar::CivilDate::parseIso(colText(stmt, 0));
        if (!dt) continue;
        calendar::LunarEntry l;
        l.gregorianDate = *dt;
        l.lunarMonthId = colText(stmt, 1);
        l.lunarMonthMtei = colText(stmt, 2);
        l.lunarMonthBeng = colText(stmt, 3);
        l.lunarDay = colText(stmt, 4);
        l.phase = colText(stmt, 5);
        l.displayMtei = colText(stmt, 6);
        l.displayBeng = colText(stmt, 7);
        l.rawLabel = colText(stmt, 8);
        l.remarks = colText(stmt, 9);
        l.source = colText(stmt, 10);
        l.entryOrder = sqlite3_column_int(stmt, 11);
        if (sqlite3_column_type(stmt, 12) != SQLITE_NULL) {
            l.isIntercalary = sqlite3_column_int(stmt, 12) != 0;
        }
        l.rowNumber = sqlite3_column_int(stmt, 13);
        out.push_back(std::move(l));
    }
    sqlite3_finalize(stmt);
    return out;
}

RevisionDiff DatasetService::diffHolidays(const std::string& revAId, const std::string& revBId) const {
    RevisionDiff diff;
    auto a = loadHolidays(revAId);
    auto b = loadHolidays(revBId);

    std::map<std::string, std::string> mapA, mapB;
    for (const auto& h : a) {
        mapA[h.date.toIsoString() + ":" + h.nameEn] = h.category + "|" + h.color + "|" + h.nameMniMtei;
    }
    for (const auto& h : b) {
        mapB[h.date.toIsoString() + ":" + h.nameEn] = h.category + "|" + h.color + "|" + h.nameMniMtei;
    }
    for (const auto& [k, v] : mapB) {
        auto it = mapA.find(k);
        if (it == mapA.end()) diff.added.push_back(k);
        else if (it->second != v) diff.modified.push_back(k);
    }
    for (const auto& [k, _] : mapA) {
        if (mapB.find(k) == mapB.end()) diff.removed.push_back(k);
    }
    return diff;
}

} // namespace omega::datasets
