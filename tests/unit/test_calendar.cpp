#include "calendar/civil_date.hpp"
#include "test_harness.hpp"

#include <set>

using namespace omega::calendar;

OMEGA_TEST(CAL_01_leap_years) {
    CHECK(daysInMonth(1900, 2) == 28);
    CHECK(daysInMonth(2000, 2) == 29);
    CHECK(daysInMonth(2027, 2) == 28);
    CHECK(daysInMonth(2028, 2) == 29);
}

OMEGA_TEST(CAL_02_jan_1_2027_friday) {
    CivilDate jan1{2027, 1, 1};
    CHECK(weekdaySundayZero(jan1) == 5); // Friday

    WeekRules sunRules{WeekStart::Sunday, false, true, false};
    auto sunModel = CalendarService::generate({2027, 1, 1}, sunRules);
    bool foundSun = false;
    for (const auto& c : sunModel.months[0].cells) {
        if (!c.isContext && c.date == jan1) {
            CHECK(c.row == 0 && c.col == 5);
            foundSun = true;
        }
    }
    CHECK(foundSun);

    WeekRules monRules{WeekStart::Monday, false, true, false};
    auto monModel = CalendarService::generate({2027, 1, 1}, monRules);
    bool foundMon = false;
    for (const auto& c : monModel.months[0].cells) {
        if (!c.isContext && c.date == jan1) {
            CHECK(c.row == 0 && c.col == 4);
            foundMon = true;
        }
    }
    CHECK(foundMon);
}

OMEGA_TEST(CAL_03_all_years_1900_to_2199) {
    WeekRules rules{WeekStart::Sunday, false, false, false};
    for (int year = 1900; year <= 2199; ++year) {
        auto model = CalendarService::generate({year, 1, 12}, rules);
        std::set<std::string> seen;
        int expectedDays = isLeapYear(year) ? 366 : 365;
        for (const auto& m : model.months) {
            for (const auto& c : m.cells) {
                CHECK(!c.isContext);
                CHECK(seen.insert(c.date.toIsoString()).second);
            }
        }
        CHECK(static_cast<int>(seen.size()) == expectedDays);
    }
}

OMEGA_TEST(CAL_04_six_row_and_context_dates) {
    WeekRules rules{WeekStart::Sunday, true, true, true};
    auto model = CalendarService::generate({2027, 2, 1}, rules);
    const auto& feb = model.months[0];
    CHECK(feb.rows == 6);
    CHECK(feb.cells.size() == 42);
    int primary = 0, ctx = 0;
    for (const auto& c : feb.cells) {
        if (c.isContext) ++ctx;
        else ++primary;
    }
    CHECK(primary == 28);
    CHECK(ctx == 14);
}
