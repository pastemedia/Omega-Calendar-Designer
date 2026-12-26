#pragma once
#include <set>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace omega::calendar {

// Pure civil date (no timezone, no epoch timestamp).
struct CivilDate {
    int year = 2027;
    int month = 1; // 1..12
    int day = 1;   // 1..31

    bool operator==(const CivilDate& o) const = default;
    auto operator<=>(const CivilDate& o) const = default;

    std::string toIsoString() const;
    static std::optional<CivilDate> parseIso(std::string_view s);
};

struct HolidayEntry {
    CivilDate date;
    std::string nameEn;
    std::string nameMniMtei;
    std::string nameMniBeng;
    std::string nameHi;
    std::string category;
    std::string color;
    std::string region;
    std::string source;
    std::string eventId;
    int priority = 0;
    int rowNumber = 0;
};

struct LunarEntry {
    CivilDate gregorianDate;
    std::string lunarMonthId;
    std::string lunarMonthMtei;
    std::string lunarMonthBeng;
    std::string lunarDay;
    std::string phase;
    std::string displayMtei;
    std::string displayBeng;
    std::string rawLabel;
    std::string remarks;
    std::string source;
    int entryOrder = 0;
    std::optional<bool> isIntercalary;
    int rowNumber = 0;
};

enum class WeekStart : int {
    Sunday = 0,
    Monday = 1
};

struct DateRange {
    int startYear = 2027;
    int startMonth = 1; // 1..12
    int monthCount = 12; // typically 1..24
};

struct WeekRules {
    WeekStart firstWeekday = WeekStart::Sunday;
    bool fixedSixRows = false;
    bool compactFiveRowWrap = false; // Indian wall/desk style: wrap week-6 overflow (e.g. Jan 31) into row 0
    bool includeAdjacentContext = true;
    bool includeIsoWeeks = false;
};

struct DateCell {
    CivilDate date;
    int row = 0;
    int col = 0;
    bool isContext = false; // adjacent month; excluded from primary audit
    int dayOfYear = 0;
    std::optional<int> isoWeek;
    std::vector<HolidayEntry> holidays;
    std::vector<LunarEntry> thaban;
};

struct MonthGrid {
    int year = 2027;
    int month = 1;
    int rows = 5;
    WeekStart firstWeekday = WeekStart::Sunday;
    std::vector<DateCell> cells;
};

struct CalendarModel {
    DateRange range;
    WeekRules rules;
    std::string holidayDatasetId;
    std::string holidayDatasetHash;
    std::string thabanDatasetId;
    std::string thabanDatasetHash;
    std::vector<MonthGrid> months;
    std::set<int> holidayYears;
};

// Pure Gregorian date helpers (supported range 1900..2199 by default).
bool isLeapYear(int year);
int daysInMonth(int year, int month);
bool isValidCivilDate(const CivilDate& d);
bool isSupportedYear(int year, int minYear = 1900, int maxYear = 2199);
int weekdaySundayZero(const CivilDate& d); // 0=Sunday .. 6=Saturday
int dayOfYear(const CivilDate& d);
int isoWeekNumber(const CivilDate& d);
CivilDate addDays(const CivilDate& d, int deltaDays);

class CalendarService {
public:
    static CalendarModel generate(const DateRange& range, const WeekRules& rules);
    static void attachDatasets(
        CalendarModel& model,
        const std::vector<HolidayEntry>& holidays,
        const std::string& holidayDatasetId,
        const std::string& holidayDatasetHash,
        const std::vector<LunarEntry>& thaban,
        const std::string& thabanDatasetId,
        const std::string& thabanDatasetHash
    );
};

} // namespace omega::calendar
