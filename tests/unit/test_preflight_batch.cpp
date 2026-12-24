#include "batch/batch_service.hpp"
#include "core/cmyk_palettes.hpp"
#include "calendar/civil_date.hpp"
#include "document/template_factory.hpp"
#include "imposition/imposition_service.hpp"
#include "preflight/preflight_service.hpp"
#include "test_harness.hpp"
#include "workers/worker_runner.hpp"

#include <filesystem>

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
    CHECK(std::filesystem::exists(tmpDir / "A01_Imphal_Printers.pdf"));
    CHECK(std::filesystem::exists(tmpDir / "A03_Loktak_Tourism.pdf"));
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



