#include "calendar/civil_date.hpp"
#include "document/ocal_archive.hpp"
#include "test_harness.hpp"

#include <filesystem>

using namespace omega::document;

OMEGA_TEST(DOC_01_ocal_roundtrip_and_cmyk) {
    Document doc;
    doc.documentId = "doc-2027-test";
    doc.title = "Test Wall Calendar 2027";
    doc.holidayCsv = "date,name_en\n2027-01-26,Republic Day\n";
    doc.assets["assets/dummy.txt"] = "image-placeholder-bytes";

    Page p;
    p.id = "page-2027-01";
    p.name = "January 2027";
    p.role = "month";
    p.boxes.trimBox = {0, 0, mmToUm(297), mmToUm(420)};

    DocObject rect;
    rect.id = "rect-1";
    rect.kind = ObjectKind::Rect;
    rect.fill = {ColorSpace::CMYK, 0.1, 0.85, 0.9, 0.0, "", 0, 0, 0, 1.0};
    p.objects.push_back(rect);
    doc.pages.push_back(p);

    std::string path = (std::filesystem::temp_directory_path() / "omega_test_roundtrip.ocal").string();
    std::string err;
    CHECK(OcalArchive::save(path, doc, err));

    Document loaded;
    CHECK(OcalArchive::load(path, loaded, err));
    CHECK(loaded.documentId == doc.documentId);
    CHECK(loaded.pages.size() == 1);
    CHECK(loaded.pages[0].objects[0].fill.space == ColorSpace::CMYK);
    CHECK(loaded.holidayCsv == doc.holidayCsv);
    CHECK(loaded.assets.count("assets/dummy.txt") == 1);
    std::filesystem::remove(path);
}

OMEGA_TEST(DOC_02_regenerate_next_year_orphans) {
    Document doc;
    doc.documentId = "doc-rollover";
    Page p;
    p.id = "page-2028-01";
    p.name = "January 2028";
    p.role = "month";
    DocObject logo;
    logo.id = "logo-1";
    logo.kind = ObjectKind::Image;
    p.objects.push_back(logo);
    doc.pages.push_back(p);

    doc.dateStyleOverrides["2027-01-26"]["color"] = "#C00000";
    doc.dateStyleOverrides["2028-01-26"]["color"] = "#C00000";

    auto model2028 = omega::calendar::CalendarService::generate({2028, 1, 1}, {});
    auto cs = LayoutService::regenerate(doc, model2028);
    CHECK(cs.pagesUpdated == 1);
    CHECK(cs.preservedOverrides == 1);
    CHECK(cs.orphanedOverrideDates.size() == 1);
    CHECK(cs.orphanedOverrideDates[0] == "2027-01-26");
    // Shared logo artwork preserved
    bool hasLogo = false;
    for (const auto& o : doc.pages[0].objects) {
        if (o.id == "logo-1") hasLogo = true;
    }
    CHECK(hasLogo);
}

OMEGA_TEST(SEC_01_path_traversal_rejected) {
    CHECK(!OcalArchive::isSafeArchivePath("../evil.txt"));
    CHECK(!OcalArchive::isSafeArchivePath("assets/../../evil.txt"));
    CHECK(!OcalArchive::isSafeArchivePath("/etc/passwd"));
    CHECK(!OcalArchive::isSafeArchivePath("C:\\Windows\\system32"));
    CHECK(OcalArchive::isSafeArchivePath("assets/logo.png"));
    CHECK(OcalArchive::isSafeArchivePath("calendar/holidays.csv"));
}

OMEGA_TEST(DOC_reject_incomplete_manifest_and_invalid_range) {
    Document current;
    current.documentId = "active";
    std::string error;
    CHECK(!OcalArchive::load(std::string(OMEGA_SOURCE_DIR) + "/tests/fixtures/incomplete-manifest.ocal",
                             current, error));
    CHECK(error.find("Manifest must cover") != std::string::npos);
    CHECK(current.documentId == "active");
    current.calendarSettings["year"] = 2028;
    current.calendarSettings["month"] = 13;
    current.calendarSettings["count"] = 12;
    CHECK(!Document::fromJson(current.toJson(), error).has_value());
}
