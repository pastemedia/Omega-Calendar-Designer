#include "calendar/civil_date.hpp"
#include "datasets/dataset_service.hpp"
#include "document/template_factory.hpp"
#include "export/svg_exporter.hpp"
#include "localization/locale.hpp"
#include "preflight/preflight_service.hpp"
#include "test_harness.hpp"

#include <fstream>
#include <string>

using namespace omega;

namespace {
std::string readFixture(const std::string& relPath) {
    std::string full = std::string(OMEGA_SOURCE_DIR) + "/" + relPath;
    std::ifstream ifs(full, std::ios::binary);
    if (!ifs) return "";
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}
} // namespace

OMEGA_TEST(TPL_all_16_templates_generate_valid_docs) {
    auto templates = document::TemplateFactory::builtInTemplates();
    CHECK(templates.size() == 16);
    for (const auto& t : templates) {
        auto doc = document::TemplateFactory::createDocument(t.id, t.name, 2027, 1, t.defaultMonths);
        CHECK(!doc.pages.empty());
        CHECK(doc.pages.size() == static_cast<size_t>(t.defaultMonths));
        CHECK(doc.pages[0].boxes.trimBox.isValid());
        bool hasGrid = false;
        for (const auto& o : doc.pages[0].objects) {
            if (o.kind == document::ObjectKind::CalendarGrid) hasGrid = true;
        }
        CHECK(hasGrid);
    }
}

OMEGA_TEST(EXP_svg_contains_prepress_marks_and_holidays) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "Wall 2027", 2027, 1, 12);
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    calendar::HolidayEntry h;
    h.date = {2027, 1, 26};
    h.nameEn = "Republic Day";
    h.color = "#C00000";
    calendar::CalendarService::attachDatasets(cal, {h}, "h1", "abc", {}, "", "");

    export_engine::SvgExportOptions opts;
    opts.includeBleed = true;
    opts.includeCropMarks = true;
    opts.includeRegistrationMarks = true;
    opts.includeColorBar = true;

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, opts);
    CHECK(svg.find("<svg") != std::string::npos);
    CHECK(svg.find("prepress-marks") != std::string::npos);
    CHECK(svg.find("color-bar") != std::string::npos);
    CHECK(svg.find("Republic Day") != std::string::npos);
}

OMEGA_TEST(REAL_2027_manipur_holiday_and_thaban_full_coverage) {
    std::string holCsv = readFixture("resources/datasets/manipur_holiday_list_2027.csv");
    std::string thCsv = readFixture("resources/datasets/manipur_thaban_list_2027.csv");
    CHECK(!holCsv.empty());
    CHECK(!thCsv.empty());

    auto holRep = datasets::DatasetService::previewImport(
        holCsv, {}, datasets::DatasetKind::Holiday, 2027, "manipur_holiday_list_2027.csv");
    CHECK(!holRep.hasErrors());
    CHECK(holRep.holidays.size() == 65);

    auto thRep = datasets::DatasetService::previewImport(
        thCsv, {}, datasets::DatasetKind::Thaban, 2027, "manipur_thaban_list_2027.csv");
    CHECK(!thRep.hasErrors());
    CHECK(thRep.thaban.size() == 365);

    // Verify repeated lunar day (2027-01-09 & 2027-01-10 both Wakching 2) preserved
    CHECK(thRep.thaban[8].rawLabel == "Wakching 2");
    CHECK(thRep.thaban[9].rawLabel == "Wakching 2");
    // Verify combined lunar day (2027-01-19 = Wakching 11/12) preserved
    CHECK(thRep.thaban[18].rawLabel == "Wakching 11/12");

    // Verify full 365-day Thaban coverage passes preflight with 0 blocking errors
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    calendar::CalendarService::attachDatasets(cal, holRep.holidays, "mh27", holRep.sha256,
                                              thRep.thaban, "mt27", thRep.sha256);
    document::Document doc;
    doc.documentId = "real-2027-test";
    doc.thabanRequired = true;
    auto pre = preflight::PreflightService::check(doc, cal, {300.0, true});
    CHECK(!pre.hasBlockingErrors());
    CHECK(pre.errorCount() == 0);
}

OMEGA_TEST(REAL_manipur_dictionaries_loaded) {
    localization::Dictionary mtei, beng;
    std::string err;
    CHECK(mtei.loadFromJsonString(readFixture("resources/dictionaries/mni-Mtei.json"), err));
    CHECK(beng.loadFromJsonString(readFixture("resources/dictionaries/mni-Beng.json"), err));
    CHECK(mtei.missingKeys({"weekday.0.full", "weekday.1.full", "weekday.6.full"}).empty());
    CHECK(beng.missingKeys({"weekday.0.full", "weekday.1.full", "weekday.6.full"}).empty());
}

OMEGA_TEST(TPL_page_configs_wall_and_desk_planner_covers) {
    for (int cp : {1, 2, 3, 4, 6, 12}) {
        document::PageConfig cfg{cp, false, false, false};
        auto doc = document::TemplateFactory::createDocumentWithConfig(
            "wall-monthly-a3-classic", "Wall Test", 2027, 1, cfg);
        CHECK(static_cast<int>(doc.pages.size()) == cp);

        cfg.includeCover = true;
        auto docWithCover = document::TemplateFactory::createDocumentWithConfig(
            "wall-monthly-a3-classic", "Wall + Cover", 2027, 1, cfg);
        CHECK(static_cast<int>(docWithCover.pages.size()) == cp + 1);
        CHECK(docWithCover.pages.front().role == "cover");
    }

    // Table calendar: 12 month pages + 12 paired planner pages + 2 covers = 26 pages
    document::PageConfig deskCfg{12, true, true, true};
    auto deskDoc = document::TemplateFactory::createDocumentWithConfig(
        "desk-8x6-tent", "2027 Table Calendar + Planner", 2027, 1, deskCfg);
    CHECK(deskDoc.pages.size() == 26);
    CHECK(deskDoc.pages.front().role == "cover");
    CHECK(deskDoc.pages[1].role == "month");
    CHECK(deskDoc.pages[2].role == "planner");
    CHECK(deskDoc.pages.back().role == "back");
}
