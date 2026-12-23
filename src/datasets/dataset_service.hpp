#pragma once

#include "calendar/civil_date.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;

namespace omega::datasets {

enum class DatasetKind {
    Holiday,
    Thaban
};

enum class DatasetStatus {
    Draft,
    Validated,
    Reviewed,
    Approved,
    Archived
};

enum class Severity {
    Info,
    Warning,
    Error
};

enum class DateFormat {
    IsoYmd,        // YYYY-MM-DD (default)
    ExplicitDmy,   // DD/MM/YYYY (operator selected)
    ExplicitMdy    // MM/DD/YYYY (operator selected)
};

struct ValidationFinding {
    int rowNumber = 0;
    Severity severity = Severity::Error;
    std::string code;
    std::string message;
};

struct ColumnMap {
    std::map<std::string, std::string> canonicalToSource; // e.g. "raw_label" -> "thaban"
    DateFormat dateFormat = DateFormat::IsoYmd;
};

struct ImportReport {
    DatasetKind kind = DatasetKind::Holiday;
    int year = 2027;
    std::string source;
    std::string rawCsv;
    std::string sha256;
    ColumnMap mapping;
    std::vector<calendar::HolidayEntry> holidays;
    std::vector<calendar::LunarEntry> thaban;
    std::vector<ValidationFinding> findings;

    bool hasErrors() const;
    bool hasWarnings() const;
};

struct DatasetRevision {
    std::string id;
    DatasetKind kind = DatasetKind::Holiday;
    int year = 2027;
    int revision = 1;
    std::string sha256;
    std::string source;
    DatasetStatus status = DatasetStatus::Draft;
    std::string reviewer;
    std::string approvedAt;
};

struct RevisionDiff {
    std::vector<std::string> added;
    std::vector<std::string> removed;
    std::vector<std::string> modified;
};

enum class CommitPolicy {
    AllOrNothing,
    AllowPartialWithApproval
};

std::string toString(DatasetKind k);
std::string toString(DatasetStatus s);

class DatasetService {
public:
    DatasetService();
    ~DatasetService();

    DatasetService(const DatasetService&) = delete;
    DatasetService& operator=(const DatasetService&) = delete;

    // Open SQLite file path or ":memory:" and apply schema migration.
    bool open(const std::string& dbPath, std::string& errorOut);
    void close();

    static ImportReport previewImport(
        std::string_view csvBytes,
        const ColumnMap& mapping,
        DatasetKind kind,
        int year,
        std::string_view source = ""
    );

    std::optional<DatasetRevision> commitImport(
        const ImportReport& report,
        CommitPolicy policy,
        std::string& errorOut
    );

    std::optional<DatasetRevision> approve(
        const std::string& datasetId,
        const std::string& reviewer,
        const std::string& timestampIso,
        std::string& errorOut
    );

    std::vector<calendar::HolidayEntry> loadHolidays(const std::string& datasetId) const;
    std::vector<calendar::LunarEntry> loadThaban(const std::string& datasetId) const;
    std::optional<DatasetRevision> getRevision(const std::string& datasetId) const;

    RevisionDiff diffHolidays(const std::string& revAId, const std::string& revBId) const;

private:
    bool execSql(const std::string& sql, std::string& errorOut);
    int nextRevisionNumber(DatasetKind kind, int year) const;

    sqlite3* db_ = nullptr;
};

} // namespace omega::datasets
