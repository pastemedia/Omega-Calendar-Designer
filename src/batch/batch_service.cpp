#include "batch/batch_service.hpp"

#include "datasets/csv_parser.hpp"

#include <cctype>
#include <set>

namespace omega::batch {

std::string sanitizeOutputFilename(std::string_view rawName) {
    std::string out;
    out.reserve(rawName.size());
    for (unsigned char c : rawName) {
        if (std::isalnum(c) || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ' || c == '.') {
            out.push_back('_');
        }
    }
    if (out.empty()) out = "client";
    return out;
}

std::vector<ClientVariant> BatchService::parseClientsCsv(std::string_view csvBytes, std::string& errorOut) {
    std::vector<ClientVariant> out;
    auto parsed = datasets::parseCsv(csvBytes);
    if (!parsed.ok) {
        errorOut = parsed.error;
        return out;
    }

    std::map<std::string, size_t> col;
    for (size_t i = 0; i < parsed.headers.size(); ++i) col[parsed.headers[i]] = i;
    auto get = [&](const datasets::CsvRow& r, const std::string& name) -> std::string {
        auto it = col.find(name);
        if (it == col.end() || it->second >= r.fields.size()) return "";
        return r.fields[it->second];
    };

    for (const auto& row : parsed.rows) {
        ClientVariant v;
        v.clientId = get(row, "client_id");
        v.companyName = get(row, "company_name");
        v.address = get(row, "address");
        v.phone = get(row, "phone");
        v.website = get(row, "website");
        v.logoPath = get(row, "logo_path");
        out.push_back(std::move(v));
    }
    return out;
}

BatchReport BatchService::runDryMerge(
    const document::Document& /*templateDoc*/,
    const std::vector<ClientVariant>& clients,
    const std::map<std::string, bool>& existingLogos
) {
    BatchReport report;
    report.total = static_cast<int>(clients.size());
    std::set<std::string> usedNames;

    for (const auto& c : clients) {
        VariantOutcome outcome;
        outcome.clientId = c.clientId;
        std::string base = sanitizeOutputFilename(c.clientId + "_" + c.companyName);
        std::string candidate = base + ".pdf";
        int suffix = 1;
        while (!usedNames.insert(candidate).second) {
            candidate = base + "_" + std::to_string(suffix++) + ".pdf";
        }
        outcome.outputFilename = candidate;

        if (c.clientId.empty()) {
            outcome.success = false;
            outcome.error = "Missing client_id";
            ++report.failed;
        } else if (!c.logoPath.empty()) {
            auto it = existingLogos.find(c.logoPath);
            if (it == existingLogos.end() || !it->second) {
                outcome.success = false;
                outcome.error = "Missing logo asset: " + c.logoPath;
                ++report.failed;
            } else {
                outcome.success = true;
                ++report.succeeded;
            }
        } else {
            outcome.success = true;
            ++report.succeeded;
        }
        report.outcomes.push_back(std::move(outcome));
    }

    return report;
}

} // namespace omega::batch
