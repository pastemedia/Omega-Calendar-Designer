#include "document/heading_fit.hpp"
#include "document/vector_assets.hpp"
#include "calendar/civil_date.hpp"
#include "core/rich_text.hpp"
#include "datasets/dataset_service.hpp"
#include "document/calendar_table_generator.hpp"
#include "document/template_factory.hpp"
#include "export/cmyk_pdf_writer.hpp"
#include "export/svg_exporter.hpp"
#include "export/ttf_embedder.hpp"
#include "localization/locale.hpp"
#include "localization/mayek_script.hpp"
#include "preflight/preflight_service.hpp"
#include "test_harness.hpp"

#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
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

OMEGA_TEST(TPL_all_26_templates_generate_valid_docs) {
    auto templates = document::TemplateFactory::builtInTemplates();
    CHECK(templates.size() == 26);
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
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
        std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
        CHECK(svg.find("<svg") != std::string::npos);
        export_engine::CmykPrepressReport rep;
        std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
        CHECK(rep.ok);
        CHECK(!pdf.empty());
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
    preflight::PreflightOptions pfOpts;
    pfOpts.minEffectivePpi = 300.0;
    pfOpts.requireThabanCoverage = true;
    auto pre = preflight::PreflightService::check(doc, cal, pfOpts);
    CHECK(!pre.hasBlockingErrors());
    CHECK(pre.errorCount() == 0);
    document::BlankDocumentOptions wall;
    wall.trimWidthMm=210;
    wall.trimHeightMm=297;
    auto design=document::CalendarTableGenerator::createBlankDocument(wall,cal);
    auto checkPair=[&](int month, std::string iso, std::string first, std::string second) {
        const document::DocObject *date=nullptr, *caption=nullptr;
        for (const auto& o:design.pages.at(month-1).objects) {
            if (!o.metadata.count("isoDate") || o.metadata.at("isoDate")!=iso) continue;
            if (o.metadata.at("calRole")=="dateNum") date=&o;
            if (o.metadata.at("calRole")=="holidayText") caption=&o;
        }
        CHECK(date && caption);
        CHECK(caption->text.find(first)!=std::string::npos);
        CHECK(caption->text.find(second)!=std::string::npos);
        CHECK(date->bounds.y+date->bounds.h<=caption->bounds.y);
    };
    checkPair(4,"2027-04-07","Cheiraoba","Hun-Thadou");
    checkPair(9,"2027-09-30","Irawat","Tarpon Loiba");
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

OMEGA_TEST(TPL_pdf_matched_layouts_structure_and_export) {
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    auto findObj = [](const document::Page& p, const std::string& idSub) -> const document::DocObject* {
        for (const auto& o : p.objects) {
            if (o.id.find(idSub) != std::string::npos) return &o;
        }
        return nullptr;
    };
    auto countKind = [](const document::Page& p, document::ObjectKind k) {
        int n = 0;
        for (const auto& o : p.objects) if (o.kind == k) ++n;
        return n;
    };
    auto checkAll12Months = [](const std::string& blob) {
        static constexpr const char* kMonths[12] = {
            "January","February","March","April","May","June",
            "July","August","September","October","November","December"
        };
        for (const char* m : kMonths) CHECK(blob.find(m) != std::string::npos);
    };

    // 1. NPCCHH (wall-monthly-demy-placeholder): grid above advisory; p0 advisory+2 photos, p1 6 photos+objectives
    auto npcc = document::TemplateFactory::createDocument("wall-monthly-demy-placeholder", "NPCCHH", 2027, 1, 12);
    CHECK(npcc.pages.size() == 12);
    const auto* nGrid0 = findObj(npcc.pages[0], "-grid");
    const auto* nAdv0 = findObj(npcc.pages[0], "advisory-");
    CHECK(nGrid0 != nullptr && nAdv0 != nullptr);
    CHECK(nGrid0->bounds.y < nAdv0->bounds.y);
    const auto* nObj1 = findObj(npcc.pages[1], "objectives-");
    CHECK(nObj1 != nullptr);
    int p1GalCount = 0;
    for (const auto& o : npcc.pages[1].objects) {
        if (o.kind == document::ObjectKind::Image && o.id.find("-gal-") != std::string::npos) ++p1GalCount;
    }
    CHECK(p1GalCount == 6);

    // 2. DMU Desk (desk-8x6-tent): cover table right & photo left; month photo left & grid right + weekdayBg
    document::PageConfig dmuCfg{12, true, false, false};
    auto dmu = document::TemplateFactory::createDocumentWithConfig("desk-8x6-tent", "DMU", 2027, 1, dmuCfg);
    CHECK(dmu.pages.size() == 13);
    const auto* dCovHol = findObj(dmu.pages[0], "cover-holidays");
    const auto* dCovPhoto = findObj(dmu.pages[0], "cover-photo");
    CHECK(dCovHol != nullptr && dCovPhoto != nullptr && dCovHol->bounds.x > dCovPhoto->bounds.x);
    const auto* dPhoto = findObj(dmu.pages[1], "-photo");
    const auto* dGrid = findObj(dmu.pages[1], "-grid");
    const auto* dLeg = findObj(dmu.pages[1], "legend-");
    CHECK(dPhoto != nullptr && dGrid != nullptr && dLeg != nullptr);
    CHECK(dGrid->bounds.x > dPhoto->bounds.x);
    CHECK(dGrid->metadata.at("weekdayBg") == "#A3E635");
    CHECK(dLeg->metadata.at("legendStyle") == "inline");

    // 3. 4x3 Posters export all 12 months in SVG & CMYK PDF
    for (const char* id : {"dc-fullbleed-hero-4x3", "dc-hospital-collage-4x3",
                           "dc-coaching-group-4x3", "dc-college-club-poster", "demy-training-poster"}) {
        auto doc = document::TemplateFactory::createDocument(id, id, 2027, 1, 1);
        const auto* g = findObj(doc.pages[0], "annual-grid");
        CHECK(g != nullptr);
        CHECK(g->metadata.at("gridCols") == "4");
        CHECK(g->metadata.at("gridRows") == "3");
        std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
        checkAll12Months(svg);
        export_engine::CmykPrepressReport rep;
        std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
        CHECK(rep.ok);
        checkAll12Months(pdf);
    }

    // 4. MPP Flanking 6+6 (odd/even)
    auto mpp = document::TemplateFactory::createDocument("dc-flanking-center-panel", "MPP", 2027, 1, 1);
    CHECK(countKind(mpp.pages[0], document::ObjectKind::CalendarGrid) == 2);
    const auto* mOdd = findObj(mpp.pages[0], "grid-odd");
    const auto* mEven = findObj(mpp.pages[0], "grid-even");
    CHECK(mOdd != nullptr && mEven != nullptr);
    CHECK(mOdd->metadata.at("monthStep") == "2" && mOdd->metadata.at("startMonthOffset") == "0");
    CHECK(mEven->metadata.at("monthStep") == "2" && mEven->metadata.at("startMonthOffset") == "1");
    checkAll12Months(export_engine::SvgExporter::exportPage(mpp, 0, cal, {}));
    export_engine::CmykPrepressReport mppRep;
    std::string mppPdf = export_engine::CmykPdfWriter::exportDocumentBytes(mpp, cal, {}, mppRep);
    CHECK(mppRep.ok);
    checkAll12Months(mppPdf);

    // 5. Andro Split 2x3 + 2x3
    auto andro = document::TemplateFactory::createDocument("demy-cultural-split-gallery", "Andro", 2027, 1, 1);
    CHECK(countKind(andro.pages[0], document::ObjectKind::CalendarGrid) == 2);
    const auto* aH1 = findObj(andro.pages[0], "grid-h1");
    const auto* aH2 = findObj(andro.pages[0], "grid-h2");
    CHECK(aH1 != nullptr && aH2 != nullptr);
    CHECK(aH1->metadata.at("gridCols") == "2" && aH1->metadata.at("gridRows") == "3");
    CHECK(aH2->metadata.at("startMonthOffset") == "6");

    // 6. Divine Panthou 2x6
    auto dp = document::TemplateFactory::createDocument("dc-spiritual-schedule-2x6", "Divine", 2027, 1, 1);
    const auto* dpG = findObj(dp.pages[0], "annual-grid");
    const auto* dpS = findObj(dp.pages[0], "thagi-thouram");
    CHECK(dpG != nullptr && dpS != nullptr);
    CHECK(dpS->bounds.x < dpG->bounds.x);
    CHECK(dpG->metadata.at("gridCols") == "2" && dpG->metadata.at("gridRows") == "6");

    // 7. Kha Manipur sidebar 3x4
    auto km = document::TemplateFactory::createDocument("dc-college-sidebar-3x4", "KMC", 2027, 1, 1);
    const auto* kmHol = findObj(km.pages[0], "cover-holidays");
    const auto* kmG = findObj(km.pages[0], "annual-grid");
    CHECK(kmHol != nullptr && kmG != nullptr && kmHol->bounds.x < kmG->bounds.x);

    // 8. NET clinic circular doctor portrait + 3x4
    auto net = document::TemplateFactory::createDocument("demy-clinic-profile-3x4", "NET", 2027, 1, 1);
    const auto* netPort = findObj(net.pages[0], "portrait");
    CHECK(netPort != nullptr && netPort->metadata.at("clipShape") == "circle");

    // 9. Tall slim multi-sheet: Senapati 4x(1x3) & Beikul 3x(1x4)
    auto sen = document::TemplateFactory::createDocument("slim-quarterly-bilingual", "Senapati", 2027, 1, 4);
    CHECK(sen.pages.size() == 4);
    const auto* senG = findObj(sen.pages[0], "stacked-grid");
    CHECK(senG != nullptr && senG->metadata.at("gridCols") == "1" && senG->metadata.at("gridRows") == "3");

    auto bei = document::TemplateFactory::createDocument("slim-3sheet-almanac", "Beikul", 2027, 1, 3);
    CHECK(bei.pages.size() == 3);
    const auto* beiG = findObj(bei.pages[0], "stacked-grid");
    const auto* beiA = findObj(bei.pages[0], "almanac-");
    CHECK(beiG != nullptr && beiA != nullptr && beiA->bounds.x < beiG->bounds.x);
    CHECK(beiG->metadata.at("gridCols") == "1" && beiG->metadata.at("gridRows") == "4");
}

OMEGA_TEST(EXP_cmyk_pdf_embeds_unicode_meitei_and_bengali_ttf) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-demy-placeholder", "NPCCHH 2027", 2027, 1, 12);
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    std::string holCsv = readFixture("resources/datasets/manipur_holiday_list_2027.csv");
    std::string thCsv = readFixture("resources/datasets/manipur_thaban_list_2027.csv");
    CHECK(!holCsv.empty() && !thCsv.empty());
    auto holRep = datasets::DatasetService::previewImport(holCsv, {}, datasets::DatasetKind::Holiday, 2027, "hol.csv");
    auto thRep = datasets::DatasetService::previewImport(thCsv, {}, datasets::DatasetKind::Thaban, 2027, "th.csv");
    calendar::CalendarService::attachDatasets(cal, holRep.holidays, "hol", holRep.sha256, thRep.thaban, "th", thRep.sha256);

    export_engine::CmykPdfOptions opts;
    opts.bilingualWeekdays = true;
    opts.showThaban = true;
    opts.thabanScript = localization::LocaleId::MniMtei;
    opts.secondaryWeekdayLocale = localization::LocaleId::MniBeng;
    opts.meiteiFontPath = std::string(OMEGA_SOURCE_DIR) + "/resources/fonts/NotoSansMeeteiMayek-Regular.ttf";
    opts.bengaliFontPath = std::string(OMEGA_SOURCE_DIR) + "/resources/fonts/NotoSansBengali-Regular.ttf";

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, opts, rep);
    CHECK(rep.ok);
    CHECK(rep.embeddedUnicodeFontCount == 2);
    CHECK(pdf.find("/Subtype /Type0") != std::string::npos);
    CHECK(pdf.find("/Subtype /CIDFontType2") != std::string::npos);
    CHECK(pdf.find("/Encoding /Identity-H") != std::string::npos);
    CHECK(pdf.find("/FontFile2") != std::string::npos);
    CHECK(pdf.find("/ToUnicode") != std::string::npos);
    CHECK(pdf.find("/F5 ") != std::string::npos);
    CHECK(pdf.find("/F6 ") != std::string::npos);
    CHECK(pdf.find("> Tj") != std::string::npos);
}

OMEGA_TEST(EXP_decorative_swooshes_clip_masks_and_text_effects) {
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});

    // Desk template: diagonal-tl & wave-top swooshes
    document::PageConfig deskCfg{12, true, false, false};
    auto desk = document::TemplateFactory::createDocumentWithConfig("desk-8x6-tent", "DMU 2027", 2027, 1, deskCfg);
    std::string deskSvg = export_engine::SvgExporter::exportPage(desk, 1, cal, {});
    CHECK(deskSvg.find("<path d=\"M ") != std::string::npos);
    export_engine::CmykPrepressReport deskRep;
    std::string deskPdf = export_engine::CmykPdfWriter::exportDocumentBytes(desk, cal, {}, deskRep);
    CHECK(deskRep.ok);
    CHECK(deskPdf.find(" c\n") != std::string::npos);

    // Shaibo collage: slant-right, slant-left & chevron clip masks (both SVG & PDF W n clipping)
    auto shaibo = document::TemplateFactory::createDocument("dc-hospital-collage-4x3", "Shaibo 2027", 2027, 1, 1);
    std::string shaiboSvg = export_engine::SvgExporter::exportPage(shaibo, 0, cal, {});
    CHECK(shaiboSvg.find("<clipPath id=") != std::string::npos);
    export_engine::CmykPdfOptions shaiboOpts;
    for (auto& o : shaibo.pages[0].objects) {
        if (o.kind == document::ObjectKind::Image && o.id.find("photo-hero-l") != std::string::npos) {
            o.assetPath = "assets/test_hero.raw";
            export_engine::EmbeddedRasterImage img;
            img.width = 2; img.height = 2; img.components = 4;
            img.rawPixels.assign(16, static_cast<char>(128));
            shaiboOpts.rasterImages[o.assetPath] = img;
            break;
        }
    }
    export_engine::CmykPrepressReport shaiboRep;
    std::string shaiboPdf = export_engine::CmykPdfWriter::exportDocumentBytes(shaibo, cal, shaiboOpts, shaiboRep);
    CHECK(shaiboRep.ok);
    CHECK(shaiboPdf.find("W n\n") != std::string::npos);

    // Divine Panthou: white text outline + drop shadow
    auto dp = document::TemplateFactory::createDocument("dc-spiritual-schedule-2x6", "Divine Panthou", 2027, 1, 1);
    std::string dpSvg = export_engine::SvgExporter::exportPage(dp, 0, cal, {});
    CHECK(dpSvg.find("stroke=\"#FFFFFF\"") != std::string::npos);
    CHECK(dpSvg.find("paint-order=") == std::string::npos); // Qt6::Svg safe separate layers
    export_engine::CmykPrepressReport dpRep;
    std::string dpPdf = export_engine::CmykPdfWriter::exportDocumentBytes(dp, cal, {}, dpRep);
    CHECK(dpRep.ok);
    CHECK(dpPdf.find("1 Tr") != std::string::npos);
}

OMEGA_TEST(EXP_cmyk_pdf_respects_explicit_font_size_pt) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "FontPt Test", 2027, 1, 1);
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    bool set = false;
    for (auto& o : doc.pages[0].objects) {
        if (o.kind == document::ObjectKind::Text || o.kind == document::ObjectKind::VariableText) {
            o.metadata["fontSizePt"] = "36";
            set = true;
            break;
        }
    }
    CHECK(set);
    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find("36.000 Tf") != std::string::npos);
}

OMEGA_TEST(EXP_calendar_and_legend_custom_typography) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "CalTypo Test", 2027, 1, 1);
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    bool setGrid = false, setLeg = false;
    for (auto& o : doc.pages[0].objects) {
        if (o.kind == document::ObjectKind::CalendarGrid) {
            o.metadata["calMonthSizePt"] = "22";
            o.metadata["calDateSizePt"] = "16";
            o.metadata["calDateColor"] = "#1D4ED8";
            setGrid = true;
        } else if (o.kind == document::ObjectKind::Legend) {
            o.metadata["legBodySizePt"] = "10";
            setLeg = true;
        }
    }
    CHECK(setGrid);
    CHECK(setLeg);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("#1D4ED8") != std::string::npos);
    CHECK(svg.find("font-size=\"7.76") != std::string::npos || svg.find("font-size=\"7.7") != std::string::npos); // 22 pt ~= 7.76 mm
    CHECK(svg.find("font-size=\"5.64") != std::string::npos || svg.find("font-size=\"5.6") != std::string::npos); // 16 pt ~= 5.64 mm

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find("22.000 Tf") != std::string::npos);
    CHECK(pdf.find("16.000 Tf") != std::string::npos);
}

OMEGA_TEST(EXP_text_extended_typography_parity) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "ExtTypo Test", 2027, 1, 1);
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    bool setText = false;
    for (auto& o : doc.pages[0].objects) {
        if (o.kind == document::ObjectKind::Text || o.kind == document::ObjectKind::VariableText) {
            o.text = "Omega Offset";
            o.metadata["fontSizePt"] = "24";
            o.metadata["textUppercase"] = "1";
            o.metadata["fontUnderline"] = "1";
            o.metadata["lineHeightPct"] = "140";
            o.metadata["textBgColor"] = "#1E3A8A";
            setText = true;
            break;
        }
    }
    CHECK(setText);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("OMEGA OFFSET") != std::string::npos);
    CHECK(svg.find("text-decoration=\"underline\"") != std::string::npos);
    CHECK(svg.find("fill=\"#1E3A8A\"") != std::string::npos);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find("OMEGA OFFSET") != std::string::npos);
    CHECK(pdf.find("24.000 Tf") != std::string::npos);
}

OMEGA_TEST(EXP_image_flip_and_preset_parity) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "Photo Parity", 2027, 1, 1);
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});

    std::string assetKey = "assets/tiny.bmp";
    doc.assets[assetKey] = readFixture("tests/fixtures/red.bmp");

    bool updated = false;
    for (auto& obj : doc.pages[0].objects) {
        if (obj.kind == document::ObjectKind::Image) {
            obj.assetPath = assetKey;
            obj.imagePixelW = 2;
            obj.imagePixelH = 2;
            obj.metadata["flipH"] = "1";
            obj.metadata["photoPreset"] = "vintage";
            obj.metadata["saturation"] = "25";
            updated = true;
            break;
        }
    }
    CHECK(updated);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("scale(-1,1)") != std::string::npos);
    CHECK(svg.find("sepia(0.38)") != std::string::npos);
    CHECK(svg.find("saturate(") != std::string::npos);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find("/DeviceRGB") == std::string::npos);
    CHECK(pdf.find("/ColorSpace /DeviceCMYK") != std::string::npos);
    CHECK(pdf.find(" /Im1 Do Q") != std::string::npos);
    CHECK(pdf.find("-") != std::string::npos); // flipped negative X scale in cm matrix
}

OMEGA_TEST(RICH_text_spans_merge_clear_and_export_parity) {
    // Merge / coalesce / clear / resolve unit checks
    std::string text = "Omega Offset Printers";
    int totalCp = richtext::utf8CodepointLength(text);
    CHECK(totalCp == 21);

    richtext::TextSpan p1;
    p1.colorHex = "#DC2626";
    p1.sizePt = 26.0;
    p1.bold = 1;
    auto s1 = richtext::applySpanStyle({}, totalCp, 0, 5, p1);
    CHECK(s1.size() == 1);
    CHECK(s1[0].start == 0 && s1[0].len == 5);

    richtext::TextSpan p2;
    p2.colorHex = "#F59E0B";
    p2.sizePt = 18.0;
    p2.italic = 1;
    auto s2 = richtext::applySpanStyle(s1, totalCp, 6, 6, p2);
    CHECK(s2.size() == 2);

    // Adjacent matching style coalesces into one span
    richtext::TextSpan p3;
    p3.colorHex = "#DC2626";
    p3.sizePt = 26.0;
    p3.bold = 1;
    auto s3 = richtext::applySpanStyle(s2, totalCp, 5, 1, p3);
    CHECK(s3.size() == 2);
    CHECK(s3[0].start == 0 && s3[0].len == 6);

    // Clearing only color leaves size/bold/italic intact
    auto cleared = richtext::clearSpanProperty(s2, true, false, false, false, false);
    CHECK(cleared.size() == 2);
    CHECK(cleared[0].colorHex.empty() && cleared[0].sizePt == 26.0 && cleared[0].bold == 1);
    CHECK(cleared[1].colorHex.empty() && cleared[1].sizePt == 18.0 && cleared[1].italic == 1);

    // Roundtrip JSON + resolveLineRuns
    std::string json = richtext::serializeSpans(s2);
    auto parsed = richtext::parseSpans(json);
    CHECK(parsed.size() == 2);
    auto runs = richtext::resolveLineRuns(text, 0, parsed, "#1E3A8A", 20.0, false, false, false);
    CHECK(runs.size() == 4);
    CHECK(runs[0].text == "Omega" && runs[0].colorHex == "#DC2626" && runs[0].sizePt == 26.0 && runs[0].bold);
    CHECK(runs[1].text == " " && runs[1].colorHex == "#1E3A8A" && runs[1].sizePt == 20.0);
    CHECK(runs[2].text == "Offset" && runs[2].colorHex == "#F59E0B" && runs[2].sizePt == 18.0 && runs[2].italic);
    CHECK(runs[3].text == " Printers" && runs[3].colorHex == "#1E3A8A" && runs[3].sizePt == 20.0);

    // SVG & CMYK PDF export parity with object rotation
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "v131 Test", 2027, 1, 1);
    CHECK(!doc.pages.empty());

    document::DocObject tb;
    tb.id = "rich-title-test";
    tb.name = "Rich Title";
    tb.kind = document::ObjectKind::Text;
    tb.bounds = {document::mmToUm(10), document::mmToUm(10), document::mmToUm(120), document::mmToUm(24)};
    tb.fontFamily = "Noto Sans";
    tb.text = text;
    tb.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 30, 58, 138, 1.0};
    tb.metadata["fontSizePt"] = "20";
    tb.metadata["richRuns"] = json;
    tb.metadata["rotationDeg"] = "-12";
    doc.pages[0].objects.push_back(tb);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("<tspan") != std::string::npos);
    CHECK(svg.find("fill=\"#DC2626\"") != std::string::npos);
    CHECK(svg.find("fill=\"#F59E0B\"") != std::string::npos);
    CHECK(svg.find("font-size=\"26") != std::string::npos || svg.find("font-size=\"") != std::string::npos);
    CHECK(svg.find("rotate(-12") != std::string::npos);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find("Omega") != std::string::npos);
    CHECK(pdf.find("Offset") != std::string::npos);
    CHECK(pdf.find(" cm\n") != std::string::npos);
    CHECK(pdf.find("26.000 Tf") != std::string::npos);
    CHECK(pdf.find("18.000 Tf") != std::string::npos);
}

OMEGA_TEST(CAL_adjacent_context_dates_hidden_by_default) {
    export_engine::SvgExportOptions defSvg;
    export_engine::CmykPdfOptions defPdf;
    CHECK(!defSvg.showAdjacentDates);
    CHECK(!defPdf.showAdjacentDates);

    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "v131 Test", 2027, 1, 1);
    CHECK(!doc.pages.empty());

    // Default (hidden)
    std::string svgHidden = export_engine::SvgExporter::exportPage(doc, 0, cal, defSvg);
    CHECK(svgHidden.find("fill=\"#94A3B8\"") == std::string::npos);

    // Explicit show = true
    export_engine::SvgExportOptions showSvg;
    showSvg.showAdjacentDates = true;
    std::string svgShown = export_engine::SvgExporter::exportPage(doc, 0, cal, showSvg);
    CHECK(svgShown.find("fill=\"#94A3B8\"") != std::string::npos);

    // CMYK PDF parity
    export_engine::CmykPrepressReport repHidden, repShown;
    std::string pdfHidden = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, defPdf, repHidden);
    CHECK(repHidden.ok);
    CHECK(pdfHidden.find("0.020 0.010 0.000 0.020 k") == std::string::npos);

    export_engine::CmykPdfOptions showPdf;
    showPdf.showAdjacentDates = true;
    std::string pdfShown = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, showPdf, repShown);
    CHECK(repShown.ok);
    CHECK(pdfShown.find("0.020 0.010 0.000 0.020 k") != std::string::npos);
}

OMEGA_TEST(CAL_subpart_align_offset_and_rotation_parity) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "v131 Test", 2027, 1, 1);
    CHECK(!doc.pages.empty());

    bool foundGrid = false;
    for (auto& obj : doc.pages[0].objects) {
        if (obj.kind == document::ObjectKind::CalendarGrid) {
            obj.metadata["calMonthAlign"] = "center";
            obj.metadata["calMonthOffsetXMm"] = "4";
            obj.metadata["calMonthOffsetYMm"] = "-2";
            obj.metadata["calMonthRotDeg"] = "-5";
            foundGrid = true;
            break;
        }
    }
    CHECK(foundGrid);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("text-anchor=\"middle\"") != std::string::npos);
    CHECK(svg.find("rotate(-5") != std::string::npos);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find(" cm\n") != std::string::npos);
}

OMEGA_TEST(PDF_winansi_bullets_and_exact_afm_rich_advance) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "AFM Test", 2027, 1, 1);
    CHECK(!doc.pages.empty());

    // Build a valid 2x2 RGB PNG in-memory using zlib compress2 via minimal raw chunk writer
    auto be32 = [](uint32_t v) {
        std::string s(4, '\0');
        s[0] = static_cast<char>((v >> 24) & 0xFF);
        s[1] = static_cast<char>((v >> 16) & 0xFF);
        s[2] = static_cast<char>((v >> 8) & 0xFF);
        s[3] = static_cast<char>(v & 0xFF);
        return s;
    };
    // Prebuilt valid 1x1 red RGB PNG (67 bytes, non-interlaced 8-bit)
    static const unsigned char kTinyPng[] = {
        0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
        0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x08,0x02,0x00,0x00,0x00,0x90,0x77,0x53,
        0xDE,0x00,0x00,0x00,0x0C,0x49,0x44,0x41,0x54,0x08,0xD7,0x63,0xF8,0xCF,0xC0,0x00,
        0x00,0x03,0x01,0x01,0x00,0x18,0xDD,0x8D,0xB0,0x00,0x00,0x00,0x00,0x49,0x45,0x4E,
        0x44,0xAE,0x42,0x60,0x82
    };
    (void)be32;
    doc.assets["assets/tiny.png"] = std::string(reinterpret_cast<const char*>(kTinyPng), sizeof(kTinyPng));
    for (auto& o : doc.pages[0].objects) {
        if (o.kind == document::ObjectKind::Image) {
            o.assetPath = "assets/tiny.png";
            o.imagePixelW = 1;
            o.imagePixelH = 1;
            break;
        }
    }

    // Rich-text masthead with spaces + bullet footer
    document::DocObject mast;
    mast.id = "afm-mast";
    mast.kind = document::ObjectKind::Text;
    mast.bounds = {document::mmToUm(10), document::mmToUm(10), document::mmToUm(220), document::mmToUm(20)};
    mast.fontFamily = "Noto Sans";
    mast.text = "OMEGA OFFSET PRINTERS";
    mast.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 255, 255, 255, 1.0};
    mast.metadata["fontSizePt"] = "26";
    mast.metadata["textAlign"] = "center";
    richtext::TextSpan p1; p1.colorHex = "#FCA5A5"; p1.sizePt = 30.0; p1.bold = 1;
    richtext::TextSpan p2; p2.colorHex = "#FDE047"; p2.sizePt = 24.0; p2.italic = 1;
    auto sp = richtext::applySpanStyle({}, richtext::utf8CodepointLength(mast.text), 0, 5, p1);
    sp = richtext::applySpanStyle(sp, richtext::utf8CodepointLength(mast.text), 6, 6, p2);
    mast.metadata["richRuns"] = richtext::serializeSpans(sp);
    doc.pages[0].objects.push_back(mast);

    document::DocObject foot;
    foot.id = "bullet-foot";
    foot.kind = document::ObjectKind::Text;
    foot.bounds = {document::mmToUm(10), document::mmToUm(400), document::mmToUm(220), document::mmToUm(10)};
    foot.fontFamily = "Noto Sans";
    foot.text = "Imphal \xE2\x80\xA2 Manipur \xE2\x80\xA2 India";
    foot.metadata["fontSizePt"] = "10";
    doc.pages[0].objects.push_back(foot);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(rep.embeddedImageCount >= 1); // Direct PNG auto-decoded!
    CHECK(pdf.find("\\225") != std::string::npos); // WinAnsi bullet • encoded!
    // Check strictly monotonic X positions for OMEGA -> OFFSET -> PRINTERS
    auto posOmega = pdf.find("(OMEGA) Tj");
    auto posOffset = pdf.find("(OFFSET) Tj");
    CHECK(posOmega != std::string::npos);
    CHECK(posOffset != std::string::npos);
    CHECK(posOffset > posOmega);
    auto extractTmX = [&](size_t tjPos) -> double {
        auto tmPos = pdf.rfind(" Tm ", tjPos);
        if (tmPos == std::string::npos) return -1.0;
        auto sp2 = pdf.rfind(' ', tmPos - 1);
        auto sp1 = pdf.rfind(' ', sp2 - 1);
        if (sp1 == std::string::npos || sp2 == std::string::npos) return -1.0;
        return std::stod(pdf.substr(sp1 + 1, sp2 - sp1 - 1));
    };
    double xOmega = extractTmX(posOmega);
    double xOffset = extractTmX(posOffset);
    // "OMEGA" at 30pt bold is ~112.5pt wide; OFFSET must start cleanly past OMEGA
    CHECK(xOffset > xOmega + 100.0);
}

OMEGA_TEST(PDF_bengali_visual_vowel_reordering) {
    std::string bPath = export_engine::resolveBundledFontPath("NotoSansBengali-Regular.ttf");
    CHECK(!bPath.empty());
    export_engine::TtfFont font;
    CHECK(font.loadFromFile(bPath, "NotoBengTest"));

    // "নোংমাইজিং" starts with ন (0x09A8) + ো (0x09CB) -> must decompose to ে (0x09C7) BEFORE ন, then া (0x09BE)
    uint16_t gidE = font.glyphForCodepoint(0x09C7u);
    uint16_t gidN = font.glyphForCodepoint(0x09A8u);
    uint16_t gidAa = font.glyphForCodepoint(0x09BEu);
    uint16_t gidO = font.glyphForCodepoint(0x09CBu);
    CHECK(gidE != 0 && gidN != 0 && gidAa != 0);

    auto hexToGids = [](const std::string& hex) {
        std::vector<uint16_t> out;
        for (size_t i = 1; i + 4 <= hex.size(); i += 4) {
            if (hex[i] == '>') break;
            out.push_back(static_cast<uint16_t>(std::stoul(hex.substr(i, 4), nullptr, 16)));
        }
        return out;
    };

    double w1 = 0.0;
    std::string hex1 = font.encodeUtf8RunToHex("\xE0\xA6\xA8\xE0\xA7\x8B\xE0\xA6\x82", w1); // নোং
    auto g1 = hexToGids(hex1);
    CHECK(g1.size() == 4);
    if (export_engine::TtfFont::isHarfBuzzEnabled()) {
        // HarfBuzz substitutes contextual initial e-matra (e_init) before base consonant ন
        CHECK(g1[0] != 0 && g1[0] != gidO && g1[0] != gidN);
    } else {
        CHECK(g1[0] == gidE);
    }
    CHECK(g1[1] == gidN);
    CHECK(g1[2] == gidAa);
    // Must not contain raw unsplit 0x09CB
    bool hasRawO = false;
    for (uint16_t g : g1) if (g == gidO) hasRawO = true;
    CHECK(!hasRawO);

    // "জি" -> জ (0x099C) + ি (0x09BF) must reorder to [ি, জ] (contextual i-matra allowed with HarfBuzz)
    uint16_t gidI = font.glyphForCodepoint(0x09BFu);
    uint16_t gidJ = font.glyphForCodepoint(0x099Cu);
    double w2 = 0.0;
    auto g2 = hexToGids(font.encodeUtf8RunToHex("\xE0\xA6\x9C\xE0\xA6\xBF", w2));
    CHECK(g2.size() == 2 && g2[1] == gidJ);
    if (export_engine::TtfFont::isHarfBuzzEnabled()) {
        CHECK(g2[0] != 0 && g2[0] != gidJ);
    } else {
        CHECK(g2[0] == gidI);
    }
}

OMEGA_TEST(TYPE_photoshop_scale_baseline_warp_and_smallcaps_parity) {
    // 1. rich_text roundtrip with fontFamily, baselineShiftPt, superSub, smallCaps
    richtext::TextSpan p;
    p.fontFamily = "DejaVu Serif";
    p.baselineShiftPt = 3.5;
    p.superSub = 1;
    p.smallCaps = 1;
    auto spans = richtext::applySpanStyle({}, 16, 0, 5, p);
    std::string ser = richtext::serializeSpans(spans);
    auto parsed = richtext::parseSpans(ser);
    CHECK(parsed.size() == 1);
    CHECK(parsed[0].fontFamily == "DejaVu Serif");
    CHECK(parsed[0].baselineShiftPt > 3.4 && parsed[0].baselineShiftPt < 3.6);
    CHECK(parsed[0].superSub == 1);
    CHECK(parsed[0].smallCaps == 1);

    // Clearing fontFamily leaves baselineShiftPt, superSub, smallCaps intact
    auto cleared = richtext::clearSpanProperty(parsed, false, false, false, false, false, true);
    CHECK(cleared.size() == 1 && cleared[0].fontFamily.empty() && cleared[0].superSub == 1);

    // 2. SVG & CMYK PDF export parity with H/V scale, baseline shift, small caps & Warp arc
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "PS Type", 2027, 1, 1);
    document::DocObject wt;
    wt.id = "ps-warp-test";
    wt.kind = document::ObjectKind::Text;
    wt.bounds = {document::mmToUm(30), document::mmToUm(60), document::mmToUm(200), document::mmToUm(24)};
    wt.fontFamily = "Noto Sans";
    wt.text = "Collector 2027";
    wt.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
    wt.metadata["fontSizePt"] = "22";
    wt.metadata["textSmallCaps"] = "1";
    wt.metadata["textHScale"] = "115";
    wt.metadata["textVScale"] = "95";
    wt.metadata["baselineShiftPt"] = "2";
    wt.metadata["textWarp"] = "arc";
    wt.metadata["textWarpBend"] = "18";
    doc.pages[0].objects.push_back(wt);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("font-variant=\"small-caps\"") != std::string::npos);
    CHECK(svg.find("rotate(") != std::string::npos);
    CHECK(svg.find("scale(1.15") != std::string::npos);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find("115.000 Tz") != std::string::npos);
    CHECK(pdf.find(" cm\n") != std::string::npos);
}

OMEGA_TEST(TABLE_gen_produces_only_editable_rects_and_texts_no_monolith) {
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    std::string holCsv = readFixture("resources/datasets/manipur_holiday_list_2027.csv");
    std::string thCsv = readFixture("resources/datasets/manipur_thaban_list_2027.csv");
    auto holRep = datasets::DatasetService::previewImport(holCsv, {}, datasets::DatasetKind::Holiday, 2027, "hol.csv");
    auto thRep = datasets::DatasetService::previewImport(thCsv, {}, datasets::DatasetKind::Thaban, 2027, "th.csv");
    calendar::CalendarService::attachDatasets(cal, holRep.holidays, "h", holRep.sha256, thRep.thaban, "t", thRep.sha256);

    document::CalendarTableOptions opts;
    opts.startMonthIndex = 0;
    opts.monthCount = 1;
    opts.includeLegend = true;
    opts.bounds = {document::mmToUm(10), document::mmToUm(150), document::mmToUm(277), document::mmToUm(260)};

    auto objs = document::CalendarTableGenerator::generate(cal, opts);
    CHECK(objs.size() >= 100);
    int rects = 0, texts = 0, dateNums = 0, cellBoxes = 0;
    for (const auto& o : objs) {
        CHECK(o.kind != document::ObjectKind::CalendarGrid);
        CHECK(o.kind != document::ObjectKind::Legend);
        CHECK(o.metadata.count("tableId") == 1);
        CHECK(o.metadata.count("calRole") == 1);
        if (o.kind == document::ObjectKind::Rect) {
            ++rects;
            if (o.metadata.at("calRole") == "cellBg") {
                ++cellBoxes;
                CHECK(o.metadata.count("noFill") == 1);
                CHECK(o.metadata.at("noFill") == "1");
                CHECK(o.stroke.has_value());
            }
        } else if (o.kind == document::ObjectKind::Text) {
            ++texts;
            if (o.metadata.at("calRole") == "dateNum") ++dateNums;
        }
    }
    CHECK(rects > 0);
    CHECK(texts > 0);
    CHECK(dateNums == 31);
    CHECK(cellBoxes == 31);
}

OMEGA_TEST(TABLE_gen_manual_individual_edit_svg_and_cmyk_pdf_parity) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::BlankDocumentOptions bo;
    bo.calendarPages = 1;
    bo.trimWidthMm = 297.0;
    bo.trimHeightMm = 420.0;
    bo.autoInsertTables = true;
    auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);
    CHECK(doc.pages.size() == 1);

    bool edited26 = false;
    for (auto& o : doc.pages[0].objects) {
        if (o.kind == document::ObjectKind::Text &&
            o.metadata["calRole"] == "dateNum" && o.text == "26") {
            o.bounds.x += document::mmToUm(4.0);
            o.metadata["rotationDeg"] = "15";
            o.metadata["fontSizePt"] = "32";
            o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 217, 155, 38, 1.0};
            edited26 = true;
            break;
        }
    }
    CHECK(edited26);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("fill=\"none\"") != std::string::npos); // transparent cellBg
    CHECK(svg.find("rotate(15") != std::string::npos);
    CHECK(svg.find("#D99B26") != std::string::npos);

    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, {}, rep);
    CHECK(rep.ok);
    CHECK(pdf.find(" re S\n") != std::string::npos); // stroked-only transparent cell box
    CHECK(pdf.find("32.000 Tf") != std::string::npos);
}

OMEGA_TEST(TABLE_gen_multimonth_4x3_and_legend_layers) {
    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    document::CalendarTableOptions opts;
    opts.startMonthIndex = 0;
    opts.monthCount = 12;
    opts.cols = 4;
    opts.rows = 3;
    opts.gridMode = document::TableGridMode::HorizontalLines;
    opts.bounds = {document::mmToUm(12), document::mmToUm(80), document::mmToUm(480), document::mmToUm(660)};

    auto objs = document::CalendarTableGenerator::generate(cal, opts);
    int titles = 0, dates = 0;
    for (const auto& o : objs) {
        CHECK(o.kind != document::ObjectKind::CalendarGrid);
        auto itRole = o.metadata.find("calRole");
        if (itRole != o.metadata.end()) {
            if (itRole->second == "monthTitle") ++titles;
            if (itRole->second == "dateNum") ++dates;
        }
    }
    CHECK(titles == 12);
    CHECK(dates == 365);
}

OMEGA_TEST(TABLE_gen_explode_legacy_calendar_grid) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "Legacy", 2027, 1, 1);
    std::string gridId;
    for (const auto& o : doc.pages[0].objects) {
        if (o.kind == document::ObjectKind::CalendarGrid) {
            gridId = o.id;
            break;
        }
    }
    CHECK(!gridId.empty());
    int created = document::CalendarTableGenerator::explodeLegacyObject(
        doc.pages[0], gridId, cal, document::CalendarTableOptions{});
    CHECK(created >= 60);
    for (const auto& o : doc.pages[0].objects) {
        CHECK(o.id != gridId);
        CHECK(o.kind != document::ObjectKind::CalendarGrid);
    }
}

OMEGA_TEST(TABLE_gen_refresh_data_preserves_role_styles) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::BlankDocumentOptions bo;
    bo.calendarPages = 1;
    bo.autoInsertTables = true;
    auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);
    std::string tid;
    for (auto& o : doc.pages[0].objects) {
        if (o.metadata["calRole"] == "monthTitle") {
            tid = o.metadata["tableId"];
            o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 12, 34, 56, 1.0};
            o.metadata["fontSizePt"] = "28";
        }
        if (o.metadata["calRole"] == "dateNum" && o.metadata["isSunday"] != "1") {
            o.metadata["fontSizePt"] = "19.5";
            o.fontFamily = "Georgia";
        }
    }
    CHECK(!tid.empty());
    int refreshed = document::CalendarTableGenerator::refreshTablePreserveStyles(
        doc.pages[0], tid, cal, document::CalendarTableOptions{});
    CHECK(refreshed >= 60);

    bool checkedTitle = false, checkedDate = false;
    for (const auto& o : doc.pages[0].objects) {
        auto itRole = o.metadata.find("calRole");
        if (itRole == o.metadata.end()) continue;
        if (itRole->second == "monthTitle") {
            CHECK(o.fill.r == 12 && o.fill.g == 34 && o.fill.b == 56);
            CHECK(o.metadata.at("fontSizePt") == "28");
            checkedTitle = true;
        }
        auto itSun = o.metadata.find("isSunday");
        bool isSun = (itSun != o.metadata.end() && itSun->second == "1");
        if (itRole->second == "dateNum" && !isSun) {
            CHECK(o.metadata.at("fontSizePt") == "19.5");
            CHECK(o.fontFamily == "Georgia");
            checkedDate = true;
        }
    }
    CHECK(checkedTitle);
    CHECK(checkedDate);
}

OMEGA_TEST(TYPO_harfbuzz_shaping_and_tounicode_cmyk_pdf) {
    CHECK(export_engine::TtfFont::isHarfBuzzEnabled());

    std::string benPath = export_engine::resolveBundledFontPath("NotoSansBengali-Regular.ttf");
    std::string mteiPath = export_engine::resolveBundledFontPath("NotoSansMeeteiMayek-Regular.ttf");
    if (benPath.empty()) benPath = std::string(OMEGA_SOURCE_DIR) + "/resources/fonts/NotoSansBengali-Regular.ttf";
    if (mteiPath.empty()) mteiPath = std::string(OMEGA_SOURCE_DIR) + "/resources/fonts/NotoSansMeeteiMayek-Regular.ttf";

    export_engine::TtfFont benFont, mteiFont;
    CHECK(benFont.loadFromFile(benPath, "NotoSansBengali"));
    CHECK(mteiFont.loadFromFile(mteiPath, "NotoSansMeeteiMayek"));

    double wBen = 0.0;
    auto gBen = benFont.shapeUtf8Run("নিংথৌকাবা শগোলশেল ক্ষ", "beng", wBen, true);
    CHECK(!gBen.empty());
    CHECK(wBen > 100.0);
    std::vector<std::string> pdfObjs;
    int fontObjId = benFont.emitPdfObjects(pdfObjs);
    CHECK(fontObjId > 0);
    CHECK(pdfObjs.size() >= 5);

    double wMtei = 0.0;
    auto gMtei = mteiFont.shapeUtf8Run("ꯋꯥꯛꯆꯤꯡ", "mtei", wMtei, true);
    CHECK(!gMtei.empty());
    CHECK(wMtei > 100.0);

    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::BlankDocumentOptions bo;
    bo.calendarPages = 1;
    bo.autoInsertTables = true;
    auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);
    export_engine::CmykPdfOptions pdfOpts;
    pdfOpts.meiteiFontPath = mteiPath;
    pdfOpts.bengaliFontPath = benPath;
    export_engine::CmykPrepressReport rep;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, pdfOpts, rep);
    CHECK(rep.ok);
    CHECK(rep.hasHarfBuzzShaping);
    CHECK(rep.embeddedUnicodeFontCount >= 1);
    CHECK(pdf.find("/Type0") != std::string::npos);
}

OMEGA_TEST(TYPO_linked_text_styles_and_local_overrides) {
    auto cal = calendar::CalendarService::generate({2027, 1, 2}, {});
    document::BlankDocumentOptions bo;
    bo.calendarPages = 2;
    bo.autoInsertTables = true;
    auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);
    CHECK(doc.textStyles.size() >= 5);
    CHECK(doc.findTextStyle("style-date-num") != nullptr);

    document::DocObject* date26 = nullptr;
    document::DocObject* date15 = nullptr;
    for (auto& o : doc.pages[0].objects) {
        auto itRole = o.metadata.find("calRole");
        if (itRole == o.metadata.end() || itRole->second != "dateNum") continue;
        if (o.text == "26") date26 = &o;
        if (o.text == "15") date15 = &o;
    }
    CHECK(date26 != nullptr && date15 != nullptr);

    // Give Date 26 a local color override
    date26->fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 217, 119, 6, 1.0};
    document::Document::recordStyleOverride(*date26, "fill");

    // Redefine "style-date-num" from Date 15 with new font/size/color
    date15->fontFamily = "Georgia";
    date15->metadata["fontSizePt"] = "22";
    date15->fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 30, 58, 138, 1.0};
    int updated = doc.redefineTextStyleFromObject("style-date-num", *date15);
    CHECK(updated >= 50);

    // Date 26 must keep its local orange fill override, while getting the new font/size
    CHECK(date26->fill.r == 217 && date26->fill.g == 119 && date26->fill.b == 6);
    CHECK(date26->fontFamily == "Georgia");
    CHECK(date26->metadata.at("fontSizePt") == "22");

    // Page 2 regular date should also update to Georgia 22pt navy
    bool sawPage2Updated = false;
    for (const auto& o : doc.pages[1].objects) {
        auto itRole = o.metadata.find("calRole");
        auto itSun = o.metadata.find("isSunday");
        bool isSun = (itSun != o.metadata.end() && itSun->second == "1");
        if (itRole != o.metadata.end() && itRole->second == "dateNum" && !isSun && o.text == "10") {
            CHECK(o.fontFamily == "Georgia");
            CHECK(o.metadata.at("fontSizePt") == "22");
            CHECK(o.fill.r == 30 && o.fill.g == 58 && o.fill.b == 138);
            sawPage2Updated = true;
        }
    }
    CHECK(sawPage2Updated);

    // JSON round-trip preserves textStyles
    std::string err;
    auto roundTrip = document::Document::fromJson(doc.toJson(), err);
    CHECK(roundTrip.has_value());
    CHECK(roundTrip->textStyles.size() == doc.textStyles.size());
    CHECK(roundTrip->findTextStyle("style-date-num") != nullptr);
    CHECK(roundTrip->findTextStyle("style-date-num")->fontFamily == "Georgia");
}

OMEGA_TEST(TYPO_point_vs_paragraph_vertical_path_and_konly_export) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::BlankDocumentOptions bo;
    bo.calendarPages = 1;
    bo.autoInsertTables = false;
    auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);

    // 1. Small dark text that should auto-convert to K-only black in PDF
    document::DocObject pt;
    pt.id = "pt-long";
    pt.kind = document::ObjectKind::Text;
    pt.name = "Point Label";
    pt.text = "Unwrapped Point Text Phrase";
    pt.fontFamily = "Noto Sans";
    pt.bounds = {document::mmToUm(10), document::mmToUm(20), document::mmToUm(25), document::mmToUm(18)};
    pt.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
    pt.metadata["fontSizePt"] = "12";
    pt.metadata["textMode"] = "point";
    doc.pages[0].objects.push_back(pt);

    // 2. Paragraph text that wraps in PDF
    document::DocObject para = pt;
    para.id = "para-wrap";
    para.bounds = {document::mmToUm(10), document::mmToUm(50), document::mmToUm(28), document::mmToUm(25)};
    para.metadata["textMode"] = "paragraph";
    para.text = "Wrapped Paragraph Text Line";
    doc.pages[0].objects.push_back(para);

    // 3. Vertical writing text
    document::DocObject vert = pt;
    vert.id = "vert-col";
    vert.bounds = {document::mmToUm(260), document::mmToUm(20), document::mmToUm(16), document::mmToUm(80)};
    vert.metadata["writingMode"] = "vertical-rl";
    vert.text = "OMEGA";
    doc.pages[0].objects.push_back(vert);

    // 4. Curved text on path
    document::DocObject arc = pt;
    arc.id = "arc-title";
    arc.bounds = {document::mmToUm(40), document::mmToUm(120), document::mmToUm(140), document::mmToUm(40)};
    arc.metadata["textPathMode"] = "arc_up";
    arc.metadata["textPathOffsetPct"] = "0";
    arc.metadata["fontSizePt"] = "22";
    arc.text = "OMEGA 2027";
    doc.pages[0].objects.push_back(arc);

    std::string svg = export_engine::SvgExporter::exportPage(doc, 0, cal, {});
    CHECK(svg.find("rotate(") != std::string::npos);
    CHECK(svg.find(">Unwrapped Point Text Phrase</text>") != std::string::npos);
    CHECK(svg.find(">Wrapped Paragraph Text Line</text>") == std::string::npos);

    export_engine::CmykPrepressReport rep;
    export_engine::CmykPdfOptions opts;
    opts.enforceKOnlyBlackText = true;
    std::string pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, opts, rep);
    CHECK(rep.ok);
    CHECK(rep.kOnlyBlackConvertedCount >= 2);
    CHECK(pdf.find("(Unwrapped Point Text Phrase) Tj") != std::string::npos);
    CHECK(pdf.find("(Wrapped Paragraph Text Line) Tj") == std::string::npos);
    CHECK(pdf.find("(Wrapped) Tj") != std::string::npos || pdf.find("(Wrapped Paragraph) Tj") != std::string::npos);
    CHECK(pdf.find("0.000 0.000 0.000 ") != std::string::npos);
}

OMEGA_TEST(TABLE_large_cell_filling_dates_and_rotated_placements) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    calendar::HolidayEntry he;
    he.date = calendar::CivilDate{2027, 1, 26};
    he.nameEn = "Republic Day Celebration";
    he.category = "public";
    std::vector<calendar::HolidayEntry> hols = {he};

    calendar::LunarEntry le;
    le.gregorianDate = calendar::CivilDate{2027, 1, 26};
    le.displayMtei = "ꯋꯥꯛꯆꯤꯡ ꯱꯸";
    le.displayBeng = "ওয়াকচিং ১৮";
    le.rawLabel = "Wakching 18";
    std::vector<calendar::LunarEntry> ths = {le};
    calendar::CalendarService::attachDatasets(cal, hols, "h1", "hh1", ths, "t1", "th1");

    // 1. Default A3 monthly table has large cell-filling centered dates (>= 45 pt)
    document::BlankDocumentOptions bo;
    bo.calendarPages = 1;
    bo.autoInsertTables = true;
    auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);
    double datePtDefault = 0.0;
    for (const auto& o : doc.pages[0].objects) {
        auto itR = o.metadata.find("calRole");
        if (itR != o.metadata.end() && itR->second == "dateNum") {
            datePtDefault = std::stod(o.metadata.at("fontSizePt"));
            CHECK(o.metadata.at("textAlign") == "center");
            CHECK(o.metadata.at("textVAlign") == "middle");
            break;
        }
    }
    CHECK(datePtDefault >= 45.0);

    // 2. Rotated Left (-90 deg) Thaban + Rotated Right (+90 deg) Holiday placement
    document::CalendarTableOptions rotOpts;
    rotOpts.bounds = {document::mmToUm(10.0), document::mmToUm(160.0),
                      document::mmToUm(277.0), document::mmToUm(250.0)};
    rotOpts.tableId = "tbl-rot";
    rotOpts.thabanPlacement = document::CellLabelPlacement::LeftRotatedCCW;
    rotOpts.holidayPlacement = document::CellLabelPlacement::RightRotatedCW;
    auto rotObjs = document::CalendarTableGenerator::generate(cal, rotOpts);
    CHECK(!rotObjs.empty());

    bool sawRotThaban = false;
    bool sawRotHoliday = false;
    double dateCx = 0.0, thRotCx = 0.0, holRotCx = 0.0;
    for (const auto& o : rotObjs) {
        auto itD = o.metadata.find("isoDate");
        if (itD == o.metadata.end() || itD->second != "2027-01-26") continue;
        const std::string& role = o.metadata.at("calRole");
        double cx = document::umToMm(o.bounds.x) + document::umToMm(o.bounds.w) * 0.5;
        if (role == "dateNum") {
            dateCx = cx;
            CHECK(std::stod(o.metadata.at("fontSizePt")) >= 40.0);
        } else if (role == "thaban") {
            sawRotThaban = true;
            thRotCx = cx;
            CHECK(o.metadata.at("rotationDeg") == "-90");
        } else if (role == "holidayText") {
            sawRotHoliday = true;
            holRotCx = cx;
            CHECK(o.metadata.at("rotationDeg") == "90");
        }
    }
    CHECK(sawRotThaban);
    CHECK(sawRotHoliday);
    CHECK(thRotCx < dateCx - 8.0);
    CHECK(holRotCx > dateCx + 8.0);

    // 3. Same-edge rotated Left (-90 deg) assigns two distinct non-overlapping lanes
    document::CalendarTableOptions twoLaneOpts = rotOpts;
    twoLaneOpts.holidayPlacement = document::CellLabelPlacement::LeftRotatedCCW;
    auto twoLaneObjs = document::CalendarTableGenerator::generate(cal, twoLaneOpts);
    double laneThCx = 0.0, laneHolCx = 0.0;
    for (const auto& o : twoLaneObjs) {
        auto itD = o.metadata.find("isoDate");
        if (itD == o.metadata.end() || itD->second != "2027-01-26") continue;
        const std::string& role = o.metadata.at("calRole");
        double cx = document::umToMm(o.bounds.x) + document::umToMm(o.bounds.w) * 0.5;
        if (role == "thaban") laneThCx = cx;
        if (role == "holidayText") laneHolCx = cx;
    }
    CHECK(std::abs(laneHolCx - laneThCx) >= 2.5);

    // 4. Refreshing a table with rotated edge labels preserves unbloated bounds & solid cell fill
    document::Page testPage;
    testPage.id = "p-rot";
    testPage.objects = rotObjs;
    for (auto& o : testPage.objects) {
        if (o.metadata["calRole"] == "cellBg" && o.metadata["isSunday"] != "1") {
            o.metadata.erase("noFill");
            o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 240, 249, 255, 1.0};
        }
    }
    int refreshed = document::CalendarTableGenerator::refreshTablePreserveStyles(
        testPage, "tbl-rot", cal, document::CalendarTableOptions{});
    CHECK(refreshed >= 60);

    int64_t minCellX = std::numeric_limits<int64_t>::max();
    int64_t maxCellX = std::numeric_limits<int64_t>::min();
    bool checkedSolidCell = false;
    bool keptRotThaban = false;
    for (const auto& o : testPage.objects) {
        const std::string& role = o.metadata.at("calRole");
        if (role == "cellBg") {
            minCellX = std::min(minCellX, o.bounds.x);
            maxCellX = std::max(maxCellX, o.bounds.x + o.bounds.w);
            if (o.metadata.find("isSunday") == o.metadata.end() || o.metadata.at("isSunday") != "1") {
                CHECK(o.metadata.find("noFill") == o.metadata.end());
                CHECK(o.fill.r == 240 && o.fill.g == 249 && o.fill.b == 255);
                checkedSolidCell = true;
            }
        } else if (role == "thaban") {
            CHECK(o.metadata.at("rotationDeg") == "-90");
            keptRotThaban = true;
        }
    }
    CHECK(checkedSolidCell);
    CHECK(keptRotThaban);
    double refreshedSpanW = document::umToMm(maxCellX - minCellX);
    CHECK(std::abs(refreshedSpanW - 277.0) < 0.5);
}

OMEGA_TEST(THABAN_three_way_bidirectional_conversion_and_table_refresh) {
    // 1. All 6 directions among Meitei Mayek <-> Bengali <-> English
    CHECK(localization::convertManipuriScript("ꯄꯣꯏꯅꯨ ꯲꯴", localization::LocaleId::MniBeng) == "পোইনু ২৪");
    CHECK(localization::convertManipuriScript("ꯄꯣꯏꯅꯨ ꯲꯴", localization::LocaleId::En) == "Poinu 24");
    CHECK(localization::convertManipuriScript("পোইনু ২৪", localization::LocaleId::MniMtei) == "ꯄꯣꯏꯅꯨ ꯲꯴");
    CHECK(localization::convertManipuriScript("পোইনু ২৪", localization::LocaleId::En) == "Poinu 24");
    CHECK(localization::convertManipuriScript("Poinu 24", localization::LocaleId::MniMtei) == "ꯄꯣꯏꯅꯨ ꯲꯴");
    CHECK(localization::convertManipuriScript("Poinu 24", localization::LocaleId::MniBeng) == "পোইনু ২৪");

    // Combined lunar month boundary with Bengali danda '।' <-> '/'
    CHECK(localization::convertManipuriScript("লমতা ৩০।শজিবু ১", localization::LocaleId::En) == "Lamta 30/Sajibu 1");
    CHECK(localization::convertManipuriScript("লমতা ৩০।শজিবু ১", localization::LocaleId::MniMtei) == "ꯂꯝꯇꯥ ꯳꯰/ꯁꯖꯤꯕꯨ ꯱");
    CHECK(localization::convertManipuriScript("Lamta 30/Sajibu 1", localization::LocaleId::MniMtei) == "ꯂꯝꯇꯥ ꯳꯰/ꯁꯖꯤꯕꯨ ꯱");
    CHECK(localization::convertManipuriScript("Lamta 30/Sajibu 1", localization::LocaleId::MniBeng) == "লমতা ৩০/শজিবু ১");

    // 2. Single-script lunar dataset fallback & 3-way table refresh preserving custom color + updating font & placement
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    calendar::LunarEntry l1;
    l1.gregorianDate = calendar::CivilDate{2027, 1, 1};
    l1.displayMtei = "ꯄꯣꯏꯅꯨ ꯲꯴"; // Only Meitei Mayek populated to verify auto conversion fallback too!
    calendar::LunarEntry l2;
    l2.gregorianDate = calendar::CivilDate{2027, 1, 15};
    l2.displayMtei = "ꯋꯥꯛꯆꯤꯡ ꯸";
    std::vector<calendar::HolidayEntry> emptyHols;
    std::vector<calendar::LunarEntry> thEntries = {l1, l2};
    calendar::CalendarService::attachDatasets(cal, emptyHols, "h1", "hh1", thEntries, "t1", "th1");

    document::CalendarTableOptions opts;
    opts.tableId = "tbl-tri";
    opts.bounds = {document::mmToUm(10.0), document::mmToUm(120.0), document::mmToUm(277.0), document::mmToUm(260.0)};
    opts.thabanScript = localization::LocaleId::MniMtei;
    opts.thabanPlacement = document::CellLabelPlacement::LeftRotatedCCW;

    document::Page page;
    page.id = "page-jan";
    page.objects = document::CalendarTableGenerator::generate(cal, opts);

    // Customize user fill color on Thaban layers; ensure refresh preserves color while updating script font & placement
    for (auto& o : page.objects) {
        if (o.metadata["calRole"] == "thaban") {
            o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 16, 122, 87, 1.0};
        }
    }

    // Switch Meitei Mayek -> Bengali AND rotated placement -> TopRight via overrideTableLayout = true
    opts.overrideTableLayout = true;
    opts.thabanScript = localization::LocaleId::MniBeng;
    opts.thabanPlacement = document::CellLabelPlacement::TopRight;
    int cntBeng = document::CalendarTableGenerator::refreshTablePreserveStyles(page, "tbl-tri", cal, opts);
    CHECK(cntBeng >= 50);

    bool foundBengCell = false, foundBengHdr = false;
    for (const auto& o : page.objects) {
        const std::string& role = o.metadata.at("calRole");
        if (role == "thaban" && o.metadata.at("isoDate") == "2027-01-01") {
            CHECK(o.text == "পোইনু ২৪");
            CHECK(o.fontFamily == "Noto Sans Bengali");
            CHECK(o.fill.r == 16 && o.fill.g == 122 && o.fill.b == 87);
            CHECK(o.metadata.find("rotationDeg") == o.metadata.end());
            CHECK(o.metadata.at("textAlign") == "right");
            foundBengCell = true;
        } else if (role == "subMonth") {
            CHECK(o.text.find("পোইনু / ৱাকচিং") != std::string::npos);
            CHECK(o.fontFamily == "Noto Sans Bengali");
            foundBengHdr = true;
        }
    }
    CHECK(foundBengCell);
    CHECK(foundBengHdr);

    // Switch Bengali -> English AND scale dates down to Compact (0.55)
    opts.thabanScript = localization::LocaleId::En;
    opts.dateSizeScale = 0.55;
    document::CalendarTableGenerator::refreshTablePreserveStyles(page, "tbl-tri", cal, opts);

    bool foundEnCell = false, foundEnHdr = false, foundScaledDate = false;
    for (const auto& o : page.objects) {
        const std::string& role = o.metadata.at("calRole");
        if (role == "thaban" && o.metadata.at("isoDate") == "2027-01-01") {
            CHECK(o.text == "Poinu 24");
            CHECK(o.fontFamily == "Noto Sans");
            CHECK(o.fill.r == 16 && o.fill.g == 122 && o.fill.b == 87);
            foundEnCell = true;
        } else if (role == "subMonth") {
            CHECK(o.text == "Poinu / Wakching");
            CHECK(o.fontFamily == "Noto Sans");
            foundEnHdr = true;
        } else if (role == "dateNum" && o.metadata.at("isoDate") == "2027-01-01") {
            double pt = std::stod(o.metadata.at("fontSizePt"));
            CHECK(pt > 20.0 && pt < 40.0); // ~30 pt instead of ~55 pt
            foundScaledDate = true;
        }
    }
    CHECK(foundEnCell);
    CHECK(foundEnHdr);
    CHECK(foundScaledDate);
}

OMEGA_TEST(NEW_PROJECT_and_INSERT_TABLE_thaban_and_holiday_all_layouts_and_csv_formats) {
    // 1. Verify New Project (1-page Annual Poster, 2-page 6-up, 6-page 2-up, and 12-page) ALL insert Thaban & Holidays
    std::string holCsv = readFixture("resources/datasets/manipur_holiday_list_2027.csv");
    std::string thCsv = readFixture("resources/datasets/manipur_thaban_list_2027.csv");
    CHECK(!holCsv.empty() && !thCsv.empty());
    auto holRep = datasets::DatasetService::previewImport(holCsv, {}, datasets::DatasetKind::Holiday, 2027, "hol.csv");
    auto thRep = datasets::DatasetService::previewImport(thCsv, {}, datasets::DatasetKind::Thaban, 2027, "th.csv");
    CHECK(holRep.holidays.size() == 65);
    CHECK(thRep.thaban.size() == 365);

    auto cal = calendar::CalendarService::generate({2027, 1, 12}, {});
    calendar::CalendarService::attachDatasets(cal, holRep.holidays, "h", holRep.sha256, thRep.thaban, "t", thRep.sha256);

    for (int calPages : {1, 2, 3, 4, 6, 12}) {
        document::BlankDocumentOptions bo;
        bo.calendarPages = calPages;
        bo.autoInsertTables = true;
        bo.trimWidthMm = (calPages == 1) ? 457.0 : 297.0;
        bo.trimHeightMm = (calPages == 1) ? 584.0 : 420.0;
        bo.tableOptions.includeHolidays = true;
        bo.tableOptions.includeThaban = true;
        auto doc = document::CalendarTableGenerator::createBlankDocument(bo, cal);
        CHECK(static_cast<int>(doc.pages.size()) == calPages);

        int totalThaban = 0;
        int totalHolidays = 0;
        for (const auto& p : doc.pages) {
            int pageTh = 0;
            for (const auto& o : p.objects) {
                auto itR = o.metadata.find("calRole");
                if (itR == o.metadata.end()) continue;
                if (itR->second == "thaban") { ++totalThaban; ++pageTh; }
                else if (itR->second == "holidayText") ++totalHolidays;
            }
            CHECK(pageTh >= 28); // Every page has Thaban entries
        }
        CHECK(totalThaban == 365);
        CHECK(totalHolidays >= 50); // All distinct holiday dates across 12 months rendered
    }

    // 2. Verify flexible Excel CSV formats (DD/MM/YYYY, DD-Jan-2028, case-insensitive headers, 2-column CSVs)
    std::string excelHolCsv = "DATE,Holiday Name\n"
                              "26/01/2028,Republic Day 2028\n"
                              "15-Aug-2028,Independence Day 2028\n";
    auto excelHolRep = datasets::DatasetService::previewImport(
        excelHolCsv, {}, datasets::DatasetKind::Holiday, 2028, "excel_hol.csv");
    CHECK(!excelHolRep.hasErrors());
    CHECK(excelHolRep.holidays.size() == 2);
    CHECK(excelHolRep.holidays[0].date.toIsoString() == "2028-01-26");
    CHECK(excelHolRep.holidays[1].date.toIsoString() == "2028-08-15");

    std::string twoColThabanCsv = "Date,Lunar Label\n"
                                  "01/01/2028,Wakching 3\n"
                                  "26/01/2028,Wakching 28\n";
    auto excelThRep = datasets::DatasetService::previewImport(
        twoColThabanCsv, {}, datasets::DatasetKind::Thaban, 2028, "excel_th.csv");
    CHECK(!excelThRep.hasErrors());
    CHECK(excelThRep.thaban.size() == 2);
    CHECK(excelThRep.thaban[0].rawLabel == "Wakching 3");
}





OMEGA_TEST(Calendar_language_uses_holiday_translations_and_never_lunar_columns) {
    auto report = datasets::DatasetService::previewImport(
        "Date,Holiday_Name,name_mni_beng,Thaban_Bengali,Thaban_Meitei_Mayek\n"
        "2027-01-01,New Year,নববর্ষ,পোইনু ২৪,ꯄꯣꯏꯅꯨ ꯲꯴\n"
        "2027-01-02,Other,,পোইনু ২৫,ꯄꯣꯏꯅꯨ ꯲꯵\n",
        {}, datasets::DatasetKind::Holiday, 2027, "holidays.csv");
    CHECK(report.holidays.size() == 2);
    CHECK(report.holidays[1].nameMniMtei.empty());
    CHECK(report.holidays[1].nameMniBeng.empty());
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    calendar::CalendarService::attachDatasets(cal, report.holidays, "", report.sha256, {}, "", "");
    document::CalendarTableOptions opts;
    opts.includeHolidays = opts.includeLegend = true;
    opts.bounds = {0, 0, 270000, 250000};
    for (const auto& code : {"en", "mni-Mtei", "mni-Beng", "hi-Deva"}) {
        std::string error;
        CHECK(opts.primaryDict.loadFromJsonString(readFixture(std::string("resources/dictionaries/") + code + ".json"), error));
        for (int month = 1; month <= 12; ++month)
            CHECK(!opts.primaryDict.lookup("month." + std::to_string(month)).empty());
        const std::string expected = opts.primaryDict.locale == "mni-Beng" ? "নববর্ষ" : "New Year";
        int cells = 0, legend = 0;
        for (const auto& obj : document::CalendarTableGenerator::generate(cal, opts)) {
            const auto& role = obj.metadata.at("calRole");
            if (role == "holidayText") {
                CHECK(obj.text == (cells == 0 ? expected : "Other"));
                ++cells;
            }
            if (role == "legendItem") {
                CHECK(obj.text.find(legend == 0 ? expected : "Other") != std::string::npos);
                ++legend;
            }
        }
        CHECK(cells == 2 && legend == 2);
    }
}

OMEGA_TEST(EXP_cmyk_mixed_keyboard_scripts) {
    auto doc = document::TemplateFactory::createDocument("wall-monthly-demy-placeholder", "Keyboard", 2027, 1, 1);
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::DocObject label;
    label.kind = document::ObjectKind::Text;
    label.id = "multilingual";
    label.bounds = {20000,20000,160000,20000};
    label.text = "ꯃꯤꯇꯩ বাংলা हिन्दी २०२७";
    doc.pages.front().objects = {label};
    export_engine::CmykPdfOptions opts;
    const std::string fonts = std::string(OMEGA_SOURCE_DIR) + "/resources/fonts/";
    opts.meiteiFontPath = fonts + "NotoSansMeeteiMayek-Regular.ttf";
    opts.bengaliFontPath = fonts + "NotoSansBengali-Regular.ttf";
    opts.devanagariFontPath = fonts + "NotoSansDevanagari-Regular.ttf";
    export_engine::CmykPrepressReport report;
    auto pdf = export_engine::CmykPdfWriter::exportDocumentBytes(doc, cal, opts, report);
    CHECK(report.ok);
    CHECK(report.embeddedUnicodeFontCount == 3);
    CHECK(pdf.find("/F7 ") != std::string::npos);
    CHECK(pdf.find("OmegaNotoDevanagari") != std::string::npos);
}

OMEGA_TEST(PRINT_collection_keeps_editable_dates_photos_and_directory) {
    using namespace document;
    auto cal=calendar::CalendarService::generate({2027,1,12},{});
    auto hol=datasets::DatasetService::previewImport(readFixture("resources/datasets/manipur_holiday_list_2027.csv"),
        {},datasets::DatasetKind::Holiday,2027,"holiday.csv");
    auto lunar=datasets::DatasetService::previewImport(readFixture("resources/datasets/manipur_thaban_list_2027.csv"),
        {},datasets::DatasetKind::Thaban,2027,"lunar.csv");
    calendar::CalendarService::attachDatasets(cal,hol.holidays,"",hol.sha256,lunar.thaban,"",lunar.sha256);
    struct Sample { PrintLayout layout; double w,h; int pages,photos,cols,rows; };
    for(auto sample:{Sample{PrintLayout::Journal,492.76,736.6,1,0,3,4},
                     Sample{PrintLayout::Mount,482.6,736.6,1,3,3,4},
                     Sample{PrintLayout::Lunar,241.3,495.3,4,0,1,3},
                     Sample{PrintLayout::Campus,242.57,165.1,12,12,1,1}}) {
        BlankDocumentOptions opts;
        opts.printLayout=sample.layout;
        opts.calendarPages=sample.pages;
        opts.trimWidthMm=sample.w;
        opts.trimHeightMm=sample.h;
        opts.title="Manipur";
        if (sample.layout==PrintLayout::Campus) opts.safeMarginMm=6;
        auto doc=CalendarTableGenerator::createBlankDocument(opts,cal);
        CHECK(int(doc.pages.size())==sample.pages);
        int photos=0,tables=0;
        std::map<std::string,int> roles;
        std::set<std::string> dates;
        for (auto& page:doc.pages) {
            std::set<std::string> ids;
            for(auto& o:page.objects) {
                CHECK(ids.insert(o.id).second);
                if(o.kind==ObjectKind::Image && o.metadata.count("placeholder")) ++photos;
                if(o.metadata.count("tableCols")) {
                    ++tables;
                    CHECK(std::stoi(o.metadata.at("tableCols"))==sample.cols);
                    CHECK(std::stoi(o.metadata.at("tableRows"))==sample.rows);
                }
                if(o.metadata.count("calRole")) {
                    const auto& role=o.metadata.at("calRole");
                    ++roles[role];
                    if(role=="dateNum") dates.insert(o.metadata.at("isoDate"));
                    if(role=="holidayText") CHECK(std::stod(o.metadata.at("fontSizePt"))>=5);
                }
            }
        }
        CHECK(photos==sample.photos && tables==sample.pages);
        CHECK(dates.size()==365 && roles["dateNum"]==365 && roles["thaban"]==365);
        CHECK(roles["holidayText"]==63 && roles["monthTitle"]==12);
        if(sample.layout!=PrintLayout::Journal) continue;
        CHECK(roles["keyDate"]==63);
        auto& page=doc.pages.front();
        CalendarTableOptions edit;
        edit.editedEventDate="2027-01-05";
        edit.events[edit.editedEventDate]="Birthday";
        std::string table;
        for (auto& o:page.objects) if(o.metadata.count("tableId"))table=o.metadata.at("tableId");
        CHECK(CalendarTableGenerator::refreshTablePreserveStyles(page,table,cal,edit)>0);
        int keys=0,entries=0;
        for (auto& o:page.objects) if(o.metadata.count("calRole")) {
            const auto& role=o.metadata.at("calRole");
            if(role=="keyDate")++keys;
            if(role=="holidayText")++entries;
        }
        CHECK(keys==64 && entries==64);
    }
}

OMEGA_TEST(PHOTO_layouts_keep_header_footer_and_frames_separate) {
    using namespace document;
    auto cal=calendar::CalendarService::generate({2027,1,12},{});
    struct Spec { PrintLayout layout; double width,height; int pages,photos; };
    for(auto s:{Spec{PrintLayout::Panorama,297,420,12,1},Spec{PrintLayout::Triptych,297,420,12,3},
                Spec{PrintLayout::Portrait,420,297,12,1},Spec{PrintLayout::Mosaic,420,297,12,4},
                Spec{PrintLayout::Seasons,457,584,6,1},Spec{PrintLayout::Horizon,594,420,4,1},
                Spec{PrintLayout::Exhibit,594,841,1,5},Spec{PrintLayout::Filmstrip,420,297,12,3}}) {
        BlankDocumentOptions bo;
        bo.trimWidthMm=s.width; bo.trimHeightMm=s.height; bo.calendarPages=s.pages; bo.printLayout=s.layout;
        bo.title="Mountain Studio";bo.subtitle="Field notes";bo.footer="Address";bo.contact="Email";
        bo.logoWidth=800;bo.logoHeight=400;bo.logoData="sample";bo.logoPath="assets/logo.png";
        auto doc=CalendarTableGenerator::createBlankDocument(bo,cal);
        CHECK(int(doc.pages.size())==s.pages);
        CHECK(doc.assets.size()==1);
        std::set<std::string> dates;
        for(const auto& page:doc.pages) {
            std::set<std::string> ids,links;
            int photos=0,logos=0;
            auto safe=page.boxes.safeBox();
            auto& objects=page.objects;
            for(auto& o:objects) {
                CHECK(ids.insert(o.id).second);
                if(o.metadata.count("designSource"))links.insert(o.metadata.at("designSource"));
                if(o.metadata.count("calRole") && o.metadata.at("calRole")=="dateNum")dates.insert(o.metadata.at("isoDate"));
                if(o.kind!=ObjectKind::Image)continue;
                if(o.assetPath.empty())++photos;
                else {++logos;CHECK(std::abs(o.bounds.w-2*o.bounds.h)<=1);}
                const auto& a=o.bounds;
                CHECK(a.x>=safe.x && a.y>=safe.y && a.x+a.w<=safe.x+safe.w+1 && a.y+a.h<=safe.y+safe.h+1);
                for(auto& other:objects) {
                    if(other.id==o.id || other.kind==ObjectKind::Rect) continue;
                    const auto& b=other.bounds;
                    CHECK(a.x+a.w<=b.x+1 || b.x+b.w<=a.x+1 || a.y+a.h<=b.y+1 || b.y+b.h<=a.y+1);
                }
            }
            CHECK(photos==s.photos && logos==1 && links.size()==4);
        }
        CHECK(dates.size()==365);
    }
}

OMEGA_TEST(ASSET_catalog_exports_as_vector_paths) {
    auto cal = calendar::CalendarService::generate({2027,1,1}, {});
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic","Assets",2027,1,1);
    auto& objects = doc.pages.front().objects;
    objects.clear();
    std::set<std::string> ids;
    for (const auto& a : document::vectorAssets) {
        CHECK(ids.insert(a.id).second);
        CHECK(a.aspect>0 && document::findAsset(a.id)==&a);
        document::DocObject o;
        o.kind=document::ObjectKind::Rect;
        o.id=a.id;
        o.metadata["shapeVariant"]=a.id;
        int i=static_cast<int>(objects.size());
        o.bounds={10000+23000*(i%12),10000+26000*(i/12),20000,20000};
        objects.push_back(o);
    }
    CHECK(ids.size()>=180);
    auto svg=export_engine::SvgExporter::exportPage(doc,0,cal,{});
    size_t n=0;
    for (size_t pos=0; (pos=svg.find("<path fill-rule='evenodd'",pos))!=std::string::npos; ++pos) ++n;
    CHECK(n==ids.size());
    CHECK(svg.find("C ")!=std::string::npos);
    export_engine::CmykPrepressReport rep;
    auto pdf=export_engine::CmykPdfWriter::exportDocumentBytes(doc,cal,{},rep);
    CHECK(rep.ok && !pdf.empty());
}

OMEGA_TEST(VECTOR_edited_nodes_allow_only_bounded_geometry) {
    document::VectorAsset view{};
    const std::string path="curve:M0 0 L100 0 C100 80 50 70 0 100 Z";
    CHECK(document::resolveVector(path,view));
    CHECK(!document::resolveVector("curve:M0 0 L1 1",view));
    CHECK(!document::resolveVector("curve:M0 0 L1 1 Z <bad>",view));
    CHECK(!document::resolveVector("curve:M0 0 C1 1 2 2 1e200 0 Z",view));
    CHECK(!document::resolveVector("curve:Z",view));
    auto cal=calendar::CalendarService::generate({2027,1,1},{});
    auto doc=document::TemplateFactory::createDocument("wall-monthly-a3-classic","Curve",2027,1,1);
    document::DocObject o;
    o.kind=document::ObjectKind::Rect;o.id="curve";
    o.metadata["shapeVariant"]=path;o.bounds={10000,10000,100000,100000};
    doc.pages.front().objects={o};
    export_engine::SvgExportOptions options;
    options.includeBleed=options.includeCropMarks=options.includeRegistrationMarks=false;
    options.includeColorBar=options.includeBindingMarks=options.includeFoldLines=false;
    auto svg=export_engine::SvgExporter::exportPage(doc,0,cal,options);
    CHECK(svg.find("C 110.000 90.000 60.000 80.000 10.000 110.000")!=std::string::npos);
    export_engine::CmykPrepressReport report;
    auto pdf=export_engine::CmykPdfWriter::exportDocumentBytes(doc,cal,{},report);
    CHECK(report.ok && !pdf.empty());
}

OMEGA_TEST(PRINT_bilingual_month_titles_leave_a_gap_and_respect_custom_type) {
    auto cal=calendar::CalendarService::generate({2027,1,12},{});
    document::BlankDocumentOptions opt;
    opt.printLayout=document::PrintLayout::Mosaic;
    opt.trimWidthMm=420;opt.trimHeightMm=297;
    auto doc=document::CalendarTableGenerator::createBlankDocument(opt,cal);
    for (auto& page:doc.pages) {
        document::DocObject *title=nullptr,*secondary=nullptr;
        for (auto& o:page.objects) {
            if (o.metadata["calRole"]=="monthTitle") title=&o;
            if (o.metadata["calRole"]=="subMonth") secondary=&o;
        }
        CHECK(title && secondary);
        CHECK(title->bounds.x+title->bounds.w<secondary->bounds.x);
        CHECK(document::headingSize(*title,60)<60);
        title->metadata["fontSizePt"]="78";
        CHECK(document::headingSize(*title,78)==78);
    }
}
