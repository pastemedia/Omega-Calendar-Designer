#include "calendar/civil_date.hpp"
#include "datasets/dataset_service.hpp"
#include "document/template_factory.hpp"
#include "export/cmyk_pdf_writer.hpp"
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

OMEGA_TEST(CAL_compact_five_row_wrap_jan_2027) {
    calendar::WeekRules rules;
    rules.firstWeekday = calendar::WeekStart::Sunday;
    rules.compactFiveRowWrap = true;
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, rules);
    CHECK(cal.months.size() == 1);
    const auto& jan = cal.months[0];
    CHECK(jan.rows == 5);
    int primaryCount = 0;
    bool foundJan31Wrapped = false;
    for (const auto& cell : jan.cells) {
        if (!cell.isContext && cell.date.month == 1) {
            ++primaryCount;
            if (cell.date.day == 31 && cell.row == 0 && cell.col == 0) {
                foundJan31Wrapped = true;
            }
        }
    }
    CHECK(primaryCount == 31);
    CHECK(foundJan31Wrapped);
}

OMEGA_TEST(EXP_svg_bilingual_weekdays_and_ekadashi_crescent) {
    auto doc = document::TemplateFactory::createDocument("wall-17x24-npcc-13p", "House Style 2027", 2027, 1, 12);
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    calendar::LunarEntry ek;
    ek.gregorianDate = {2027, 1, 18};
    ek.rawLabel = "Wakching 11";
    ek.displayMtei = "ꯋꯥꯛꯆꯤꯡ ꯱꯱";
    ek.phase = "Ekadashi";
    calendar::CalendarService::attachDatasets(cal, {}, "", "", {ek}, "t1", "hash1");

    export_engine::SvgExportOptions opts;
    opts.showThaban = true;
    opts.bilingualWeekdays = true;
    opts.secondaryWeekdayLocale = localization::LocaleId::MniBeng;
    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, opts);
    CHECK(svg.find("Noto Sans Bengali") != std::string::npos);
    CHECK(svg.find("নোংমাইজিং") != std::string::npos);
    CHECK(svg.find("#0F766E") != std::string::npos); // Ekadashi crescent fill
}

OMEGA_TEST(EXP_cmyk_pdf_writer_emits_boxes_and_device_cmyk) {
    auto doc = document::TemplateFactory::createDocument("desk-955x650-dmu-13p", "DMU 2027 CMYK", 2027, 1, 12);
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(rep.usesDeviceCmyk);
    CHECK(rep.hasMediaBox);
    CHECK(rep.hasBleedBox);
    CHECK(rep.hasTrimBox);
    CHECK(rep.pageCount == static_cast<int>(doc.pages.size()));
    CHECK(!rep.sha256.empty());
    CHECK(pdf.find("%PDF-1.6") == 0);
    CHECK(pdf.find("/MediaBox") != std::string::npos);
    CHECK(pdf.find("/BleedBox") != std::string::npos);
    CHECK(pdf.find("/TrimBox") != std::string::npos);
    CHECK(pdf.find("1.000 1.000 1.000 1.000 K") != std::string::npos); // registration mark ink
    std::string json = rep.toJson();
    CHECK(json.find("\"colorSpace\": \"DeviceCMYK\"") != std::string::npos);
}

OMEGA_TEST(EXP_svg_bilingual_month_header_and_typography) {
    auto doc = document::TemplateFactory::createDocument("wall-17x24-npcc-13p", "Bilingual Typo Test", 2027, 1, 1);
    document::DocObject txt;
    txt.id = "typo-obj";
    txt.kind = document::ObjectKind::Text;
    txt.bounds = {document::mmToUm(10), document::mmToUm(10), document::mmToUm(120), document::mmToUm(15)};
    txt.text = "Imphal 2027 ꯏꯝꯐꯥꯜ";
    txt.fontFamily = "Noto Sans Meetei Mayek";
    txt.metadata["fontBold"] = "1";
    txt.metadata["fontItalic"] = "1";
    txt.metadata["textAlign"] = "center";
    doc.pages[0].objects.push_back(txt);

    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    calendar::LunarEntry le;
    le.gregorianDate = {2027, 1, 5};
    le.lunarMonthMtei = "ꯋꯥꯛꯆꯤꯡ";
    le.lunarMonthBeng = "ৱাকচিং";
    le.rawLabel = "Wakching 5";
    calendar::CalendarService::attachDatasets(cal, {}, "", "", {le}, "t", "h");

    export_engine::SvgExportOptions opts;
    opts.showThaban = true;
    opts.bilingualWeekdays = true;
    opts.secondaryWeekdayLocale = localization::LocaleId::MniMtei;
    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, opts);
    CHECK(svg.find("ꯖꯥꯅꯨꯋꯥꯔꯤ") != std::string::npos);
    CHECK(svg.find("ꯋꯥꯛꯆꯤꯡ") != std::string::npos);
    CHECK(svg.find("font-weight=\"700\"") != std::string::npos);
    CHECK(svg.find("font-style=\"italic\"") != std::string::npos);
    CHECK(svg.find("text-anchor=\"middle\"") != std::string::npos);
}

OMEGA_TEST(EXP_cmyk_pdf_embeds_raster_image_and_holiday_table) {
    document::PageConfig cfg{1, true, false, false};
    auto doc = document::TemplateFactory::createDocumentWithConfig(
        "desk-955x650-dmu-13p", "CMYK Embed 2027", 2027, 1, cfg);
    document::DocObject imgObj;
    imgObj.id = "hero-embed";
    imgObj.kind = document::ObjectKind::Image;
    imgObj.assetPath = "assets/test_patch.raw";
    imgObj.bounds = {document::mmToUm(10), document::mmToUm(20), document::mmToUm(60), document::mmToUm(40)};
    doc.pages[0].objects.push_back(imgObj);

    document::DocObject coverTable;
    coverTable.id = "cover-holidays";
    coverTable.kind = document::ObjectKind::Legend;
    coverTable.bounds = {document::mmToUm(80), document::mmToUm(20), document::mmToUm(120), document::mmToUm(90)};
    doc.pages[0].objects.push_back(coverTable);

    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    calendar::HolidayEntry h;
    h.date = {2027, 1, 26};
    h.nameEn = "Republic Day";
    h.category = "Public";
    calendar::LunarEntry ek;
    ek.gregorianDate = {2027, 1, 18};
    ek.phase = "Ekadashi";
    ek.rawLabel = "Wakching 11";
    calendar::CalendarService::attachDatasets(cal, {h}, "h", "hh", {ek}, "t", "th");

    export_engine::CmykPdfOptions opts;
    export_engine::EmbeddedRasterImage patch;
    patch.width = 4;
    patch.height = 4;
    patch.components = 4;
    patch.rawPixels.assign(4 * 4 * 4, static_cast<char>(128));
    opts.rasterImages["assets/test_patch.raw"] = patch;

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, opts, rep);
    CHECK(rep.ok);
    CHECK(rep.embeddedImageCount == 1);
    CHECK(pdf.find("/Subtype /Image") != std::string::npos);
    CHECK(pdf.find("/Filter /FlateDecode") != std::string::npos);
    CHECK(pdf.find("/Im1 Do") != std::string::npos);
    CHECK(pdf.find("PUBLIC HOLIDAYS & FESTIVALS") != std::string::npos);
    CHECK(pdf.find("Republic Day") != std::string::npos);
    CHECK(pdf.find("0.870 0.150 0.520 0.350 k") != std::string::npos); // Ekadashi crescent teal CMYK
}

OMEGA_TEST(EXP_svg_rotation_and_decoupled_font_size_pt) {
    auto doc = document::TemplateFactory::createDocument("wall-17x24-npcc-13p", "Rot Font Test", 2027, 1, 1);
    document::DocObject txt;
    txt.id = "rot-txt";
    txt.kind = document::ObjectKind::Text;
    // Tall 40 mm box, but explicit 24 pt font should emit ~8.47 mm (not 23.2 mm auto height-scaled)
    txt.bounds = {document::mmToUm(20), document::mmToUm(30), document::mmToUm(100), document::mmToUm(40)};
    txt.text = "Rotated Label";
    txt.metadata["rotationDeg"] = "15";
    txt.metadata["fontSizePt"] = "24";
    doc.pages[0].objects.push_back(txt);

    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("<g transform=\"rotate(15.00 ") != std::string::npos);
    CHECK(svg.find("font-size=\"8.47\"") != std::string::npos);
    CHECK(svg.find("</g>") != std::string::npos);
}

OMEGA_TEST(EXP_svg_embeds_base64_image_data_uri) {
    auto doc = document::TemplateFactory::createDocument("wall-17x24-npcc-13p", "SVG Image Test", 2027, 1, 1);
    const std::string pngBytes = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n', 0, 0, 0, 13};
    doc.assets["assets/hero.png"] = pngBytes;

    document::DocObject img;
    img.id = "hero-img";
    img.name = "Image Placeholder";
    img.kind = document::ObjectKind::Image;
    img.bounds = {document::mmToUm(10), document::mmToUm(10), document::mmToUm(80), document::mmToUm(60)};
    img.assetPath = "assets/hero.png";
    img.opacity = 0.85;
    doc.pages[0].objects.push_back(img);

    document::DocObject badGrid;
    badGrid.id = "bad-grid";
    badGrid.kind = document::ObjectKind::CalendarGrid;
    badGrid.bounds = {document::mmToUm(10), document::mmToUm(80), document::mmToUm(100), document::mmToUm(80)};
    badGrid.metadata["monthsPerPage"] = "not-a-number";
    badGrid.metadata["sheetIndex"] = "abc";
    doc.pages[0].objects.push_back(badGrid);

    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("<image ") != std::string::npos);
    CHECK(svg.find("href=\"data:image/png;base64,iVBORw0KGgoAAAAN\"") != std::string::npos);
    CHECK(svg.find(">Image Placeholder<") == std::string::npos);
}




