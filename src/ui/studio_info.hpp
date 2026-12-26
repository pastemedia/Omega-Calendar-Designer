#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QVersionNumber>
#include <optional>

class QMenu;
class QWidget;

namespace omega::ui {
struct StudioRelease {
    QVersionNumber version;
    QUrl installer;
    QByteArray sha256;
    qint64 size = 0;
    bool verifies(const QByteArray& bytes) const;
};
std::optional<StudioRelease> parseStudioRelease(const QByteArray& json);
void setupStudioHelp(QMenu* menu, QWidget* owner);
}
