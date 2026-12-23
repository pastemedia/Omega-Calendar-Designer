#include "batch/batch_service.hpp"
#include "calendar/civil_date.hpp"
#include "imposition/imposition_service.hpp"
#include "preflight/preflight_service.hpp"
#include "test_harness.hpp"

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
