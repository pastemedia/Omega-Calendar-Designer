#pragma once

#include "document/document_model.hpp"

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
    bool success = false;
    std::string error;
};

struct BatchReport {
    int total = 0;
    int succeeded = 0;
    int failed = 0;
    std::vector<VariantOutcome> outcomes;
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
};

} // namespace omega::batch
