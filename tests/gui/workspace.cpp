#include "ui/main_window.hpp"
#include "ui/dialogs.hpp"
#include "export/cmyk_pdf_writer.hpp"
#include "export/svg_exporter.hpp"
#include <QApplication>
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
    std::cout << "Workspace interactions passed\n";
    return 0;
}
