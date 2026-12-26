#include <QWizard>
#include <QDateEdit>
#include "preflight/preflight_service.hpp"
#include <QLineEdit>
#include <QMessageBox>
#include "app/version.hpp"
#include "ui/main_window.hpp"
#include "ui/studio_info.hpp"
#include "ui/icons.hpp"
#include <QAction>
#include <QLabel>
#include <QListWidget>
#include <QCryptographicHash>
#include "ui/dialogs.hpp"
#include "export/cmyk_pdf_writer.hpp"
#include "export/svg_exporter.hpp"
#include <QApplication>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QCheckBox>
#include "export/pdf_exporter.hpp"
#include <QFileDialog>
#include <QKeyEvent>
#include <QComboBox>
#include <QSpinBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <iostream>

using namespace omega;
#define VERIFY(expr) do { if (!(expr)) { std::cerr << "Failed at " << __LINE__ << ": " #expr << std::endl; return 1; } } while (false)

namespace {
void settle() {
    for (int i = 0; i < 5; ++i) QApplication::processEvents();
}
void key(QWidget* target, int code, Qt::KeyboardModifiers modifiers = {}, QString text = {}) {
    for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, code, modifiers, text);
        QApplication::sendEvent(target, &event);
    }
    settle();
}
void mouse(QGraphicsView* view, QEvent::Type type, QPointF point) {
    auto pos = view->mapFromScene(point);
    QMouseEvent event(type, pos, view->viewport()->mapToGlobal(pos),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &event);
    settle();
}
void drag(QGraphicsView* view, QPointF from, QPointF to) {
    mouse(view, QEvent::MouseButtonPress, from);
    mouse(view, QEvent::MouseMove, to);
    mouse(view, QEvent::MouseButtonRelease, to);
}
} // namespace

int main(int argc, char** argv) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setApplicationVersion(omega::studioVersion);
    const QByteArray package = "synthetic installer for integrity check";
    const QByteArray digest = QCryptographicHash::hash(package, QCryptographicHash::Sha256).toHex();
    const auto json = QByteArray(R"({"tag_name":"v2.10.0","draft":false,"prerelease":false,"assets":[{
        "browser_download_url":"https://github.com/pastemedia/Omega-Calendar-Designer/releases/download/v2.10.0/OmegaCalendarStudio-Setup-2.10.0-x64.exe",
        "size":)") + QByteArray::number(package.size()) + R"(,"digest":"sha256:)" + digest + R"("}]})";
    auto release = ui::parseStudioRelease(json);
    VERIFY(release && release->version > QVersionNumber(2, 9, 0));
    VERIFY(release->verifies(package) && !release->verifies(package + "x"));
    VERIFY(!release->verifies(QByteArray(package.size(), 'x')));
    VERIFY(!ui::parseStudioRelease(QByteArray(json).replace("false", "true")));
    VERIFY(!ui::parseStudioRelease(QByteArray(json).replace("v2.10.0", "v2.10.0-beta")));
    auto other = ui::parseStudioRelease(QByteArray(json).replace("github.com", "example.org"));
    VERIFY(other && other->installer.isEmpty());
    auto incomplete = ui::parseStudioRelease(QByteArray(json).replace("sha256:", "none:"));
    VERIFY(incomplete && incomplete->installer.isEmpty());
    ui::NewProjectDialog setup(nullptr, 0, 0);
    for (auto* spin : setup.findChildren<QSpinBox*>())
        if (spin->minimum() == 1900) spin->setValue(2028);
    for (auto* combo : setup.findChildren<QComboBox*>())
        if (combo->count() == 12 && combo->itemData(11).toInt() == 12) combo->setCurrentIndex(6);
    VERIFY(setup.startMonth() == 7 && setup.projectTitle().contains("2028"));
    QTemporaryDir dir;
    VERIFY(dir.isValid());
    ui::MainWindow window;
    window.resize(1440, 900);
    window.show();
    window.activateWindow();
    auto* view = window.canvasView();
    view->setFocus();
    settle();
    auto objects = [&]() -> const auto& { return window.document().pages.front().objects; };
    const auto original = objects().size();
    auto* about = window.findChild<QAction*>("aboutStudio");
    VERIFY(about && !about->icon().isNull());
    bool credited = false, versionVisible = false;
    QTimer::singleShot(0, [&] {
        if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            for (auto* label : dlg->findChildren<QLabel*>()) {
                if (label->text().contains(omega::studioVersion)) versionVisible = true;
                if (label->text().contains("SB Luwang") && label->text().contains("Omega Offset Printers")) credited = true;
            }
            if (argc == 2) dlg->grab().save(QString(argv[1]) + "/about.png");
            dlg->reject();
        }
    });
    about->trigger();
    VERIFY(credited && versionVisible);
    window.activateWindow();
    view->setFocus();
    settle();
    auto* pages = window.findChild<QListWidget*>("studioPages");
    auto* bigger = window.findChild<QToolButton*>("expandPages");
    auto* next = window.findChild<QToolButton*>("next");
    auto* prev = window.findChild<QToolButton*>("previous");
    auto* jump = window.findChild<QComboBox*>("jumpToPage");
    VERIFY(pages && bigger && next && prev && jump && jump->count() == 12);
    next->click();
    VERIFY(window.currentPageIndex() == 1 && jump->currentIndex() == 1);
    bigger->click();
    settle();
    VERIFY(pages->iconSize().height() > 90 && pages->currentRow() == 1);
    if (argc == 2) window.grab().save(QString(argv[1]) + "/expanded.png");
    bigger->click();
    prev->click();
    settle();
    VERIFY(window.currentPageIndex() == 0 && !prev->isEnabled());
    for (auto* button : window.findChildren<QPushButton*>()) {
        if (button->property("quickSelect").toString() == "dateNum") button->click();
    }
    VERIFY(window.scene()->selectedObjectIds().size() == 31);
    window.scene()->clearSelectionAndModes();
    view->setFocus();
    settle();
    const auto initialScale = view->transform().m11();
    window.resize(1180, 720);
    settle();
    VERIFY(view->transform().m11() < initialScale);
    VERIFY(view->viewport()->rect().contains(view->mapFromScene(window.scene()->sceneRect()).boundingRect()));
    bool printVisible = false;
    for (auto* button : window.findChildren<QToolButton*>())
        if (button->text() == "Print Studio") printVisible = button->isVisible();
    VERIFY(printVisible);
    key(view, Qt::Key_G);
    mouse(view, QEvent::MouseButtonPress, {50,50});
    mouse(view, QEvent::MouseMove, {500,350});
    bool openedCalendar = false;
    QTimer::singleShot(0, [&] {
        if (auto* dialog = qobject_cast<ui::InsertCalendarTableDialog*>(QApplication::activeModalWidget())) {
            openedCalendar = true;
            dialog->reject();
        }
    });
    mouse(view, QEvent::MouseButtonRelease, {500,350});
    VERIFY(openedCalendar && objects().size() == original);
    window.activateWindow();
    view->setFocus();
    settle();
    const auto beforeZoom = view->transform().m11();
    key(view, Qt::Key_Z);
    drag(view, {300, 150}, {300, 150});
    const auto manualScale = view->transform().m11();
    VERIFY(manualScale > beforeZoom);
    window.resize(1280, 768);
    settle();
    VERIFY(view->transform().m11() == manualScale);
    window.fitPage();
    key(view, Qt::Key_R);
    drag(view, {110, 120}, {460, 240});
    VERIFY(objects().size() == original + 1 && objects().back().kind == document::ObjectKind::Rect);
    VERIFY(window.scene()->activeTool() == canvas::CanvasTool::Select);
    const auto x = objects().back().bounds.x;
    key(view, Qt::Key_Right);
    VERIFY(objects().back().bounds.x == x + 1000);
    key(view, Qt::Key_D, Qt::ControlModifier);
    VERIFY(objects().size() == original + 2);
    key(view, Qt::Key_Z, Qt::ControlModifier);
    VERIFY(objects().size() == original + 1);
    key(view, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    VERIFY(objects().size() == original + 2);
    key(view, Qt::Key_E);
    mouse(view, QEvent::MouseButtonPress, {100,300});
    mouse(view, QEvent::MouseMove, {200,400});
    key(view, Qt::Key_Escape);
    mouse(view, QEvent::MouseButtonRelease, {200,400});
    VERIFY(objects().size() == original + 2);
    key(view, Qt::Key_E);
    drag(view, {100,300}, {200,400});
    VERIFY(objects().back().kind == document::ObjectKind::Ellipse);
    key(view, Qt::Key_Delete);
    VERIFY(objects().size() == original + 2);
    key(view, Qt::Key_Escape);
    auto* add = window.findChild<QPushButton*>("quickText");
    VERIFY(add && add->isVisible());
    add->click();
    settle();
    VERIFY(window.scene()->focusItem());
    key(view, Qt::Key_T, {}, "t");
    key(view, Qt::Key_V, {}, "v");
    key(view, Qt::Key_Return, Qt::ControlModifier);
    VERIFY(objects().back().text == "tv");
    auto* edit = window.findChild<QPlainTextEdit*>();
    VERIFY(edit && edit->isVisible());
    edit->setFocus();
    edit->setPlainText("July edition");
    VERIFY(window.saveOcal(dir.filePath("test.ocal")));
    VERIFY(objects().back().text == "July edition");
    view->setFocus();
    key(view, Qt::Key_PageDown);
    VERIFY(window.currentPageIndex() == 1);
    key(view, Qt::Key_PageUp);
    VERIFY(window.currentPageIndex() == 0);
    key(view, Qt::Key_Escape);
    auto* photo = window.findChild<QPushButton*>("quickPhoto");
    VERIFY(photo && photo->isVisible());
    QImage input(160, 80, QImage::Format_RGB32);
    input.fill(Qt::red);
    QPainter bands(&input);
    bands.fillRect(80, 0, 80, 80, Qt::blue);
    bands.end();
    const QString path = dir.filePath("sample.png");
    VERIFY(input.save(path));
    QTimer::singleShot(0, [path] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            dialog->selectFile(path);
            static_cast<QDialog*>(dialog)->accept();
        }
    });
    photo->click();
    settle();
    VERIFY(objects().back().kind == document::ObjectKind::Image);
    key(view, Qt::Key_C);
    VERIFY(window.scene()->isCropEditing());
    drag(view, {300,150}, {410,150});
    VERIFY(objects().back().metadata.count("cropRight"));
    VERIFY(std::stoi(objects().back().metadata.at("cropRight")) > 0);
    key(view, Qt::Key_V);
    VERIFY(!window.scene()->isCropEditing());
    const auto bounds = objects().back().bounds;
    key(view, Qt::Key_H);
    drag(view, {320,170}, {400,200});
    VERIFY(objects().back().bounds.x == bounds.x && objects().back().bounds.y == bounds.y);
    // The center of an asymmetric crop must move from the red half to blue.
    auto proof = window.document();
    proof.pages.resize(1);
    auto image = objects().back();
    image.bounds = {20000, 20000, 80000, 80000};
    image.metadata["cropLeft"] = "40";
    image.metadata["cropRight"] = "0";
    proof.pages[0].objects = {image};
    proof.pages[0].boxes.trimBox = {0, 0, 120000, 120000};
    const auto miniature = ui::renderPageThumbnail(proof, 0, 128, 128).toImage();
    VERIFY(miniature.pixelColor(128,128).blue() > 240 && miniature.pixelColor(128,128).red() < 15);
    export_engine::SvgExportOptions options;
    options.includeBleed = options.includeCropMarks = options.includeRegistrationMarks = false;
    options.includeColorBar = options.includeBindingMarks = options.includeFoldLines = false;
    const auto svg = export_engine::PdfExporter::pageForQt(proof, 0, window.calendar(), options);
    QSvgRenderer renderer(QByteArray::fromStdString(svg));
    QImage output(600, 600, QImage::Format_RGB32);
    output.fill(Qt::white);
    QPainter painter(&output);
    renderer.render(&painter);
    painter.end();
    export_engine::CmykPdfOptions ink;
    ink.includeBleed = ink.includeCropMarks = ink.includeRegistrationMarks = false;
    ink.includeColorBar = ink.includeBindingMarks = ink.includeFoldLines = false;
    auto result = export_engine::CmykPdfWriter::exportDocumentToFile(
        dir.filePath("crop.pdf").toStdString(), proof, window.calendar(), ink);
    VERIFY(result.ok);
    if (argc == 2) {
        output.save(QString(argv[1]) + "/crop.png");
        QFile::copy(dir.filePath("crop.pdf"), QString(argv[1]) + "/crop.pdf");
    }
    VERIFY(output.pixelColor(300,300).blue() > 240 && output.pixelColor(300,300).red() < 15);
    VERIFY(output.pixelColor(60,300) == QColor(Qt::white));
    // The inspector should move/resize the selection without flattening its spacing.
    auto* xField = window.findChild<QDoubleSpinBox*>("selectionX");
    auto* yField = window.findChild<QDoubleSpinBox*>("selectionY");
    auto* width = window.findChild<QDoubleSpinBox*>("selectionWidth");
    auto* height = window.findChild<QDoubleSpinBox*>("selectionHeight");
    VERIFY(xField && yField && width && height);
    window.scene()->selectObjectsByIds({QString::fromStdString(objects()[original].id),
                                       QString::fromStdString(objects()[original+1].id)});
    settle();
    const auto delta = objects()[original+1].bounds.x - objects()[original].bounds.x;
    const auto oldWidth = objects()[original].bounds.w;
    xField->setValue(12.34);
    VERIFY(objects()[original].bounds.x == 12340 && objects()[original+1].bounds.x == 12340 + delta);
    width->setValue(document::umToMm((oldWidth + delta) * 2));
    VERIFY(std::abs(objects()[original].bounds.w - 2 * oldWidth) <= 5);
    VERIFY(std::abs(objects()[original+1].bounds.x - 12340 - 2 * delta) <= 5);

    auto findPart = [&](std::string role, std::string date = "") -> const document::DocObject* {
        for (const auto& o : objects()) {
            if (!o.metadata.count("calRole") || o.metadata.at("calRole") != role) continue;
            if (date.empty() || (o.metadata.count("isoDate") && o.metadata.at("isoDate") == date)) return &o;
        }
        return nullptr;
    };
    auto* hol = window.findChild<QCheckBox*>("calendarHolidays");
    auto* lunar = window.findChild<QCheckBox*>("calendarThaban");
    VERIFY(hol && lunar && findPart("holidayText") && findPart("thaban"));
    const auto holidayName = findPart("holidayText")->text;
    hol->click();
    VERIFY(!findPart("holidayText") && findPart("thaban"));
    window.activateWindow(); view->setFocus(); settle();
    key(view, Qt::Key_Z, Qt::ControlModifier);
    VERIFY(hol->isChecked() && findPart("holidayText"));
    lunar->click();
    VERIFY(!findPart("thaban") && findPart("holidayText"));
    lunar->click();
    VERIFY(findPart("thaban"));
    window.convertAllThabanScript(localization::LocaleId::MniBeng);
    VERIFY(findPart("thaban")->fontFamily == "Noto Sans Bengali");
    window.convertAllThabanScript(localization::LocaleId::En);
    VERIFY(findPart("thaban")->fontFamily == "Noto Sans");
    window.convertAllThabanScript(localization::LocaleId::MniMtei);
    VERIFY(findPart("thaban")->fontFamily == "Noto Sans Meetei Mayek");
    auto* thPos = window.findChild<QComboBox*>("thabanPlacement");
    auto* holPos = window.findChild<QComboBox*>("holidayPlacement");
    VERIFY(thPos && holPos);
    thPos->setCurrentIndex(6);
    holPos->setCurrentIndex(8);
    VERIFY(std::stod(findPart("thaban")->metadata.at("rotationDeg")) == -90);
    VERIFY(std::stod(findPart("holidayText")->metadata.at("rotationDeg")) == 90);
    thPos->setCurrentIndex(1);
    holPos->setCurrentIndex(5);
    VERIFY(!findPart("thaban")->metadata.count("rotationDeg"));
    VERIFY(!findPart("holidayText")->metadata.count("rotationDeg"));
    auto date = [&] { return findPart("dateNum", "2027-01-05"); };
    VERIFY(date());
    window.selectObjectById(QString::fromStdString(date()->id));
    yField->setValue(200.25);
    height->setValue(14.75);
    VERIFY(date()->bounds.y == 200250 && date()->bounds.h == 14750);
    auto* swatch = window.findChild<QPushButton*>("swatchChip");
    for (auto* button : window.findChildren<QPushButton*>("swatchChip"))
        if (button->toolTip().startsWith("Selected Object Fill")) swatch = button;
    VERIFY(swatch);
    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QColorDialog*>(QApplication::activeModalWidget())) {
            dialog->setCurrentColor(QColor("#2345AB"));
            dialog->accept();
        }
    });
    swatch->click();
    VERIFY(date()->fill.b == 171);
    bool languageOpened = false;
    QTimer::singleShot(0, [&] {
        auto* dlg = qobject_cast<ui::LanguageDialog*>(QApplication::activeModalWidget());
        if (!dlg) return;
        auto* lang = dlg->findChild<QComboBox*>("calendarLanguage");
        auto* digits = dlg->findChild<QComboBox*>("calendarDigits");
        if (!lang || !digits) { dlg->reject(); return; }
        lang->setCurrentIndex(2);
        digits->setCurrentIndex(2);
        languageOpened = true;
        if (argc == 2) dlg->grab().save(QString(argv[1]) + "/language.png");
        dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        if (dlg->isVisible()) dlg->reject();
    });
    window.openLanguageDialog();
    VERIFY(languageOpened && date() && date()->text == "৫");
    VERIFY(findPart("monthTitle")->text == "জানুয়ারী ২০২৭");
    VERIFY(date()->bounds.y == 200250 && date()->bounds.h == 14750 && date()->fill.b == 171);
    VERIFY(findPart("dateNum", "2027-01-06")->fill.b != 171);
    VERIFY(findPart("holidayText")->text == holidayName);
    window.activateWindow(); view->setFocus(); settle();
    key(view, Qt::Key_Z, Qt::ControlModifier);
    VERIFY(date()->text == "5" && window.document().calendarSettings.asObject().at("locale").asStringOr() != "mni-Beng");
    key(view, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    VERIFY(date()->text == "৫");
    VERIFY(window.saveOcal(dir.filePath("local.ocal")));
    VERIFY(window.loadOcal(dir.filePath("local.ocal")));
    VERIFY(date()->text == "৫" && date()->fill.b == 171 && date()->bounds.h == 14750);
    const auto svgPath = dir.filePath("localized.svg");
    window.exportCurrentSvg(svgPath);
    QFile exported(svgPath);
    VERIFY(exported.open(QIODevice::ReadOnly));
    const auto page = exported.readAll();
    VERIFY(page.contains("জানুয়ারী") && page.contains("২০২৭") && page.contains("#2345AB"));
    if (argc == 2) {
        window.openCalendarTab();
        settle();
        window.grab().save(QString(argv[1]) + "/calendar-settings.png");
    }
    auto* layout = window.findChild<QComboBox*>("monthLayout");
    VERIFY(layout);
    VERIFY(window.document().pages.size()==12);
    QTimer::singleShot(0, [&] {
        if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            QTimer::singleShot(0, [&] {
                if (auto* save=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                    save->selectFile(dir.filePath("original.ocal"));
                    static_cast<QDialog*>(save)->accept();
                }
            });
            m->defaultButton()->click();
        }
    });
    layout->setCurrentIndex(1);
    VERIFY(window.document().pages.size()==6 && window.calendar().range.monthCount==12);
    VERIFY(findPart("dateNum", "2027-02-01"));
    window.activateWindow(); view->setFocus(); settle();
    key(view, Qt::Key_Z, Qt::ControlModifier);
    VERIFY(layout->currentIndex() == 0 && !findPart("dateNum", "2027-02-01"));
    VERIFY(window.document().pages.size()==12);
    window.selectObjectById(QString::fromStdString(date()->id));
    VERIFY(edit->isReadOnly());
    window.selectObjectById(QString::fromStdString(findPart("holidayText")->id));
    VERIFY(!edit->isReadOnly());
    edit->setPlainText("Family Day");
    auto* digits=window.findChild<QComboBox*>("calendarDigits");
    VERIFY(digits);
    digits->setCurrentIndex(0);
    VERIFY(findPart("holidayText")->text=="Family Day");
    VERIFY(date()->text=="5");
    window.selectObjectById(QString::fromStdString(date()->id));
    QTimer::singleShot(0, [] {
        if (auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            if (auto* name=dialog->findChild<QLineEdit*>("eventName")) name->setText("Birthday");
            dialog->accept();
        }
    });
    for (auto* a:window.findChildren<QAction*>()) if (a->text()=="Add event") {a->trigger();break;}
    VERIFY(findPart("holidayText","2027-01-05") && findPart("holidayText","2027-01-05")->text.find("Birthday")!=std::string::npos);
    VERIFY(date()->bounds.y==200250 && date()->bounds.h==14750 && date()->fill.b==171);
    VERIFY(window.saveOcal(dir.filePath("event.ocal")) && window.loadOcal(dir.filePath("event.ocal")));
    VERIFY(window.document().dateStyleOverrides.at("2027-01-05").at("personal")=="Birthday");
    VERIFY(!window.isWindowModified());
    auto action=[&](QString label)->QAction* {
        for (auto* a:window.findChildren<QAction*>()) if (a->text()==label) return a;
        return nullptr;
    };
    auto* mode=window.findChild<QComboBox*>("workspaceMode");
    VERIFY(mode);
    mode->setCurrentIndex(0);
    auto* newCalendar=action("New calendar…");
    VERIFY(newCalendar);
    bool blocked=false;
    QTimer::singleShot(0,[&]{
        if (auto* wizard=qobject_cast<QWizard*>(QApplication::activeModalWidget())) {
            if (argc==2) wizard->grab().save(QString(argv[1])+"/templates.png");
            wizard->next();
            auto* start=wizard->findChild<QDateEdit*>();
            start->setDate({2027,7,1});
            blocked=!wizard->button(QWizard::FinishButton)->isEnabled();
            if (argc==2) wizard->grab().save(QString(argv[1])+"/coverage.png");
            start->setDate({2027,1,1});
            if (wizard->button(QWizard::FinishButton)->isEnabled()) wizard->button(QWizard::FinishButton)->click();
            else wizard->reject();
        }
    });
    newCalendar->trigger();
    VERIFY(blocked && window.document().pages.front().boxes.trimBox.w==210000);
    VERIFY(!preflight::PreflightService::check(window.document(),window.calendar()).hasBlockingErrors());
    auto* outputAction=action("Export");
    VERIFY(outputAction);
    for (int choice : {1,3}) {
        auto pathOut=QString(argc==2?argv[1]:dir.path())+(choice==1?"/home.pdf":"/social.png");
        if (argc==2) QFile::remove(pathOut);
        QTimer::singleShot(0,[&,choice,pathOut]{
            if (auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                QTimer::singleShot(0,[pathOut]{
                    if (auto* save=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                        save->selectFile(pathOut);
                        static_cast<QDialog*>(save)->accept();
                    }
                });
                dialog->done(choice);
            }
        });
        outputAction->trigger();
        VERIFY(QFileInfo(pathOut).size()>1000);
        if (choice==3) VERIFY(QImage(pathOut).height()==2048);
    }
    std::cout << "Workspace interactions passed\n";
    return 0;
}
