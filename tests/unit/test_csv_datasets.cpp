#include "datasets/csv_parser.hpp"
#include "datasets/dataset_service.hpp"
#include "test_harness.hpp"

using namespace omega::datasets;

OMEGA_TEST(CSV_01_bom_quotes_multiline) {
    std::string csv = "\xEF\xBB\xBF"
                      "date,name_en,category,color\r\n"
                      "2027-01-26,\"Republic, \"\"India\"\"\nDay\",national,#C00000\r\n";
    auto parsed = parseCsv(csv);
    CHECK(parsed.ok);
    CHECK(parsed.hadUtf8Bom);
    CHECK(parsed.rows.size() == 1);
    CHECK(parsed.rows[0].fields[1] == "Republic, \"India\"\nDay");
    CHECK(escapeCsvCellForExport("=SUM(A1:A2)") == "'=SUM(A1:A2)");
}

OMEGA_TEST(CSV_02_invalid_date_blocks_commit) {
    std::string csv = "date,name_en\n2027-02-30,Bad Date\n";
    auto rep = DatasetService::previewImport(csv, {}, DatasetKind::Holiday, 2027, "fixture");
    CHECK(rep.hasErrors());
    DatasetService svc;
    std::string err;
    CHECK(svc.open(":memory:", err));
    auto committed = svc.commitImport(rep, CommitPolicy::AllOrNothing, err);
    CHECK(!committed.has_value());
}

OMEGA_TEST(CSV_03_multiple_holidays_same_date) {
    std::string csv = "date,name_en,category,color\n"
                      "2027-03-10,Festival A,festival,#008000\n"
                      "2027-03-10,Festival B,institutional,#0000C0\n";
    auto rep = DatasetService::previewImport(csv, {}, DatasetKind::Holiday, 2027, "fixture");
    CHECK(!rep.hasErrors());
    CHECK(rep.holidays.size() == 2);

    DatasetService svc;
    std::string err;
    CHECK(svc.open(":memory:", err));
    auto rev = svc.commitImport(rep, CommitPolicy::AllOrNothing, err);
    CHECK(rev.has_value());
    CHECK(svc.loadHolidays(rev->id).size() == 2);

    auto approved = svc.approve(rev->id, "Operator", "2027-01-01T00:00:00Z", err);
    CHECK(approved.has_value());
    CHECK(approved->status == DatasetStatus::Approved);
    // Approved revision is immutable
    CHECK(!svc.approve(rev->id, "Other", "2027-01-02T00:00:00Z", err).has_value());
}

OMEGA_TEST(LUN_01_03_thaban_minimal_and_exceptions) {
    // Synthetic test fixture ONLY (not authentic lunar data)
    std::string csv = "gregorian_date,thaban,is_intercalary\n"
                      "2027-01-01,SYNTHETIC-DAY-1,false\n"
                      "2027-01-02,SYNTHETIC-DAY-1,false\n" // repeated lunar value preserved
                      "2027-01-02,SYNTHETIC-EXTRA,true\n"; // multiple entries + intercalary preserved
    ColumnMap map;
    map.canonicalToSource["raw_label"] = "thaban";
    auto rep = DatasetService::previewImport(csv, map, DatasetKind::Thaban, 2027, "synthetic-fixture");
    CHECK(!rep.hasErrors());
    CHECK(rep.thaban.size() == 3);
    CHECK(rep.thaban[0].rawLabel == "SYNTHETIC-DAY-1");
    CHECK(rep.thaban[2].isIntercalary.value_or(false) == true);
}
