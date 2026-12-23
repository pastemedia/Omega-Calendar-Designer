#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"

#include <string>
#include <vector>

namespace omega::document {

struct TemplateInfo {
    std::string id;
    std::string name;
    std::string description;
    ProductType type = ProductType::Wall;
    Micrometre trimWidthUm = mmToUm(297);
    Micrometre trimHeightUm = mmToUm(420);
    Micrometre bleedUm = mmToUm(3);
    Micrometre safeUm = mmToUm(5);
    int defaultMonths = 12;
    std::string accentHex = "#1E3A8A";
};

class TemplateFactory {
public:
    static std::vector<TemplateInfo> builtInTemplates();
    static Document createDocument(
        const std::string& templateId,
        const std::string& title,
        int startYear,
        int startMonth = 1,
        int monthCount = 12,
        const std::string& companyName = "Omega Offset Printers",
        const std::string& contactLine = "Imphal, Manipur • www.omegaoffset.local"
    );
};

} // namespace omega::document
