#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"

#include <string>
#include <vector>

namespace omega::preflight {

enum class FindingSeverity {
    Warning,
    Error // Blocking production error
};

struct PreflightFinding {
    FindingSeverity severity = FindingSeverity::Warning;
    std::string code;
    std::string location;
    std::string message;
    std::string remediation;
};

struct PreflightOptions {
    double minEffectivePpi = 300.0;
    bool requireThabanCoverage = false;
    bool checkTextOverflow = true;
    bool blockOnTextOverflow = false;
    bool checkRichBlackSmallText = true;
    bool checkMissingFonts = true;
    std::vector<std::string> availableFontFamilies;
};

struct PreflightReport {
    std::vector<PreflightFinding> findings;

    bool hasBlockingErrors() const;
    int errorCount() const;
    int warningCount() const;
};

class PreflightService {
public:
    static PreflightReport check(
        const document::Document& doc,
        const calendar::CalendarModel& calendar,
        const PreflightOptions& opts = {}, int pageIndex = -1
    );
};

} // namespace omega::preflight
