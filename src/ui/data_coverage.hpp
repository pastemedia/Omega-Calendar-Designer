#pragma once
#include "calendar/civil_date.hpp"
#include <QDate>
#include <QStringList>
#include <set>

namespace omega::ui {
struct Coverage {
    QString holidays, lunar;
    QStringList missing;
};
inline Coverage coverage(QDate start, int count,
                         const std::vector<calendar::HolidayEntry>& holidays,
                         const std::vector<calendar::LunarEntry>& lunar,
                         bool checkHolidays=true, bool checkLunar=true) {
    std::set<int> years;
    std::set<std::string> records, days;
    for (const auto& h : holidays) {
        years.insert(h.date.year);
        records.insert(h.date.toIsoString());
    }
    for (const auto& t : lunar) days.insert(t.gregorianDate.toIsoString());
    auto range=[](const auto& dates) {
        return dates.empty() ? QString("none") : QString::fromStdString(*dates.begin()+" – "+*dates.rbegin());
    };
    Coverage c{QString("%1 holidays · ").arg(holidays.size())+range(records),"Thaban · "+range(days),{}};
    QStringList missingYears;
    int gaps=0;
    QString first;
    for (auto d=start;d<start.addMonths(count);d=d.addDays(1)) {
        if (checkHolidays && !years.count(d.year())) missingYears<<QString::number(d.year());
        if (checkLunar && !days.count(d.toString(Qt::ISODate).toStdString())) {
            if (!gaps) first=d.toString(Qt::ISODate);
            ++gaps;
        }
    }
    missingYears.removeDuplicates();
    if (!missingYears.empty()) c.missing<<"No holidays loaded for "+missingYears.join(", ");
    if (gaps) c.missing<<QString("%1 missing Thaban dates from %2").arg(gaps).arg(first);
    return c;
}
}
