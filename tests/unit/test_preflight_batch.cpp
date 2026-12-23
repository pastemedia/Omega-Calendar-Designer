#include "batch/batch_service.hpp"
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


