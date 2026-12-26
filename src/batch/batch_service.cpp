#include "batch/batch_service.hpp"

#include "core/json.hpp"
#include "preflight/preflight_service.hpp"
#include "core/sha256.hpp"
#include "datasets/csv_parser.hpp"
#include "export/cmyk_pdf_writer.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>

namespace omega::batch {
namespace fs = std::filesystem;

static std::string filenameKey(std::string name) {
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}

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

std::string BatchReport::toJson() const {
    core::JsonValue root(core::JsonValue::Object{});
    root["total"] = total;
    root["succeeded"] = succeeded;
    root["failed"] = failed;
    root["outputDir"] = outputDir;
    root["manifestPath"] = manifestPath;
    core::JsonValue::Array arr;
    for (const auto& o : outcomes) {
        core::JsonValue item(core::JsonValue::Object{});
        item["clientId"] = o.clientId;
        item["outputFilename"] = o.outputFilename;
        item["outputPath"] = o.outputPath;
        item["sha256"] = o.sha256;
        item["success"] = o.success;
        if (!o.error.empty()) item["error"] = o.error;
        arr.push_back(std::move(item));
    }
    root["outcomes"] = std::move(arr);
    return root.dump(true);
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
        while (!usedNames.insert(filenameKey(candidate)).second) {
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

document::Document BatchService::instantiateVariant(
    const document::Document& templateDoc,
    const ClientVariant& client,
    const std::string& logoBaseDir,
    std::string& errorOut
) {
    errorOut.clear();
    if (client.clientId.empty()) {
        errorOut = "Missing client_id";
        return templateDoc;
    }

    document::Document doc = templateDoc;
    doc.invalidateApproval();
    doc.documentId = sanitizeOutputFilename(templateDoc.documentId + "_" + client.clientId);
    if (!client.companyName.empty()) {
        doc.title = client.companyName + " - " + templateDoc.title;
    }

    // Optional logo check and embed
    std::string embeddedLogoKey;
    if (!client.logoPath.empty()) {
        fs::path resolved(client.logoPath);
        if (resolved.is_relative() && !logoBaseDir.empty()) {
            resolved = fs::path(logoBaseDir) / resolved;
        }
        std::error_code ec;
        if (!fs::exists(resolved, ec) || !fs::is_regular_file(resolved, ec)) {
            errorOut = "Missing logo asset: " + client.logoPath;
            return doc;
        }
        std::ifstream ifs(resolved, std::ios::binary);
        if (!ifs) {
            errorOut = "Unreadable logo asset: " + client.logoPath;
            return doc;
        }
        std::string bytes((std::istreambuf_iterator<char>(ifs)),
                          std::istreambuf_iterator<char>());
        embeddedLogoKey = "assets/batch_" + sanitizeOutputFilename(client.clientId) +
                          resolved.extension().string();
        doc.assets[embeddedLogoKey] = std::move(bytes);
    }

    // Compose contact line fallback
    std::string contactLine;
    auto appendPart = [&](const std::string& p) {
        if (p.empty()) return;
        if (!contactLine.empty()) contactLine += " | ";
        contactLine += p;
    };
    appendPart(client.address);
    appendPart(client.phone);
    appendPart(client.website);

    bool boundLogo = false;
    for (auto& page : doc.pages) {
        for (auto& obj : page.objects) {
            if (obj.kind == document::ObjectKind::VariableText) {
                if (obj.variableKey == "company_name" && !client.companyName.empty()) obj.text = client.companyName;
                else if (obj.variableKey == "address" && !client.address.empty()) obj.text = client.address;
                else if (obj.variableKey == "phone" && !client.phone.empty()) obj.text = client.phone;
                else if (obj.variableKey == "website" && !client.website.empty()) obj.text = client.website;
                else if (obj.variableKey == "contact_line" && !contactLine.empty()) obj.text = contactLine;
                else {
                    auto it = client.customFields.find(obj.variableKey);
                    if (it != client.customFields.end()) obj.text = it->second;
                }
            } else if (!embeddedLogoKey.empty() && obj.kind == document::ObjectKind::Image &&
                       (obj.id.find("logo") != std::string::npos || obj.name.find("Logo") != std::string::npos)) {
                obj.assetPath = embeddedLogoKey;
                boundLogo |= obj.visible;
            }
        }
    }

    if (!embeddedLogoKey.empty() && !boundLogo) errorOut = "No visible logo frame in template";
    return doc;
}

BatchReport BatchService::exportBatchToDirectory(
    const document::Document& templateDoc,
    const calendar::CalendarModel& calendar,
    const std::vector<ClientVariant>& clients,
    const std::string& outputDir,
    const std::string& logoBaseDir,
    const export_engine::SvgExportOptions& svgOpts,
    const PrepareImages& prepare,
    bool validateOnly
) {
    BatchReport report;
    report.total = static_cast<int>(clients.size());
    // Claim an exclusive directory so concurrent runs cannot truncate old work.
    std::error_code ec;
    fs::path job(outputDir);
    if (!validateOnly) fs::create_directories(job, ec);
    for (int i = 1; !validateOnly && !ec; ++i) {
        auto candidate = job / ("batch-" + std::to_string(i));
        if (fs::create_directory(candidate, ec)) {
            job = candidate;
            break;
        }
    }
    if (ec) {
        report.error = "Cannot create batch directory: " + ec.message();
        report.failed = report.total;
        return report;
    }
    report.outputDir = job.string();
    std::set<std::string> usedNames;

    for (const auto& c : clients) {
        VariantOutcome outcome;
        outcome.clientId = c.clientId;
        std::string base = sanitizeOutputFilename(c.clientId + "_" + c.companyName);
        std::string candidate = base + ".pdf";
        int suffix = 1;
        while (!usedNames.insert(filenameKey(candidate)).second) {
            candidate = base + "_" + std::to_string(suffix++) + ".pdf";
        }
        outcome.outputFilename = candidate;
        const auto pdfPath = job / candidate;
        if (!validateOnly) outcome.outputPath = pdfPath.string();

        std::string varErr;
        document::Document variant = instantiateVariant(templateDoc, c, logoBaseDir, varErr);
        if (!varErr.empty()) {
            outcome.success = false;
            outcome.error = varErr;
            ++report.failed;
            report.outcomes.push_back(std::move(outcome));
            continue;
        }

        // Write real CMYK prepress PDF for every page of this client variant
        export_engine::CmykPdfOptions pdfOpts;
        pdfOpts.primaryDict = svgOpts.primaryDict;
        pdfOpts.includeBleed = svgOpts.includeBleed;
        pdfOpts.includeCropMarks = svgOpts.includeCropMarks;
        pdfOpts.includeRegistrationMarks = svgOpts.includeRegistrationMarks;
        pdfOpts.includeColorBar = svgOpts.includeColorBar;
        pdfOpts.includeBindingMarks = svgOpts.includeBindingMarks;
        pdfOpts.includeFoldLines = svgOpts.includeFoldLines;
        pdfOpts.showHolidays = svgOpts.showHolidays;

        pdfOpts.showThaban = svgOpts.showThaban;
        pdfOpts.showAdjacentDates = svgOpts.showAdjacentDates;
        pdfOpts.bilingualWeekdays = svgOpts.bilingualWeekdays;
        pdfOpts.secondaryWeekdayLocale = svgOpts.secondaryWeekdayLocale;
        pdfOpts.thabanScript = svgOpts.thabanScript;
        if (prepare) prepare(variant, pdfOpts);
        export_engine::CmykPrepressReport prep;
        if (validateOnly) {
            auto checks = preflight::PreflightService::check(variant, calendar);
            if (checks.hasBlockingErrors()) {
                for (const auto& finding : checks.findings) {
                    if (finding.severity == preflight::FindingSeverity::Error) {
                        prep.error = finding.code + " " + finding.location + ": " + finding.message;
                        break;
                    }
                }
            } else {
                export_engine::CmykPdfWriter::exportDocumentBytes(variant, calendar, pdfOpts, prep);
            }
        } else {
            prep = export_engine::CmykPdfWriter::exportDocumentToFile(pdfPath.string(), variant, calendar, pdfOpts);
        }
        if (!prep.ok) {
            outcome.success = false;
            outcome.error = prep.error;
            ++report.failed;
        } else {
            outcome.success = true;
            outcome.sha256 = prep.sha256;
            ++report.succeeded;
        }
        report.outcomes.push_back(std::move(outcome));
    }

    if (validateOnly) return report;
    fs::path manifestPath = job / "batch_manifest.json";
    report.manifestPath = manifestPath.string();
    std::ofstream mfs(manifestPath, std::ios::binary | std::ios::trunc);
    if (mfs) {
        std::string json = report.toJson();
        mfs.write(json.data(), static_cast<std::streamsize>(json.size()));
        mfs.close();
    }
    if (!mfs) {
        report.error = "Cannot save manifest: " + report.manifestPath;
        report.manifestPath.clear();
    }
    return report;
}

} // namespace omega::batch
