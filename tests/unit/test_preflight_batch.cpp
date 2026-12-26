#include "document/calendar_table_generator.hpp"
#include <algorithm>
#include "batch/batch_service.hpp"
#include "core/cmyk_palettes.hpp"
#include "calendar/civil_date.hpp"
#include "document/template_factory.hpp"
#include "imposition/imposition_service.hpp"
#include "preflight/preflight_service.hpp"
#include "test_harness.hpp"
#include "workers/worker_runner.hpp"

#include <filesystem>
#include <fstream>

using namespace omega;

OMEGA_TEST(LUN_02_preflight_blocks_missing_thaban) {
    auto model = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::Document doc;
    doc.documentId = "preflight-test";
    doc.thabanRequired = true;

    auto rep = preflight::PreflightService::check(doc, model);
    CHECK(rep.hasBlockingErrors());
    CHECK(rep.errorCount() == 31); // all 31 primary dates of Jan 2027 missing Thaban
}

OMEGA_TEST(BATCH_01_100_clients_one_missing_logo) {
    document::Document tpl;
    std::vector<batch::ClientVariant> clients;
    std::map<std::string, bool> logos;
    for (int i = 1; i <= 100; ++i) {
        batch::ClientVariant c;
        c.clientId = "C" + std::to_string(i);
        c.companyName = "Client " + std::to_string(i);
        c.logoPath = "logo_" + std::to_string(i) + ".png";
        clients.push_back(c);
        logos[c.logoPath] = (i != 42); // one missing logo
    }
    auto rep = batch::BatchService::runDryMerge(tpl, clients, logos);
    CHECK(rep.total == 100);
    CHECK(rep.succeeded == 99);
    CHECK(rep.failed == 1);
}

OMEGA_TEST(PRINT_imposition_duplex_demy) {
    auto stocks = imposition::ImpositionService::builtInStocks();
    auto demy = stocks[1];
    auto man = imposition::ImpositionService::computeNUp(
        14, document::inchToUm(8), document::inchToUm(6), demy, true, true
    );
    CHECK(man.cols >= 2 && man.rows >= 2);
    CHECK(man.sheetsRequired >= 1);
    CHECK(man.placements.size() == 14);
}

OMEGA_TEST(BATCH_02_real_export_writes_pdfs_and_manifest) {
    auto doc = document::TemplateFactory::createDocument("desk-8x6-tent", "Batch Desk 2027", 2027, 1, 2);
    auto cal = calendar::CalendarService::generate({2027, 1, 2}, {});
    std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "omega_batch_export_test";
    std::filesystem::remove_all(tmpDir);

    // This job supplies contact text only. Remove unused image placeholders.
    for (auto& page : doc.pages)
        std::erase_if(page.objects, [](const auto& o) { return o.kind == document::ObjectKind::Image; });
    batch::ClientVariant c1;
    c1.clientId = "A01";
    c1.companyName = "Imphal Printers";
    c1.phone = "+91-9876543210";

    batch::ClientVariant c2;
    c2.clientId = "A02";
    c2.companyName = "Missing Logo Corp";
    c2.logoPath = "nonexistent_logo_xyz.png";

    batch::ClientVariant c3;
    c3.clientId = "A03";
    c3.companyName = "Loktak Tourism";
    c3.website = "https://loktak.example";

    auto rep = batch::BatchService::exportBatchToDirectory(
        doc, cal, {c1, c2, c3}, tmpDir.string(), tmpDir.string());
    CHECK(rep.total == 3);
    CHECK(rep.succeeded == 2);
    CHECK(rep.failed == 1);
    CHECK(std::filesystem::exists(rep.manifestPath));
    CHECK(std::filesystem::exists(std::filesystem::path(rep.outputDir) / "A01_Imphal_Printers.pdf"));
    CHECK(std::filesystem::exists(std::filesystem::path(rep.outputDir) / "A03_Loktak_Tourism.pdf"));
    CHECK(!rep.outcomes[0].sha256.empty());
    CHECK(rep.outcomes[1].error.find("Missing logo asset") != std::string::npos);
    std::filesystem::remove_all(tmpDir);
}

OMEGA_TEST(WORKER_runs_subprocess_and_captures_stdout) {
#if defined(__unix__) || defined(__APPLE__)
    workers::WorkerSpec spec{"echo-probe", "/bin/echo", 5000};
    auto res = workers::WorkerRunner::run(spec, {"omega-worker-ok"});
    CHECK(res.launched);
    CHECK(!res.timedOut);
    CHECK(res.exitCode == 0);
    CHECK(res.stdoutLog.find("omega-worker-ok") != std::string::npos);
#endif
    workers::WorkerSpec missing{"missing", "/nonexistent/omega_worker_bin", 1000};
    auto missRes = workers::WorkerRunner::run(missing, {});
    CHECK(!missRes.launched);
    CHECK(missRes.exitCode == -1);
}

OMEGA_TEST(WORKER_enforces_subprocess_timeout) {
#if defined(__unix__) || defined(__APPLE__)
    if (workers::WorkerRunner::probeExecutable("/bin/sleep")) {
        workers::WorkerSpec spec{"sleep-probe", "/bin/sleep", 200};
        auto res = workers::WorkerRunner::run(spec, {"2"});
        CHECK(res.launched);
        CHECK(res.timedOut);
        CHECK(!res.error.empty());
    }
#endif
}

OMEGA_TEST(COLOR_fogra39_lut_palettes_contrast_tac_ase) {
    using namespace omega::color;
    Fogra39Lut lut;
    std::string lutPath = std::string(OMEGA_SOURCE_DIR) + "/resources/color/coated.bin";
    CHECK(lut.loadFromFile(lutPath));
    CHECK(lut.isLoaded());

    // Coastal Dusk heading CMYK(97, 66, 45, 48) produces a dark teal/slate RGB
    auto featured = palettesForGroup("Featured", 12);
    CHECK(featured.size() >= 6);
    CHECK(featured[0].name == "Coastal Dusk");
    RgbColor cdRgb = lut.cmykToRgb(featured[0].heading);
    CHECK(cdRgb.r < 80 && cdRgb.g < 100 && cdRgb.b < 120);
    CHECK(wcagContrast(cdRgb, {255, 255, 255}) > 7.0);

    // TAC limiter preserves K while capping C+M+Y+K to 300%
    CmykColor heavy{95, 95, 95, 80};
    CHECK(totalInkCoverage(heavy) == 365);
    CmykColor capped = limitTotalInk(heavy, 300);
    CHECK(capped.k == 80);
    CHECK(totalInkCoverage(capped) <= 300);

    // ASE v1.0 header magic & size
    std::string ase = exportPaletteAse(featured[0]);
    CHECK(ase.size() > 100);
    CHECK(ase.substr(0, 4) == "ASEF");

    // Preflight flags LOW_TEXT_CONTRAST and HIGH_TOTAL_INK
    auto doc = document::TemplateFactory::createDocument("wall-monthly-a3-classic", "Color PF", 2027, 1, 1);
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    for (auto& obj : doc.pages[0].objects) {
        if (obj.kind == document::ObjectKind::CalendarGrid) {
            obj.metadata["accentColor"] = "#FFFFFF";
            obj.metadata["calMonthColor"] = "#F8FAFC";
        } else if (obj.kind == document::ObjectKind::Rect) {
            obj.fill.space = document::ColorSpace::CMYK;
            obj.fill.c = 0.9; obj.fill.m = 0.9; obj.fill.y = 0.9; obj.fill.k = 0.8;
        }
    }
    auto rep = preflight::PreflightService::check(doc, cal);
    bool sawLowContrast = false;
    bool sawHighInk = false;
    for (const auto& f : rep.findings) {
        if (f.code == "LOW_TEXT_CONTRAST") sawLowContrast = true;
        if (f.code == "HIGH_TOTAL_INK") sawHighInk = true;
    }
    CHECK(sawLowContrast);
    CHECK(sawHighInk);
}

OMEGA_TEST(TYPO_preflight_overflow_rich_black_and_missing_font) {
    auto cal = calendar::CalendarService::generate({2027, 1, 1}, {});
    document::Document doc;
    doc.documentId = "pf-typo-doc";
    document::Page p;
    p.id = "p1";
    p.boxes.trimBox = {0, 0, document::mmToUm(210), document::mmToUm(297)};

    document::DocObject overflowObj;
    overflowObj.id = "ov-1";
    overflowObj.kind = document::ObjectKind::Text;
    overflowObj.bounds = {document::mmToUm(10), document::mmToUm(10), document::mmToUm(25), document::mmToUm(6)};
    overflowObj.fontFamily = "NonExistentOmegaFontXYZ";
    overflowObj.fill = {document::ColorSpace::CMYK, 0.6, 0.5, 0.5, 0.9, "", 0, 0, 0, 1.0};
    overflowObj.text = "This is a deliberately long paragraph string that cannot fit inside a tiny 25x6mm box.";
    overflowObj.metadata["fontSizePt"] = "11";
    overflowObj.metadata["textMode"] = "paragraph";
    p.objects.push_back(overflowObj);
    doc.pages.push_back(p);

    preflight::PreflightOptions pfOpts;
    pfOpts.blockOnTextOverflow = true;
    pfOpts.availableFontFamilies = {"Noto Sans", "DejaVu Sans"};
    auto rep = preflight::PreflightService::check(doc, cal, pfOpts);

    bool sawOverflow = false;
    bool sawRichBlack = false;
    bool sawMissingFont = false;
    for (const auto& f : rep.findings) {
        if (f.code == "TEXT_OVERFLOW" && f.severity == preflight::FindingSeverity::Error) sawOverflow = true;
        if (f.code == "RICH_BLACK_SMALL_TEXT") sawRichBlack = true;
        if (f.code == "MISSING_FONT_FAMILY" && f.severity == preflight::FindingSeverity::Error) sawMissingFont = true;
    }
    CHECK(sawOverflow);
    CHECK(sawRichBlack);
    CHECK(sawMissingFont);
}




OMEGA_TEST(PRINT_reserve_marks_and_mirror_actual_trim) {
    using namespace document;
    const auto stock = imposition::ImpositionService::builtInStocks().front();
    const auto oversized = imposition::ImpositionService::computeNUp(
        1, stock.widthUm, stock.heightUm, stock);
    CHECK(oversized.placements.empty());
    CHECK(oversized.sheetsRequired == 0);
    const auto margin = mmToUm(15);
    auto plan = imposition::ImpositionService::computeNUp(
        2, mmToUm(200), mmToUm(300), stock, true, true, margin);
    CHECK(plan.placements.size() == 2);
    CHECK(plan.placements[0].xUm + plan.placements[1].xUm + mmToUm(200) == stock.widthUm);
    for (const auto& p : plan.placements) {
        CHECK(p.xUm >= margin && p.yUm >= margin);
        CHECK(p.xUm + mmToUm(200) + margin <= stock.widthUm);
        CHECK(p.yUm + mmToUm(300) + margin <= stock.heightUm);
    }
}

OMEGA_TEST(BATCH_artwork_preflight_and_reruns) {
    namespace fs = std::filesystem;
    auto doc = document::TemplateFactory::createDocument("desk-8x6-tent", "Job", 2027, 1, 1);
    doc.pages.resize(1);
    document::DocObject logo;
    logo.kind = document::ObjectKind::Image;
    logo.id = "logo";
    logo.bounds = {10000, 10000, 30000, 30000};
    doc.pages.front().objects = {logo};
    auto model = calendar::CalendarService::generate({2027, 1, 1}, {});
    auto out = fs::temp_directory_path() / "omega-logo-regression";
    auto run = [&](std::string name) {
        batch::ClientVariant client;
        client.clientId = "Example";
        client.logoPath = name;
        return batch::BatchService::exportBatchToDirectory(
            doc, model, {client}, out.string(), std::string(OMEGA_SOURCE_DIR) + "/tests/fixtures");
    };
    auto bmp = run("red.bmp");
#ifdef OMEGA_NO_JPEG
    auto unsupported = run("red.jpg");
    CHECK(unsupported.failed == 1);
    CHECK(unsupported.outcomes[0].error.find("JPEG support unavailable") != std::string::npos);
    CHECK(!fs::exists(unsupported.outcomes[0].outputPath));
    fs::remove_all(unsupported.outputDir);
    auto second = run("red.bmp");
#else
    auto second = run("red.jpg");
#endif
    CHECK(bmp.succeeded == 1 && second.succeeded == 1);
    CHECK(bmp.outputDir != second.outputDir);
    CHECK(fs::exists(bmp.manifestPath) && fs::exists(second.manifestPath));
    for (const auto* rep : {&bmp, &second}) {
        std::ifstream file(rep->outcomes[0].outputPath, std::ios::binary);
        std::string pdf((std::istreambuf_iterator<char>(file)), {});
        CHECK(pdf.find("/Subtype /Image") != std::string::npos);
        CHECK(pdf.find("/ColorSpace /DeviceCMYK") != std::string::npos);
        CHECK(pdf.find("/DeviceRGB") == std::string::npos);
    }
    auto bad = run("sample_holidays_2027.csv");
    CHECK(bad.failed == 1 && !fs::exists(bad.outcomes[0].outputPath));
    doc.thabanRequired = true;
    auto blocked = run("red.jpg");
    CHECK(blocked.failed == 1 && !fs::exists(blocked.outcomes[0].outputPath));
    CHECK(blocked.outcomes.front().error.find("MISSING_THABAN") != std::string::npos);
    for (const auto* rep : {&bmp, &second, &bad, &blocked}) fs::remove_all(rep->outputDir);
}

OMEGA_TEST(PRINT_protect_generated_calendar_numbers) {
    auto model = calendar::CalendarService::generate({2027,1,1},{});
    document::BlankDocumentOptions opts;
    opts.calendarPages=1;
    opts.tableOptions.includeHolidays=false;
    opts.tableOptions.includeThaban=false;
    auto doc=document::CalendarTableGenerator::createBlankDocument(opts,model);
    doc.calendarSettings["numerals"]=0;
    auto blocked=[&] {return preflight::PreflightService::check(doc,model).hasBlockingErrors();};
    CHECK(!blocked());
    auto& objects=doc.pages.front().objects;
    auto day=std::find_if(objects.begin(),objects.end(),[](const auto& o){
        return o.metadata.at("calRole")=="dateNum" && o.text=="5";
    });
    CHECK(day!=objects.end());
    day->text="8";
    CHECK(blocked());
    day->text="৫";
    CHECK(blocked());
    day->text="5";
    day->visible=false;
    CHECK(blocked());
    day->visible=true;
    auto copy=*day;
    objects.erase(day);
    CHECK(blocked());
    objects.push_back(copy);
    CHECK(!blocked());
    objects.push_back(copy);
    CHECK(blocked());
}

OMEGA_TEST(PRINT_cross_year_and_personal_events) {
    auto model=calendar::CalendarService::generate({2027,7,12},{});
    calendar::HolidayEntry h;
    h.date={2027,1,1};
    h.nameEn="New Year";
    calendar::CalendarService::attachDatasets(model,{h},"","",{},"","");
    document::BlankDocumentOptions opts;
    opts.tableOptions.events["2028-02-29"]="Birthday";
    auto doc=document::CalendarTableGenerator::createBlankDocument(opts,model);
    auto report=preflight::PreflightService::check(doc,model);
    int gaps=0,lunar=0;
    for (const auto& f:report.findings) {
        if (f.code=="HOLIDAY_GAP") {++gaps; CHECK(f.message.find("2028")!=std::string::npos);}
        if (f.code=="THABAN_GAP") ++lunar;
    }
    CHECK(gaps==1);
    CHECK(lunar==12);
    opts.tableOptions.includeHolidays=false;
    opts.tableOptions.includeThaban=false;
    doc=document::CalendarTableGenerator::createBlankDocument(opts,model);
    CHECK(!preflight::PreflightService::check(doc,model).hasBlockingErrors());
    auto& feb=doc.pages.at(7).objects;
    CHECK(std::any_of(feb.begin(),feb.end(),[](const auto& o){return o.text=="Birthday";}));
}

OMEGA_TEST(PRINT_month_titles_and_position_checks_across_years) {
    auto model=calendar::CalendarService::generate({2027,12,2},{});
    document::BlankDocumentOptions opts;
    opts.calendarPages=1;
    opts.tableOptions.includeHolidays=false;
    opts.tableOptions.includeThaban=false;
    opts.tableOptions.gridMode=document::TableGridMode::Borderless;
    auto doc=document::CalendarTableGenerator::createBlankDocument(opts,model);
    int titles=0;
    document::DocObject* number=nullptr;
    for(auto& o:doc.pages.front().objects) {
        if(o.metadata.at("calRole")=="monthTitle") {
            CHECK(o.text.find(titles==0?"2027":"2028")!=std::string::npos);
            ++titles;
        }
        if(o.metadata.at("calRole")=="dateNum") number=&o;
    }
    CHECK(titles==2);
    CHECK(number);
    CHECK(!preflight::PreflightService::check(doc,model).hasBlockingErrors());
    number->bounds.x=1000;
    number->bounds.y=2000;
    CHECK(preflight::PreflightService::check(doc,model).hasBlockingErrors());
}
OMEGA_TEST(PRINT_check_linked_headings_and_selected_pages) {
    auto model=calendar::CalendarService::generate({2027,1,2},{});
    document::BlankDocumentOptions opts;
    opts.calendarPages=2;
    opts.tableOptions.includeHolidays=false;
    opts.tableOptions.includeThaban=false;
    auto doc=document::CalendarTableGenerator::createBlankDocument(opts,model);
    document::DocObject title;
    title.kind=document::ObjectKind::Text;
    title.id="heading";title.text="First";
    title.bounds={10000,10000,100000,10000};
    doc.pages[1].objects.push_back(title);
    title.id="another";title.text="Second";
    title.metadata["designSource"]="master";
    doc.pages[1].objects.push_back(title);
    CHECK(preflight::PreflightService::check(doc,model).hasBlockingErrors());
    CHECK(!preflight::PreflightService::check(doc,model,{},0).hasBlockingErrors());
    CHECK(preflight::PreflightService::check(doc,model,{},1).hasBlockingErrors());
    CHECK(preflight::PreflightService::check(doc,model,{},2).hasBlockingErrors());
}

OMEGA_TEST(PRINT_effective_resolution_accounts_for_crop_and_frame_height) {
    auto cal=calendar::CalendarService::generate({2027,1,1},{});
    auto doc=document::TemplateFactory::createDocument("desk-8x6-tent","Photo",2027,1,1);
    document::DocObject o;
    o.id="photo";o.kind=document::ObjectKind::Image;o.assetPath="assets/one.jpg";
    o.imagePixelW=1200;o.imagePixelH=800;
    o.bounds={10000,10000,50800,50800};
    doc.assets[o.assetPath]="encoded";
    doc.pages.front().objects={o};
    auto low=[&]{
        auto report=preflight::PreflightService::check(doc,cal);
        for (const auto& issue:report.findings) if (issue.code=="LOW_EFFECTIVE_PPI") return true;
        return false;
    };
    CHECK(!low());
    auto& image=doc.pages.front().objects.front();
    image.metadata["cropTop"]="40";
    CHECK(low());
    image.metadata.clear();
    image.bounds.h=76200;
    CHECK(low());
}
