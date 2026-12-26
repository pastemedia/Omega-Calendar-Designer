#include "calendar/civil_date.hpp"

#include <chrono>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>

namespace omega::calendar {

std::string CivilDate::toIsoString() const {
    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(4) << year << '-'
        << std::setw(2) << month << '-'
        << std::setw(2) << day;
    return oss.str();
}

std::optional<CivilDate> CivilDate::parseIso(std::string_view s) {
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') return std::nullopt;
    auto parseDigits = [&](size_t pos, size_t len) -> std::optional<int> {
        int val = 0;
        for (size_t i = 0; i < len; ++i) {
            char c = s[pos + i];
            if (c < '0' || c > '9') return std::nullopt;
            val = val * 10 + (c - '0');
        }
        return val;
    };
    auto y = parseDigits(0, 4);
    auto m = parseDigits(5, 2);
    auto d = parseDigits(8, 2);
    if (!y || !m || !d) return std::nullopt;
    CivilDate out{*y, *m, *d};
    if (!isValidCivilDate(out)) return std::nullopt;
    return out;
}

bool isLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int daysInMonth(int year, int month) {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    if (month == 2 && isLeapYear(year)) return 29;
    return kDays[month - 1];
}

bool isValidCivilDate(const CivilDate& d) {
    if (d.month < 1 || d.month > 12) return false;
    int maxDay = daysInMonth(d.year, d.month);
    return d.day >= 1 && d.day <= maxDay;
}

bool isSupportedYear(int year, int minYear, int maxYear) {
    return year >= minYear && year <= maxYear;
}

namespace {
std::chrono::sys_days toSysDays(const CivilDate& d) {
    return std::chrono::sys_days{
        std::chrono::year{d.year} / std::chrono::month{static_cast<unsigned>(d.month)} /
        std::chrono::day{static_cast<unsigned>(d.day)}
    };
}

CivilDate fromSysDays(std::chrono::sys_days sd) {
    std::chrono::year_month_day ymd{sd};
    return CivilDate{
        static_cast<int>(ymd.year()),
        static_cast<int>(static_cast<unsigned>(ymd.month())),
        static_cast<int>(static_cast<unsigned>(ymd.day()))
    };
}
} // namespace

int weekdaySundayZero(const CivilDate& d) {
    std::chrono::weekday wd{toSysDays(d)};
    return static_cast<int>(wd.c_encoding()); // 0=Sunday .. 6=Saturday
}

int dayOfYear(const CivilDate& d) {
    int total = 0;
    for (int m = 1; m < d.month; ++m) {
        total += daysInMonth(d.year, m);
    }
    return total + d.day;
}

int isoWeekNumber(const CivilDate& d) {
    // ISO 8601 week numbering: Monday=1..Sunday=7, week 1 contains Jan 4 (Thursday rule).
    int wdSun0 = weekdaySundayZero(d);
    int isoDow = (wdSun0 == 0) ? 7 : wdSun0;
    CivilDate thursday = addDays(d, 4 - isoDow);
    int doy = dayOfYear(thursday);
    return ((doy - 1) / 7) + 1;
}

CivilDate addDays(const CivilDate& d, int deltaDays) {
    return fromSysDays(toSysDays(d) + std::chrono::days{deltaDays});
}

CalendarModel CalendarService::generate(const DateRange& range, const WeekRules& rules) {
    if (range.startMonth < 1 || range.startMonth > 12) {
        throw std::invalid_argument("startMonth must be in 1..12");
    }
    if (range.monthCount < 1 || range.monthCount > 240) {
        throw std::invalid_argument("monthCount must be in 1..240");
    }

    CalendarModel model;
    model.range = range;
    model.rules = rules;

    int weekStartInt = static_cast<int>(rules.firstWeekday);
    int y = range.startYear;
    int m = range.startMonth;

    for (int i = 0; i < range.monthCount; ++i) {
        CivilDate first{y, m, 1};
        int dim = daysInMonth(y, m);
        int offset = (weekdaySundayZero(first) - weekStartInt + 7) % 7;
        int minRows = (offset + dim + 6) / 7;
        bool doCompactWrap = rules.compactFiveRowWrap && !rules.fixedSixRows && minRows == 6;
        int rows = rules.fixedSixRows ? 6 : (doCompactWrap ? 5 : minRows);
        int totalSlots = rows * 7;

        MonthGrid grid;
        grid.year = y;
        grid.month = m;
        grid.rows = rows;
        grid.firstWeekday = rules.firstWeekday;
        grid.cells.reserve(static_cast<size_t>(totalSlots));

        if (doCompactWrap) {
            for (int day = 1; day <= dim; ++day) {
                CivilDate dt{y, m, day};
                int index = offset + day - 1;
                int r = (index >= 35) ? 0 : (index / 7);
                int c = (index >= 35) ? (index - 35) : (index % 7);
                DateCell cell;
                cell.date = dt;
                cell.row = r;
                cell.col = c;
                cell.isContext = false;
                cell.dayOfYear = dayOfYear(dt);
                if (rules.includeIsoWeeks) {
                    cell.isoWeek = isoWeekNumber(dt);
                }
                grid.cells.push_back(std::move(cell));
            }
        } else if (rules.includeAdjacentContext) {
            for (int slot = 0; slot < totalSlots; ++slot) {
                int delta = slot - offset;
                CivilDate dt = addDays(first, delta);
                bool isCtx = (delta < 0 || delta >= dim);
                DateCell cell;
                cell.date = dt;
                cell.row = slot / 7;
                cell.col = slot % 7;
                cell.isContext = isCtx;
                cell.dayOfYear = dayOfYear(dt);
                if (rules.includeIsoWeeks) {
                    cell.isoWeek = isoWeekNumber(dt);
                }
                grid.cells.push_back(std::move(cell));
            }
        } else {
            for (int day = 1; day <= dim; ++day) {
                CivilDate dt{y, m, day};
                int index = offset + day - 1;
                DateCell cell;
                cell.date = dt;
                cell.row = index / 7;
                cell.col = index % 7;
                cell.isContext = false;
                cell.dayOfYear = dayOfYear(dt);
                if (rules.includeIsoWeeks) {
                    cell.isoWeek = isoWeekNumber(dt);
                }
                grid.cells.push_back(std::move(cell));
            }
        }

        model.months.push_back(std::move(grid));
        ++m;
        if (m > 12) {
            m = 1;
            ++y;
        }
    }

    return model;
}

void CalendarService::attachDatasets(
    CalendarModel& model,
    const std::vector<HolidayEntry>& holidays,
    const std::string& holidayDatasetId,
    const std::string& holidayDatasetHash,
    const std::vector<LunarEntry>& thaban,
    const std::string& thabanDatasetId,
    const std::string& thabanDatasetHash
) {
    model.holidayDatasetId = holidayDatasetId;
    model.holidayYears.clear();
    for (const auto& h : holidays) model.holidayYears.insert(h.date.year);
    model.holidayDatasetHash = holidayDatasetHash;
    model.thabanDatasetId = thabanDatasetId;
    model.thabanDatasetHash = thabanDatasetHash;

    std::map<CivilDate, std::vector<HolidayEntry>> holIdx;
    for (const auto& h : holidays) {
        holIdx[h.date].push_back(h);
    }

    std::map<CivilDate, std::vector<LunarEntry>> lunIdx;
    for (const auto& l : thaban) {
        lunIdx[l.gregorianDate].push_back(l);
    }

    for (auto& month : model.months) {
        for (auto& cell : month.cells) {
            cell.holidays.clear();
            cell.thaban.clear();
            if (auto it = holIdx.find(cell.date); it != holIdx.end()) {
                cell.holidays = it->second;
            }
            if (auto it = lunIdx.find(cell.date); it != lunIdx.end()) {
                cell.thaban = it->second;
            }
        }
    }
}

} // namespace omega::calendar
