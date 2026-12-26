#pragma once
#include "document/document_model.hpp"
#include <QDate>
#include <QRegularExpression>

namespace omega::ui {
inline QString projectName(const document::Document& doc) {
    auto name = QString::fromStdString(doc.title).simplified().left(96);
    name.replace(QRegularExpression(R"([\\/:*?"<>|\x00-\x1f])"), "-");
    if (name.isEmpty()) name = "Calendar";
    const auto& s = doc.calendarSettings;
    if (s.contains("year") && s.contains("month") && s.contains("count")) {
        QDate start(s.at("year").asInt(), s.at("month").asInt(), 1);
        name += " " + start.toString("yyyy-MM") + " to " + start.addMonths(s.at("count").asInt()-1).toString("yyyy-MM");
    }
    return name;
}
}
