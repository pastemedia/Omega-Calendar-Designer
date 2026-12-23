#include "calendar/civil_date.hpp"
#include "datasets/dataset_service.hpp"
#include "document/ocal_archive.hpp"

#include <fstream>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cout << "Omega Calendar Studio CLI v0.1.0\n"
                  << "Usage:\n"
                  << "  omega-calendar-cli generate <year> [sun|mon]\n"
                  << "  omega-calendar-cli validate-holiday <csv_path> <year>\n"
                  << "  omega-calendar-cli validate-thaban <csv_path> <year>\n";
        return 0;
    }

    std::string cmd = argv[1];
    if (cmd == "generate" && argc >= 3) {
        int year = std::stoi(argv[2]);
        omega::calendar::WeekRules rules;
        if (argc >= 4 && std::string(argv[3]) == "mon") {
            rules.firstWeekday = omega::calendar::WeekStart::Monday;
        }
        auto model = omega::calendar::CalendarService::generate({year, 1, 12}, rules);
        for (const auto& m : model.months) {
            std::cout << m.year << "-" << (m.month < 10 ? "0" : "") << m.month
                      << " (" << m.rows << " rows)\n";
        }
        return 0;
    }

    if ((cmd == "validate-holiday" || cmd == "validate-thaban") && argc >= 4) {
        std::ifstream ifs(argv[2], std::ios::binary);
        if (!ifs) {
            std::cerr << "Failed to open CSV: " << argv[2] << "\n";
            return 2;
        }
        std::string bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        int year = std::stoi(argv[3]);
        auto kind = (cmd == "validate-holiday")
                        ? omega::datasets::DatasetKind::Holiday
                        : omega::datasets::DatasetKind::Thaban;
        auto rep = omega::datasets::DatasetService::previewImport(bytes, {}, kind, year, argv[2]);
        std::cout << "SHA-256: " << rep.sha256 << "\n"
                  << "Holidays: " << rep.holidays.size()
                  << " | Thaban: " << rep.thaban.size()
                  << " | Findings: " << rep.findings.size() << "\n";
        for (const auto& f : rep.findings) {
            std::cout << "  [line " << f.rowNumber << "] " << f.code << ": " << f.message << "\n";
        }
        return rep.hasErrors() ? 1 : 0;
    }

    std::cerr << "Unknown or incomplete command.\n";
    return 1;
}
