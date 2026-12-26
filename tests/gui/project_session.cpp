#include "ui/main_window.hpp"
#include "document/ocal_archive.hpp"
#include "export/pdf_exporter.hpp"

#include <QAction>
#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>

#define VERIFY(expr) do { if (!(expr)) { std::cerr << "Failed: " #expr << std::endl; return 1; } } while (false)

int main(int argc, char** argv) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir dir;
    VERIFY(dir.isValid());
    omega::ui::MainWindow window;
    const auto first = dir.filePath("first.ocal");
    const auto second = dir.filePath("second.ocal");
    VERIFY(window.saveOcal(first));
    QFile original(first);
    VERIFY(original.open(QIODevice::ReadOnly));
    const auto bytes = original.readAll();
    original.close();

    auto sample = window.document();
    sample.holidayCsv.clear();
    sample.thabanCsv.clear();
    sample.calendarSettings["year"] = 2028;
    sample.calendarSettings["month"] = 7;
    sample.calendarSettings["monday"] = true;
    sample.calendarSettings["numerals"] = 2;
    std::string error;
    VERIFY(omega::document::OcalArchive::save(second.toStdString(), sample, error));
    VERIFY(window.loadOcal(second));
    VERIFY(window.calendar().range.startYear == 2028 && window.calendar().range.startMonth == 7);
    VERIFY(window.calendar().rules.firstWeekday == omega::calendar::WeekStart::Monday);
    VERIFY(window.calendar().holidayDatasetHash.empty() && window.calendar().thabanDatasetHash.empty());
    VERIFY(window.document().calendarSettings.at("numerals").asInt() == 2);
    VERIFY(window.loadOcal(first));
    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->accept();
    });
    window.openNewProjectDialog();
    bool asked = false;
    for (auto* action : window.findChildren<QAction*>()) {
        if (action->text() != "Save .ocal") continue;
        QTimer::singleShot(0, [&] {
            if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                asked = true;
                dialog->reject();
            }
        });
        action->trigger();
        break;
    }
    VERIFY(asked);
    VERIFY(original.open(QIODevice::ReadOnly) && original.readAll() == bytes);
    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            dialog->done(QMessageBox::Cancel);
    });
    VERIFY(!window.close());
    return 0;
}
