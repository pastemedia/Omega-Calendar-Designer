#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"
#include "export/svg_exporter.hpp"

#include "export/cmyk_pdf_writer.hpp"
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace omega::batch {

struct ClientVariant {
    std::string clientId;
    std::string companyName;
    std::string address;
    std::string phone;
    std::string website;
    std::string logoPath;
    std::map<std::string, std::string> customFields;
};

struct VariantOutcome {
    std::string clientId;
    std::string outputFilename;
    std::string outputPath;
    std::string sha256;
    bool success = false;
    std::string error;
};

struct BatchReport {
    int total = 0;
    int succeeded = 0;
    int failed = 0;
    std::string outputDir;
    std::string manifestPath;
    std::string error;
    std::vector<VariantOutcome> outcomes;

    std::string toJson() const;
};

std::string sanitizeOutputFilename(std::string_view rawName);

class BatchService {
public:
    static std::vector<ClientVariant> parseClientsCsv(std::string_view csvBytes, std::string& errorOut);

    // Produces per-client document variants and isolates missing-asset failures (BATCH-01).
    static BatchReport runDryMerge(
        const document::Document& templateDoc,
        const std::vector<ClientVariant>& clients,
        const std::map<std::string, bool>& existingLogos = {}
    );

    // Applies VariableText replacements and logo asset binding for one client variant.
    static document::Document instantiateVariant(
        const document::Document& templateDoc,
        const ClientVariant& client,
        const std::string& logoBaseDir,
        std::string& errorOut
    );

    using PrepareImages = std::function<void(const document::Document&, export_engine::CmykPdfOptions&)>;
    // Exports branded per-client PDF files and writes batch_manifest.json with SHA-256 hashes.
    static BatchReport exportBatchToDirectory(
        const document::Document& templateDoc,
        const calendar::CalendarModel& calendar,
        const std::vector<ClientVariant>& clients,
        const std::string& outputDir,
        const std::string& logoBaseDir = "",
        const export_engine::SvgExportOptions& svgOpts = {},
        const PrepareImages& prepare = {},
        bool validateOnly = false
    );
};

} // namespace omega::batch
