#include "ui/main_window.hpp"

#include "canvas/canvas_view.hpp"
#include "canvas/rulers.hpp"
#include "core/rich_text.hpp"
#include "core/sha256.hpp"
#include "document/ocal_archive.hpp"
#include "document/template_factory.hpp"
#include "export/svg_exporter.hpp"
#include "localization/mayek_script.hpp"
#include "preflight/preflight_service.hpp"
#include "ui/commands.hpp"
#include "ui/dialogs.hpp"
#include "ui/icons.hpp"
#include "ui/theme.hpp"

#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGraphicsItem>
#include <QGraphicsView>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace omega::ui {
namespace {

struct PresetSwatch {
    const char* name;
    uint8_t r, g, b;
};

constexpr PresetSwatch kPresetSwatches[8] = {
    {"Omega Navy",      30,  58, 138},
    {"Crimson",        192,   0,   0},
    {"Emerald",          4, 120,  87},
    {"Indigo",          67,  56, 202},
    {"Rich Black",      15,  23,  42},
    {"Warm Amber",     217, 119,   6},
    {"Slate Gray",     100, 116, 139},
    {"White",          255, 255, 255}
};

QStringList fontChoices() {
    static QStringList cached;
    if (!cached.isEmpty()) return cached;
    const QStringList pinned = {
        "Noto Sans",
        "Noto Sans Meetei Mayek",
        "Noto Sans Bengali",
        "Noto Sans Devanagari"
    };
    QStringList out = pinned;
    QStringList sys = QFontDatabase::families();
    sys.sort(Qt::CaseInsensitive);
    for (const auto& fam : sys) {
        if (fam.trimmed().isEmpty() || fam.startsWith('@')) continue;
        if (!out.contains(fam, Qt::CaseInsensitive)) {
            out.push_back(fam);
        }
    }
    cached = out;
    return cached;
}

QComboBox* makeFontCombo(QWidget* parent) {
    auto* cb = new QComboBox(parent);
    cb->setEditable(true);
    cb->setInsertPolicy(QComboBox::NoInsert);
    cb->addItems(fontChoices());
    cb->setMaxVisibleItems(20);
    auto* comp = new QCompleter(fontChoices(), cb);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    comp->setFilterMode(Qt::MatchContains);
    cb->setCompleter(comp);
    if (cb->lineEdit()) {
        cb->lineEdit()->setPlaceholderText("Search font…");
    }
    return cb;
}

QComboBox* makeFontSizeCombo(QWidget* parent) {
    auto* cb = new QComboBox(parent);
    cb->setEditable(true);
    cb->setInsertPolicy(QComboBox::NoInsert);
    const QStringList presets = {
        "6","7","8","9","10","11","12","14","16","18","20","22","24",
        "28","32","36","42","48","56","64","72","84","96","120","144"
    };
    cb->addItems(presets);
    cb->setMaxVisibleItems(18);
    cb->setToolTip("Font Size in points (type any number 4–200, or click A- / A+)");
    return cb;
}

void setFontSizeComboText(QComboBox* cb, double pt) {
    if (!cb) return;
    double rounded = std::round(pt);
    QString txt = (std::abs(pt - rounded) < 0.05)
                      ? QString::number(static_cast<int>(rounded))
                      : QString::number(pt, 'f', 1);
    bool wasBlocked = cb->blockSignals(true);
    cb->setCurrentText(txt);
    cb->blockSignals(wasBlocked);
}

double parseFontSizePt(const QString& raw) {
    QString s = raw.trimmed();
    s.remove(QRegularExpression("[^0-9.]"));
    if (s.isEmpty()) return 0.0;
    bool ok = false;
    double val = s.toDouble(&ok);
    if (!ok || val <= 0.0) return 0.0;
    return std::clamp(val, 4.0, 200.0);
}

double effectiveTextFontSizePt(const document::DocObject& obj) {
    auto it = obj.metadata.find("fontSizePt");
    if (it != obj.metadata.end() && !it->second.empty()) {
        try {
            double v = std::stod(it->second);
            if (v > 0.5) return std::clamp(v, 4.0, 200.0);
        } catch (...) {}
    }
    double hMm = document::umToMm(obj.bounds.h);
    return std::clamp(hMm * 0.56 * (72.0 / 25.4), 6.0, 144.0);
}

std::string calPartPrefix(const QString& partKey) {
    if (partKey == "monthTitle")  return "calMonth";
    if (partKey == "subMonth")    return "calSubMonth";
    if (partKey == "weekday")     return "calWeekday";
    if (partKey == "dateNum")     return "calDate";
    if (partKey == "thaban")      return "calThaban";
    if (partKey == "holidayCell") return "calHoliday";
    if (partKey == "legendTitle") return "legTitle";
    if (partKey == "legendBody")  return "legBody";
    return "calMonth";
}

double effectiveCalPartSizePt(const document::DocObject& obj, const QString& partKey) {
    std::string sizeKey = calPartPrefix(partKey) + "SizePt";
    auto it = obj.metadata.find(sizeKey);
    if (it != obj.metadata.end() && !it->second.empty()) {
        try {
            double v = std::stod(it->second);
            if (v > 0.5) return std::clamp(v, 4.0, 120.0);
        } catch (...) {}
    }
    double hMm = document::umToMm(obj.bounds.h);
    constexpr double kPxPerMm = 2.5;
    double oh = std::max(8.0, hMm * kPxPerMm);
    double headerH = std::max(18.0, oh * 0.14);
    double dowH = std::max(20.0, oh * 0.12);
    double bodyH = std::max(10.0, oh - headerH - dowH);
    double cellH = bodyH / 6.0;
    double ow = std::max(8.0, document::umToMm(obj.bounds.w) * kPxPerMm);
    double cellW = ow / 7.0;
    double autoPx = 12.0;
    if (partKey == "monthTitle")       autoPx = std::max(11.0, headerH * 0.56);
    else if (partKey == "subMonth")    autoPx = std::max(8.0, headerH * 0.34);
    else if (partKey == "weekday")     autoPx = std::max(7.0, dowH * 0.36);
    else if (partKey == "dateNum")     autoPx = std::max(8.0, std::min(cellH * 0.42, cellW * 0.34));
    else if (partKey == "thaban")      autoPx = std::max(6.0, cellH * 0.145);
    else if (partKey == "holidayCell") autoPx = std::max(6.0, cellH * 0.14);
    else if (partKey == "legendTitle") autoPx = 9.0;
    else if (partKey == "legendBody")  autoPx = 8.0;
    return std::clamp((autoPx / kPxPerMm) * (72.0 / 25.4), 5.0, 96.0);
}

void populateShapeVariants(QComboBox* cb) {
    cb->addItem("Rectangle", "");
    cb->addItem("Wave Bottom", "wave-bottom");
    cb->addItem("Wave Top", "wave-top");
    cb->addItem("Ribbon Left", "ribbon-left");
    cb->addItem("Ribbon Right", "ribbon-right");
    cb->addItem("Diagonal TL", "diagonal-tl");
    cb->addItem("Diagonal BR", "diagonal-br");
}

void populateClipShapes(QComboBox* cb) {
    cb->addItem("Rectangle", "rect");
    cb->addItem("Circle / Oval", "circle");
    cb->addItem("Rounded", "rounded");
    cb->addItem("Slant Right", "slant-right");
    cb->addItem("Slant Left", "slant-left");
    cb->addItem("Chevron", "chevron");
    cb->addItem("Arch", "arch");
}

void populateGradModes(QComboBox* cb) {
    cb->addItem("No Fade", "none");
    cb->addItem("Top → Bottom", "top-to-bottom");
    cb->addItem("Bottom → Top", "bottom-to-top");
    cb->addItem("Left → Right", "left-to-right");
    cb->addItem("Right → Left", "right-to-left");
    cb->addItem("Vignette", "radial-vignette");
}

int parseMetaIntSafe(const document::DocObject& obj, const std::string& key, int def) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return def;
    try { return std::stoi(it->second); } catch (...) { return def; }
}

double parseMetaDoubleSafe(const document::DocObject& obj, const std::string& key, double def) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return def;
    try { return std::stod(it->second); } catch (...) { return def; }
}

std::string parseMetaStrSafe(const document::DocObject& obj, const std::string& key, const std::string& def = "") {
    auto it = obj.metadata.find(key);
    return (it != obj.metadata.end() && !it->second.empty()) ? it->second : def;
}

bool isTextEditingWidget(QWidget* w) {
    if (!w) return false;
    return qobject_cast<QLineEdit*>(w) != nullptr ||
           qobject_cast<QAbstractSpinBox*>(w) != nullptr ||
           qobject_cast<QTextEdit*>(w) != nullptr ||
           qobject_cast<QPlainTextEdit*>(w) != nullptr;
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Omega Calendar Studio — Wall & Desk Calendar Designer");
    setStyleSheet(darkThemeQss());
    undoStack_.setUndoLimit(100);

    std::string dbErr;
    db_.open(":memory:", dbErr);

    doc_ = document::TemplateFactory::createDocument(
        "wall-monthly-a3-classic", "2027 Manipur Wall Calendar", 2027, 1, 12
    );
    calendar_ = calendar::CalendarService::generate({2027, 1, 12}, {});
    loadBundledManipur2027Datasets();
    loadFogra39Lut();

    auto* autosave = new QTimer(this);
    autosave->setInterval(60000);
    connect(autosave, &QTimer::timeout, this, [this]() {
        if (!currentFilePath_.isEmpty()) {
            std::string err;
            document::OcalArchive::save((currentFilePath_ + ".autosave").toStdString(), doc_, err);
        }
    });
    autosave->start();

    scene_ = new canvas::CalendarScene(this);
    scene_->setBackgroundBrush(QColor("#181818"));
    auto* cview = new canvas::CanvasView(scene_, this);
    view_ = cview;
    view_->setDragMode(QGraphicsView::RubberBandDrag);

    // Mount live mm rulers around CanvasView
    auto* centerWrap = new QWidget(this);
    auto* grid = new QGridLayout(centerWrap);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(0);
    rulerCorner_ = new QLabel("mm", centerWrap);
    rulerCorner_->setAlignment(Qt::AlignCenter);
    rulerCorner_->setFixedSize(24, 22);
    rulerCorner_->setStyleSheet("background-color: #202020; color: #71717a; font-size: 9px; border-right: 1px solid #333333; border-bottom: 1px solid #333333;");
    hRuler_ = new canvas::RulerWidget(canvas::RulerWidget::Orientation::Horizontal, view_, centerWrap);
    vRuler_ = new canvas::RulerWidget(canvas::RulerWidget::Orientation::Vertical, view_, centerWrap);
    grid->addWidget(rulerCorner_, 0, 0);
    grid->addWidget(hRuler_, 0, 1);
    grid->addWidget(vRuler_, 1, 0);
    grid->addWidget(view_, 1, 1);
    setCentralWidget(centerWrap);

    connect(cview, &canvas::CanvasView::viewportTransformed, this, [this]() {
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        if (scene_) scene_->refreshOverlayForViewport();
        updateStatusBar();
    });
    connect(cview, &canvas::CanvasView::imageFileDropped, this, [this](const QString& path, int64_t x, int64_t y) {
        insertImagePath(path, x, y, document::mmToUm(100), document::mmToUm(75));
    });
    connect(cview, &canvas::CanvasView::imageFileDroppedOnObject, this,
            [this](const QString& objectId, const QString& path) {
                replaceImageSlotFromPath(objectId, path);
            });
    connect(cview, &canvas::CanvasView::nudgeRequested, this, [this](double dxMm, double dyMm) {
        if (currentPageIndex_ >= doc_.pages.size() || !scene_) return;
        QStringList ids = scene_->selectedObjectIds();
        if (ids.isEmpty()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        bool movedAny = false;
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (ids.contains(QString::fromStdString(o.id)) && !o.locked) {
                o.bounds.x += document::mmToUm(dxMm);
                o.bounds.y += document::mmToUm(dyMm);
                movedAny = true;
            }
        }
        if (!movedAny) return;
        doc_.invalidateApproval();
        pushDocMutation(ids.size() > 1 ? "Nudge Selection" : "Nudge Object", before);
        refreshCanvas();
        syncPropertiesPanel(ids.first());
    });
    connect(cview, &canvas::CanvasView::deleteRequested, this, &MainWindow::deleteSelectedObject);
    connect(cview, &canvas::CanvasView::duplicateRequested, this, &MainWindow::duplicateSelectedObject);
    connect(cview, &canvas::CanvasView::toolHotkeyRequested, this, [this](int toolIdx) {
        selectTool(static_cast<canvas::CanvasTool>(toolIdx));
    });
    connect(cview, &canvas::CanvasView::zoomFitRequested, this, [this]() {
        fitPage();
        if (scene_) scene_->refreshOverlayForViewport();
    });
    connect(cview, &canvas::CanvasView::zoomActualRequested, this, [this]() {
        if (view_) view_->resetTransform();
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        if (scene_) scene_->refreshOverlayForViewport();
        updateStatusBar();
    });
    connect(cview, &canvas::CanvasView::escapeRequested, this, [this]() {
        if (scene_) scene_->clearSelectionAndModes();
        selectTool(canvas::CanvasTool::Select);
        syncPropertiesPanel("");
    });

    connect(scene_, &canvas::CalendarScene::objectSelected, this, &MainWindow::syncPropertiesPanel);
    connect(scene_, &canvas::CalendarScene::calendarSubPartSelected, this,
            [this](const QString& objId, const QString& subPartKey) {
                if (subPartKey.isEmpty()) return;
                activeCalSubPart_ = subPartKey;
                syncPropertiesPanel(objId);
            });
    connect(scene_, &canvas::CalendarScene::objectMoved, this, [this](const QString& id, int64_t nx, int64_t ny) {
        if (currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (QString::fromStdString(o.id) == id) {
                o.bounds.x = nx;
                o.bounds.y = ny;
                break;
            }
        }
        doc_.invalidateApproval();
        pushDocMutation("Move Object", std::move(before));
        if (pagesList_ && currentPageIndex_ < static_cast<size_t>(pagesList_->count())) {
            pagesList_->item(static_cast<int>(currentPageIndex_))
                ->setIcon(QIcon(renderPageThumbnail(doc_, currentPageIndex_, 64, 48)));
        }
        syncPropertiesPanel(id);
    });
    connect(scene_, &canvas::CalendarScene::objectsMoved, this,
            [this](const QStringList& ids, const QList<QPointF>& newPositionsMm) {
                if (currentPageIndex_ >= doc_.pages.size() || ids.size() != newPositionsMm.size()) return;
                auto before = DocumentLayoutSnapshot::capture(doc_);
                for (int i = 0; i < ids.size(); ++i) {
                    std::string target = ids[i].toStdString();
                    for (auto& o : doc_.pages[currentPageIndex_].objects) {
                        if (o.id == target && !o.locked) {
                            o.bounds.x = document::mmToUm(newPositionsMm[i].x());
                            o.bounds.y = document::mmToUm(newPositionsMm[i].y());
                            break;
                        }
                    }
                }
                doc_.invalidateApproval();
                pushDocMutation("Move Selection", before);
                refreshCanvas();
                if (!ids.isEmpty()) syncPropertiesPanel(ids.first());
            });
    connect(scene_, &canvas::CalendarScene::objectResized, this,
            [this](const QString& id, int64_t nx, int64_t ny, int64_t nw, int64_t nh) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto before = DocumentLayoutSnapshot::capture(doc_);
                for (auto& o : doc_.pages[currentPageIndex_].objects) {
                    if (QString::fromStdString(o.id) == id) {
                        o.bounds = {nx, ny, nw, nh};
                        break;
                    }
                }
                doc_.invalidateApproval();
                pushDocMutation("Resize Object", before);
                refreshCanvas();
                syncPropertiesPanel(id);
            });
    connect(scene_, &canvas::CalendarScene::objectRotated, this,
            [this](const QString& id, double angleDeg) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto before = DocumentLayoutSnapshot::capture(doc_);
                for (auto& o : doc_.pages[currentPageIndex_].objects) {
                    if (QString::fromStdString(o.id) == id) {
                        o.metadata["rotationDeg"] = std::to_string(angleDeg);
                        break;
                    }
                }
                doc_.invalidateApproval();
                pushDocMutation("Rotate Object", before);
                refreshCanvas();
                syncPropertiesPanel(id);
            });
    connect(scene_, &canvas::CalendarScene::objectClonedTo, this,
            [this](const QString& srcId, int64_t newXUm, int64_t newYUm) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto& objs = doc_.pages[currentPageIndex_].objects;
                for (const auto& o : objs) {
                    if (QString::fromStdString(o.id) == srcId) {
                        auto before = DocumentLayoutSnapshot::capture(doc_);
                        document::DocObject copy = o;
                        copy.id += "-clone-" + std::to_string(objs.size() + 1);
                        copy.name += " Copy";
                        copy.bounds.x = newXUm;
                        copy.bounds.y = newYUm;
                        copy.zOrder += 1;
                        std::string newId = copy.id;
                        objs.push_back(std::move(copy));
                        doc_.invalidateApproval();
                        pushDocMutation("Clone Object", before);
                        scene_->selectObjectById(QString::fromStdString(newId));
                        refreshCanvas();
                        syncPropertiesPanel(QString::fromStdString(newId));
                        return;
                    }
                }
            });
    connect(scene_, &canvas::CalendarScene::objectTextEdited, this,
            [this](const QString& id, const QString& newText) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto before = DocumentLayoutSnapshot::capture(doc_);
                for (auto& o : doc_.pages[currentPageIndex_].objects) {
                    if (QString::fromStdString(o.id) == id) {
                        o.text = newText.toStdString();
                        break;
                    }
                }
                doc_.invalidateApproval();
                pushDocMutation("Edit Text", before);
                syncPropertiesPanel(id);
            });
    connect(scene_, &canvas::CalendarScene::imageEditRequested, this,
            [this](const QString& id) { replaceImageById(id); });
    connect(scene_, &canvas::CalendarScene::imageCropChanged, this,
            [this](const QString& id, int cL, int cT, int cR, int cB) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto before = DocumentLayoutSnapshot::capture(doc_);
                for (auto& o : doc_.pages[currentPageIndex_].objects) {
                    if (QString::fromStdString(o.id) == id) {
                        o.metadata["cropLeft"] = std::to_string(cL);
                        o.metadata["cropTop"] = std::to_string(cT);
                        o.metadata["cropRight"] = std::to_string(cR);
                        o.metadata["cropBottom"] = std::to_string(cB);
                        break;
                    }
                }
                doc_.invalidateApproval();
                pushDocMutation("Crop Image", before);
                refreshCanvas();
                syncPropertiesPanel(id);
            });
    connect(scene_, &canvas::CalendarScene::objectContextMenuRequested, this,
            [this](const QString& id, const QPoint& screenPos) {
                QMenu menu(this);
                bool isImage = false;
                bool isText = false;
                if (currentPageIndex_ < doc_.pages.size()) {
                    for (const auto& o : doc_.pages[currentPageIndex_].objects) {
                        if (QString::fromStdString(o.id) == id) {
                            isImage = (o.kind == document::ObjectKind::Image);
                            isText = (o.kind == document::ObjectKind::Text ||
                                      o.kind == document::ObjectKind::VariableText);
                            break;
                        }
                    }
                }
                if (isText) {
                    menu.addAction("Edit Text on Canvas", this, [this, id]() {
                        if (scene_) scene_->beginInlineTextEdit(id);
                    });
                    menu.addAction("Increase Font Size (+2 pt)\tCtrl+Shift+>", this, [this]() { stepFontSize(2); });
                    menu.addAction("Decrease Font Size (-2 pt)\tCtrl+Shift+<", this, [this]() { stepFontSize(-2); });
                    menu.addSeparator();
                }
                if (isImage) {
                    menu.addAction("Replace Photo…", this, [this, id]() { replaceImageById(id); });
                    menu.addAction("Crop / Pan Inside Image\tC", this, [this]() { selectTool(canvas::CanvasTool::Crop); });
                    menu.addSeparator();
                }
                menu.addAction("Copy\tCtrl+C", this, &MainWindow::copySelected);
                menu.addAction("Paste\tCtrl+V", this, &MainWindow::pasteClipboard);
                menu.addAction("Duplicate\tCtrl+J", this, &MainWindow::duplicateSelectedObject);
                menu.addSeparator();
                menu.addAction("Bring Forward\tCtrl+]", this, [this]() { stepLayerOrder(1); });
                menu.addAction("Send Backward\tCtrl+[", this, [this]() { stepLayerOrder(-1); });
                menu.addAction("Bring to Front\tCtrl+Shift+]", this, [this]() { reorderSelected(true); });
                menu.addAction("Send to Back\tCtrl+Shift+[", this, [this]() { reorderSelected(false); });
                menu.addSeparator();
                menu.addAction("Lock / Unlock\tCtrl+L", this, &MainWindow::toggleSelectedLock);
                menu.addAction("Hide / Show\tCtrl+,", this, &MainWindow::toggleSelectedVisibility);
                menu.addAction("Change Color…", this, &MainWindow::pickColorForSelected);
                menu.addSeparator();
                menu.addAction("Delete\tDel", this, &MainWindow::deleteSelectedObject);
                menu.exec(screenPos);
            });
    connect(scene_, &canvas::CalendarScene::createObjectRequested, this,
            [this](int toolIdx, int64_t x, int64_t y, int64_t w, int64_t h) {
                auto tool = static_cast<canvas::CanvasTool>(toolIdx);
                if (tool == canvas::CanvasTool::Rect) insertObject(document::ObjectKind::Rect, x, y, w, h);
                else if (tool == canvas::CanvasTool::Ellipse) insertObject(document::ObjectKind::Ellipse, x, y, w, h);
                else if (tool == canvas::CanvasTool::Text) insertObject(document::ObjectKind::Text, x, y, w, h);
                else if (tool == canvas::CanvasTool::CalendarGrid) insertObject(document::ObjectKind::CalendarGrid, x, y, w, h);
                else if (tool == canvas::CanvasTool::Image) insertImageFromDisk(x, y, w, h);
            });

    setupMenus();
    setupToolRail();
    setupOptionsBar();
    setupDocks();
    refreshPagesList();
    refreshCanvas();
    syncPropertiesPanel("");
    view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
    updateStatusBar();

    qApp->installEventFilter(this);
}

void MainWindow::setupMenus() {
    auto* fileMenu = menuBar()->addMenu("&File");
    fileMenu->addAction("New Calendar Project…", QKeySequence::New, this, &MainWindow::openNewProjectDialog);
    fileMenu->addAction("Open .ocal Project…", QKeySequence::Open, this, [this]() { loadOcal(); });
    fileMenu->addAction("Save .ocal", QKeySequence::Save, this, [this]() { saveOcal(currentFilePath_); });
    fileMenu->addAction("Save .ocal As…", QKeySequence::SaveAs, this, [this]() { saveOcal(""); });
    fileMenu->addSeparator();
    fileMenu->addAction("Print Proof & 2-Up Preview…", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), this, &MainWindow::openPrintProofDialog);
    fileMenu->addAction("Print Studio / Export CMYK PDF…", QKeySequence(Qt::CTRL | Qt::Key_P), this, &MainWindow::openPrintStudio);
    fileMenu->addSeparator();
    fileMenu->addAction("Exit", QKeySequence::Quit, this, &QWidget::close);

    // Non-conflicting labels for keys handled safely in eventFilter when not editing text
    auto* editMenu = menuBar()->addMenu("&Edit");
    editMenu->addAction("Undo\tCtrl+Z", this, [this]() { undoStack_.undo(); });
    editMenu->addAction("Redo\tCtrl+Shift+Z", this, [this]() { undoStack_.redo(); });
    editMenu->addSeparator();
    editMenu->addAction("Cut\tCtrl+X", this, &MainWindow::cutSelected);
    editMenu->addAction("Copy\tCtrl+C", this, &MainWindow::copySelected);
    editMenu->addAction("Paste\tCtrl+V", this, &MainWindow::pasteClipboard);
    editMenu->addAction("Duplicate\tCtrl+J", QKeySequence(Qt::CTRL | Qt::Key_J), this, &MainWindow::duplicateSelectedObject);
    editMenu->addSeparator();
    editMenu->addAction("Select All\tCtrl+A", this, [this]() { if (scene_) scene_->selectAllObjects(); });
    editMenu->addAction("Deselect All", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), this, [this]() {
        if (scene_) scene_->clearSelectionAndModes();
        syncPropertiesPanel("");
    });
    editMenu->addAction("Delete Selected\tDel", this, &MainWindow::deleteSelectedObject);

    auto* layerMenu = menuBar()->addMenu("&Layer");
    layerMenu->addAction("Insert Rectangle", this, [this]() {
        insertObject(document::ObjectKind::Rect, document::mmToUm(20), document::mmToUm(30), document::mmToUm(80), document::mmToUm(40));
    });
    layerMenu->addAction("Insert Ellipse", this, [this]() {
        insertObject(document::ObjectKind::Ellipse, document::mmToUm(30), document::mmToUm(30), document::mmToUm(50), document::mmToUm(50));
    });
    layerMenu->addAction("Insert Text Box", this, [this]() {
        insertObject(document::ObjectKind::Text, document::mmToUm(20), document::mmToUm(20), document::mmToUm(90), document::mmToUm(16));
    });
    layerMenu->addAction("Insert Image…", this, [this]() {
        insertImageFromDisk(document::mmToUm(20), document::mmToUm(40), document::mmToUm(120), document::mmToUm(80));
    });
    layerMenu->addAction("Insert Holiday Legend", this, [this]() {
        insertObject(document::ObjectKind::Legend, document::mmToUm(10), document::mmToUm(320), document::mmToUm(120), document::mmToUm(40));
    });
    layerMenu->addSeparator();
    layerMenu->addAction("Bring Forward", QKeySequence(Qt::CTRL | Qt::Key_BracketRight), this, [this]() { stepLayerOrder(1); });
    layerMenu->addAction("Send Backward", QKeySequence(Qt::CTRL | Qt::Key_BracketLeft), this, [this]() { stepLayerOrder(-1); });
    layerMenu->addAction("Bring to Front", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight), this, [this]() { reorderSelected(true); });
    layerMenu->addAction("Send to Back", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft), this, [this]() { reorderSelected(false); });
    layerMenu->addSeparator();
    layerMenu->addAction("Lock / Unlock", QKeySequence(Qt::CTRL | Qt::Key_L), this, &MainWindow::toggleSelectedLock);
    layerMenu->addAction("Hide / Show", QKeySequence(Qt::CTRL | Qt::Key_Comma), this, &MainWindow::toggleSelectedVisibility);

    auto* typeMenu = menuBar()->addMenu("&Type");
    typeMenu->addAction("Increase Font Size (+2 pt)", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Greater), this, [this]() { stepFontSize(2); });
    typeMenu->addAction("Decrease Font Size (-2 pt)", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Less), this, [this]() { stepFontSize(-2); });
    typeMenu->addSeparator();
    typeMenu->addAction("Toggle Bold\tCtrl+B", this, &MainWindow::toggleTextBold);
    typeMenu->addAction("Toggle Italic\tCtrl+I", this, &MainWindow::toggleTextItalic);
    typeMenu->addAction("Toggle Underline\tCtrl+U", this, &MainWindow::toggleTextUnderline);
    typeMenu->addAction("Toggle Strikethrough", this, &MainWindow::toggleTextStrike);
    typeMenu->addAction("Toggle ALL CAPS", this, &MainWindow::toggleTextUppercase);
    typeMenu->addSeparator();
    typeMenu->addAction("Align Left", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), this, [this]() { setTextAlign("left"); });
    typeMenu->addAction("Align Center", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this, [this]() { setTextAlign("center"); });
    typeMenu->addAction("Align Right", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), this, [this]() { setTextAlign("right"); });
    typeMenu->addSeparator();
    auto* scriptMenu = typeMenu->addMenu("Script Converter (MayekScript)");
    scriptMenu->addAction("Convert Selected: Bengali → Meitei Mayek", this, [this]() { convertSelectedTextScript("mayek"); });
    scriptMenu->addAction("Convert Selected: Meitei Mayek → বাংলা", this, [this]() { convertSelectedTextScript("bengali"); });
    scriptMenu->addAction("Convert Selected: Latin → Meitei Mayek", this, [this]() { convertSelectedTextScript("latin"); });
    scriptMenu->addAction("Swap Scripts in Selected (বাংলা ↔ Mayek)", this, [this]() { convertSelectedTextScript("swap"); });
    scriptMenu->addSeparator();
    scriptMenu->addAction("Swap All Text on Page (বাংলা ↔ Mayek)", this, &MainWindow::convertAllPageTextScripts);

    auto* dataMenu = menuBar()->addMenu("&Data");
    dataMenu->addAction("Holiday CSV Manager…", this, [this]() { openDatasetManager(datasets::DatasetKind::Holiday); });
    dataMenu->addAction("Manipuri Thaban CSV Manager…", this, [this]() { openDatasetManager(datasets::DatasetKind::Thaban); });
    dataMenu->addAction("Language & Numerals Manager…", this, &MainWindow::openLanguageDialog);
    dataMenu->addAction("Bulk Client Branding…", this, &MainWindow::openBatchDialog);

    auto* viewMenu = menuBar()->addMenu("&View");
    viewMenu->addAction("Zoom In", QKeySequence::ZoomIn, this, [this]() {
        view_->scale(1.2, 1.2);
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        updateStatusBar();
    });
    viewMenu->addAction("Zoom Out", QKeySequence::ZoomOut, this, [this]() {
        view_->scale(1.0 / 1.2, 1.0 / 1.2);
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        updateStatusBar();
    });
    viewMenu->addAction("Fit Page to Window", QKeySequence(Qt::CTRL | Qt::Key_0), this, &MainWindow::fitPage);
    viewMenu->addAction("Actual Size (100%)", QKeySequence(Qt::CTRL | Qt::Key_1), this, [this]() {
        view_->resetTransform();
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        updateStatusBar();
    });
    viewMenu->addSeparator();
    softProofAct_ = viewMenu->addAction("CMYK Soft Proof (FOGRA39L)");
    softProofAct_->setCheckable(true);
    softProofAct_->setChecked(softProofCmyk_);
    softProofAct_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Y));
    connect(softProofAct_, &QAction::triggered, this, &MainWindow::toggleSoftProofCmyk);
    viewMenu->addSeparator();
    viewMenu->addAction("Toggle Rulers", QKeySequence(Qt::CTRL | Qt::Key_R), this, &MainWindow::toggleRulers);
    viewMenu->addAction("Toggle Column & Center Guides", QKeySequence(Qt::CTRL | Qt::Key_Semicolon), this, &MainWindow::toggleGuides);
    viewMenu->addAction("Toggle Snap Grid", QKeySequence(Qt::CTRL | Qt::Key_Apostrophe), this, &MainWindow::toggleGrid);
    viewMenu->addAction("Toggle All Guides & Marks (Extras)", QKeySequence(Qt::CTRL | Qt::Key_H), this, &MainWindow::toggleExtras);
    viewMenu->addSeparator();
    viewMenu->addAction("Focus Properties Panel", QKeySequence(Qt::Key_F6), this, [this]() {
        if (rightDock_) { rightDock_->show(); rightDock_->raise(); }
        if (rightTabs_) rightTabs_->setCurrentIndex(0);
    });
    viewMenu->addAction("Focus Layers Panel", QKeySequence(Qt::Key_F7), this, [this]() {
        if (rightDock_) { rightDock_->show(); rightDock_->raise(); }
        if (layersList_) layersList_->setFocus();
    });
    viewMenu->addAction("Hide / Show Panels\tTab", this, &MainWindow::togglePanels);
    viewMenu->addSeparator();
    viewMenu->addAction("Toggle Dark / Light Theme", this, &MainWindow::toggleDarkTheme);

    auto* prodMenu = menuBar()->addMenu("&Production");
    prodMenu->addAction("Print Proof & 2-Up Preview…", this, &MainWindow::openPrintProofDialog);
    prodMenu->addAction("Print Studio & Prepress…", this, &MainWindow::openPrintStudio);
    prodMenu->addAction("Quick Preflight Audit", this, [this]() {
        auto rep = preflight::PreflightService::check(doc_, calendar_);
        QMessageBox::information(this, "Preflight Audit",
            QString("Blocking errors: %1\nWarnings: %2").arg(rep.errorCount()).arg(rep.warningCount()));
    });

    auto* helpMenu = menuBar()->addMenu("&Help");
    helpMenu->addAction("Keyboard Shortcuts…", QKeySequence(Qt::Key_F1), this, &MainWindow::openShortcutsDialog);
}

void MainWindow::setupToolRail() {
    QColor ic = darkTheme_ ? QColor("#e5e7eb") : QColor("#1e293b");
    toolsBar_ = addToolBar("Tools");
    toolsBar_->setObjectName("toolRail");
    toolsBar_->setMovable(false);
    toolsBar_->setFloatable(false);
    toolsBar_->setOrientation(Qt::Vertical);
    toolsBar_->setIconSize(QSize(20, 20));
    toolsBar_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolsBar_->setFixedWidth(44);
    addToolBar(Qt::LeftToolBarArea, toolsBar_);

    auto* grp = new QActionGroup(this);
    grp->setExclusive(true);

    auto addTool = [&](const char* iconName, const char* tip, canvas::CanvasTool tool, bool checked = false) {
        auto* a = toolsBar_->addAction(makeIcon(iconName, ic, 20), "");
        a->setToolTip(tip);
        a->setCheckable(true);
        a->setChecked(checked);
        grp->addAction(a);
        toolActions_.insert(static_cast<int>(tool), a);
        connect(a, &QAction::triggered, this, [this, tool]() { selectTool(tool); });
    };

    addTool("select",    "Move / Select / Transform (V)", canvas::CanvasTool::Select, true);
    addTool("text",      "Type Tool — click text to edit, drag to create (T)", canvas::CanvasTool::Text);
    addTool("rect",      "Rectangle Tool (U / R)", canvas::CanvasTool::Rect);
    addTool("ellipse",   "Ellipse / Badge Tool (E)", canvas::CanvasTool::Ellipse);
    addTool("image",     "Image Frame Tool (I)", canvas::CanvasTool::Image);
    addTool("crop",      "Crop / Pan Inside Image (C)", canvas::CanvasTool::Crop);
    addTool("grid",      "Calendar Grid Tool (G)", canvas::CanvasTool::CalendarGrid);
    toolsBar_->addSeparator();
    addTool("hand",      "Hand / Pan Canvas (H or hold Space)", canvas::CanvasTool::Hand);
    addTool("zoom_tool", "Zoom Tool — click to zoom in, Alt+click out (Z)", canvas::CanvasTool::Zoom);

    toolsBar_->addSeparator();
    auto* spacer = new QWidget(toolsBar_);
    spacer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    toolsBar_->addWidget(spacer);

    toolColorSwatch_ = new QPushButton(toolsBar_);
    toolColorSwatch_->setObjectName("swatchChip");
    toolColorSwatch_->setFixedSize(28, 28);
    toolColorSwatch_->setToolTip("Selected Object Fill Color (click to change)");
    toolColorSwatch_->setStyleSheet("background-color: #1e3a8a; border: 2px solid #e5e7eb; border-radius: 4px;");
    connect(toolColorSwatch_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);
    auto* swWrap = new QWidget(toolsBar_);
    auto* swLay = new QHBoxLayout(swWrap);
    swLay->setContentsMargins(0, 4, 0, 6);
    swLay->setAlignment(Qt::AlignCenter);
    swLay->addWidget(toolColorSwatch_);
    toolsBar_->addWidget(swWrap);
}

void MainWindow::setupOptionsBar() {
    QColor ic = darkTheme_ ? QColor("#e5e7eb") : QColor("#1e293b");
    optionsBar_ = addToolBar("Options");
    optionsBar_->setObjectName("optionsBar");
    optionsBar_->setMovable(false);
    optionsBar_->setFloatable(false);
    optionsBar_->setIconSize(QSize(16, 16));
    addToolBar(Qt::TopToolBarArea, optionsBar_);

    auto addIconAct = [&](const char* iconName, const char* tip, auto fn) {
        auto* a = optionsBar_->addAction(makeIcon(iconName, ic, 16), "");
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };

    // Left cluster: File + Undo/Redo
    addIconAct("new",  "New Project (Ctrl+N)", [this]() { openNewProjectDialog(); });
    addIconAct("open", "Open .ocal Project (Ctrl+O)", [this]() { loadOcal(); });
    addIconAct("save", "Save Project (Ctrl+S)", [this]() { saveOcal(currentFilePath_); });
    optionsBar_->addSeparator();
    addIconAct("undo", "Undo (Ctrl+Z)", [this]() { undoStack_.undo(); });
    addIconAct("redo", "Redo (Ctrl+Shift+Z)", [this]() { undoStack_.redo(); });
    optionsBar_->addSeparator();

    // Center cluster: Photoshop-style Contextual Options Bar
    ctxOptionsStack_ = new QStackedWidget(optionsBar_);
    ctxOptionsStack_->setObjectName("ctxBar");
    ctxOptionsStack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    ctxOptionsStack_->setMaximumHeight(32);

    auto makeCtxPage = [&](QHBoxLayout*& outLay) {
        auto* w = new QWidget(ctxOptionsStack_);
        w->setObjectName("ctxBar");
        outLay = new QHBoxLayout(w);
        outLay->setContentsMargins(4, 0, 4, 0);
        outLay->setSpacing(5);
        ctxOptionsStack_->addWidget(w);
        return w;
    };

    // Index 0: Page / Nothing Selected
    {
        QHBoxLayout* l = nullptr;
        auto* p0 = makeCtxPage(l);
        auto* tag = new QLabel("Page:", p0);
        tag->setObjectName("sectionHdr");
        l->addWidget(tag);
        ctxGuideToggle_ = new QToolButton(p0);
        ctxGuideToggle_->setObjectName("ctxToggle");
        ctxGuideToggle_->setText("Guides");
        ctxGuideToggle_->setCheckable(true);
        ctxGuideToggle_->setToolTip("Show column & center guides (Ctrl+;)");
        connect(ctxGuideToggle_, &QToolButton::clicked, this, &MainWindow::toggleGuides);
        ctxGridToggle_ = new QToolButton(p0);
        ctxGridToggle_->setObjectName("ctxToggle");
        ctxGridToggle_->setText("Grid");
        ctxGridToggle_->setCheckable(true);
        ctxGridToggle_->setToolTip("Show 10mm snap grid (Ctrl+')");
        connect(ctxGridToggle_, &QToolButton::clicked, this, &MainWindow::toggleGrid);
        ctxBleedToggle_ = new QToolButton(p0);
        ctxBleedToggle_->setObjectName("ctxToggle");
        ctxBleedToggle_->setText("Bleed");
        ctxBleedToggle_->setCheckable(true);
        ctxBleedToggle_->setChecked(showBleed_);
        ctxBleedToggle_->setToolTip("Show bleed & safe box");
        connect(ctxBleedToggle_, &QToolButton::clicked, this, [this](bool v) {
            showBleed_ = v; showSafe_ = v;
            if (gdBleed_) gdBleed_->setChecked(v);
            if (gdSafe_) gdSafe_->setChecked(v);
            if (emptyBleedChk_) emptyBleedChk_->setChecked(v);
            refreshCanvas();
        });
        l->addWidget(ctxGuideToggle_);
        l->addWidget(ctxGridToggle_);
        l->addWidget(ctxBleedToggle_);
        l->addSpacing(8);
        auto* holBtn = new QToolButton(p0);
        holBtn->setIcon(makeIcon("holidays", ic, 15));
        holBtn->setText("Holidays");
        holBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(holBtn, &QToolButton::clicked, this, [this]() { openDatasetManager(datasets::DatasetKind::Holiday); });
        auto* thBtn = new QToolButton(p0);
        thBtn->setIcon(makeIcon("thaban", ic, 15));
        thBtn->setText("Thaban");
        thBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(thBtn, &QToolButton::clicked, this, [this]() { openDatasetManager(datasets::DatasetKind::Thaban); });
        auto* batBtn = new QToolButton(p0);
        batBtn->setIcon(makeIcon("batch", ic, 15));
        batBtn->setText("Batch");
        batBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(batBtn, &QToolButton::clicked, this, &MainWindow::openBatchDialog);
        l->addWidget(holBtn);
        l->addWidget(thBtn);
        l->addWidget(batBtn);
        l->addStretch(1);
    }

    // Index 1: Text / VariableText Selected (or Type Tool defaults)
    {
        QHBoxLayout* l = nullptr;
        auto* p1 = makeCtxPage(l);
        ctxFont_ = makeFontCombo(p1);
        ctxFont_->setFixedWidth(132);
        ctxFont_->setToolTip("Font Family (type to search all installed fonts)");
        auto commitCtxFont = [this]() {
            if (updatingProps_) return;
            QString fam = ctxFont_->currentText().trimmed();
            if (fam.isEmpty()) return;
            setActiveFontFamily(fam);
        };
        connect(ctxFont_, &QComboBox::textActivated, this, [commitCtxFont](const QString&) { commitCtxFont(); });
        connect(ctxFont_->lineEdit(), &QLineEdit::editingFinished, this, commitCtxFont);

        auto* decBtn = new QToolButton(p1);
        decBtn->setObjectName("ctxToggle");
        decBtn->setText("A-");
        decBtn->setFocusPolicy(Qt::NoFocus);
        decBtn->setToolTip("Decrease Font Size (Ctrl+Shift+<)");
        connect(decBtn, &QToolButton::clicked, this, [this]() { stepFontSize(-2); });

        ctxFontSize_ = makeFontSizeCombo(p1);
        ctxFontSize_->setFixedWidth(64);
        auto commitCtxSize = [this]() {
            if (updatingProps_) return;
            double pt = parseFontSizePt(ctxFontSize_->currentText());
            if (pt <= 0.5) return;
            setActiveTextSizePt(pt);
        };
        connect(ctxFontSize_, &QComboBox::textActivated, this, [commitCtxSize](const QString&) { commitCtxSize(); });
        connect(ctxFontSize_->lineEdit(), &QLineEdit::editingFinished, this, commitCtxSize);

        auto* incBtn = new QToolButton(p1);
        incBtn->setObjectName("ctxToggle");
        incBtn->setText("A+");
        incBtn->setFocusPolicy(Qt::NoFocus);
        incBtn->setToolTip("Increase Font Size (Ctrl+Shift+>)");
        connect(incBtn, &QToolButton::clicked, this, [this]() { stepFontSize(2); });

        ctxBold_ = new QToolButton(p1);
        ctxBold_->setObjectName("ctxToggle");
        ctxBold_->setIcon(makeIcon("bold", ic, 15));
        ctxBold_->setCheckable(true);
        ctxBold_->setFocusPolicy(Qt::NoFocus);
        ctxBold_->setToolTip("Bold (Ctrl+B)");
        connect(ctxBold_, &QToolButton::clicked, this, &MainWindow::toggleTextBold);

        ctxItalic_ = new QToolButton(p1);
        ctxItalic_->setObjectName("ctxToggle");
        ctxItalic_->setIcon(makeIcon("italic", ic, 15));
        ctxItalic_->setCheckable(true);
        ctxItalic_->setFocusPolicy(Qt::NoFocus);
        ctxItalic_->setToolTip("Italic (Ctrl+I)");
        connect(ctxItalic_, &QToolButton::clicked, this, &MainWindow::toggleTextItalic);

        ctxUnderline_ = new QToolButton(p1);
        ctxUnderline_->setObjectName("ctxToggle");
        ctxUnderline_->setIcon(makeIcon("underline", ic, 15));
        ctxUnderline_->setCheckable(true);
        ctxUnderline_->setFocusPolicy(Qt::NoFocus);
        ctxUnderline_->setToolTip("Underline (Ctrl+U)");
        connect(ctxUnderline_, &QToolButton::clicked, this, &MainWindow::toggleTextUnderline);

        ctxUpper_ = new QToolButton(p1);
        ctxUpper_->setObjectName("ctxToggle");
        ctxUpper_->setIcon(makeIcon("caps", ic, 15));
        ctxUpper_->setCheckable(true);
        ctxUpper_->setFocusPolicy(Qt::NoFocus);
        ctxUpper_->setToolTip("ALL CAPS");
        connect(ctxUpper_, &QToolButton::clicked, this, &MainWindow::toggleTextUppercase);

        ctxAlignL_ = new QToolButton(p1);
        ctxAlignL_->setObjectName("ctxToggle");
        ctxAlignL_->setIcon(makeIcon("text_l", ic, 15));
        ctxAlignL_->setCheckable(true);
        ctxAlignL_->setFocusPolicy(Qt::NoFocus);
        ctxAlignL_->setToolTip("Align Left (Ctrl+Shift+L)");
        connect(ctxAlignL_, &QToolButton::clicked, this, [this]() { setTextAlign("left"); });

        ctxAlignC_ = new QToolButton(p1);
        ctxAlignC_->setObjectName("ctxToggle");
        ctxAlignC_->setIcon(makeIcon("text_c", ic, 15));
        ctxAlignC_->setCheckable(true);
        ctxAlignC_->setFocusPolicy(Qt::NoFocus);
        ctxAlignC_->setToolTip("Align Center (Ctrl+Shift+C)");
        connect(ctxAlignC_, &QToolButton::clicked, this, [this]() { setTextAlign("center"); });

        ctxAlignR_ = new QToolButton(p1);
        ctxAlignR_->setObjectName("ctxToggle");
        ctxAlignR_->setIcon(makeIcon("text_r", ic, 15));
        ctxAlignR_->setCheckable(true);
        ctxAlignR_->setFocusPolicy(Qt::NoFocus);
        ctxAlignR_->setToolTip("Align Right (Ctrl+Shift+R)");
        connect(ctxAlignR_, &QToolButton::clicked, this, [this]() { setTextAlign("right"); });

        ctxAlignJ_ = new QToolButton(p1);
        ctxAlignJ_->setObjectName("ctxToggle");
        ctxAlignJ_->setText("J");
        ctxAlignJ_->setCheckable(true);
        ctxAlignJ_->setFocusPolicy(Qt::NoFocus);
        ctxAlignJ_->setToolTip("Justify Paragraph (Ctrl+Shift+J)");
        connect(ctxAlignJ_, &QToolButton::clicked, this, [this]() { setTextAlign("justify"); });

        ctxTextColor_ = new QPushButton(p1);
        ctxTextColor_->setObjectName("swatchChip");
        ctxTextColor_->setFixedSize(24, 22);
        ctxTextColor_->setFocusPolicy(Qt::NoFocus);
        ctxTextColor_->setToolTip("Font Color (works on whole box or selected words)");
        connect(ctxTextColor_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);

        ctxTextRot_ = new QDoubleSpinBox(p1);
        ctxTextRot_->setRange(-180.0, 180.0);
        ctxTextRot_->setSingleStep(5.0);
        ctxTextRot_->setDecimals(0);
        ctxTextRot_->setSuffix("°");
        ctxTextRot_->setFixedWidth(54);
        ctxTextRot_->setKeyboardTracking(false);
        ctxTextRot_->setToolTip("Rotate Text (°)");
        connect(ctxTextRot_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double deg) {
            if (updatingProps_) return;
            setSelectedObjectRotationDeg(deg);
        });

        ctxWarp_ = new QComboBox(p1);
        ctxWarp_->setFixedWidth(88);
        ctxWarp_->setFocusPolicy(Qt::NoFocus);
        ctxWarp_->setToolTip("Photoshop Text Warp (T⌒)");
        ctxWarp_->addItem("Warp:Off", "none");
        ctxWarp_->addItem("Arc", "arc");
        ctxWarp_->addItem("Arch", "arch");
        ctxWarp_->addItem("Flag", "flag");
        ctxWarp_->addItem("Wave", "wave");
        ctxWarp_->addItem("Rise", "rise");
        connect(ctxWarp_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (updatingProps_) return;
            QString wm = ctxWarp_->currentData().toString();
            double curBend = 0.0;
            if (auto* obj = findSelectedObject()) curBend = parseMetaDoubleSafe(*obj, "textWarpBend", 0.0);
            setTextWarp(wm, wm == "none" ? 0.0 : (std::abs(curBend) < 0.5 ? 20.0 : curBend));
        });

        ctxOutline_ = new QToolButton(p1);
        ctxOutline_->setObjectName("ctxToggle");
        ctxOutline_->setText("Outline");
        ctxOutline_->setCheckable(true);
        ctxOutline_->setFocusPolicy(Qt::NoFocus);
        ctxOutline_->setToolTip("Toggle text outline");
        connect(ctxOutline_, &QToolButton::clicked, this, [this](bool v) {
            if (updatingProps_) return;
            if (scene_) scene_->commitActiveInlineTextEdit();
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            if (v) {
                if (obj->metadata["textStrokeColor"].empty()) obj->metadata["textStrokeColor"] = "#FFFFFF";
                if (parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.0) <= 0.05) obj->metadata["textStrokeWidthMm"] = "0.7";
            } else {
                obj->metadata.erase("textStrokeColor");
                obj->metadata.erase("textStrokeWidthMm");
            }
            doc_.invalidateApproval();
            pushDocMutation("Toggle Text Outline", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });

        ctxShadow_ = new QToolButton(p1);
        ctxShadow_->setObjectName("ctxToggle");
        ctxShadow_->setText("Shadow");
        ctxShadow_->setCheckable(true);
        ctxShadow_->setFocusPolicy(Qt::NoFocus);
        ctxShadow_->setToolTip("Toggle drop shadow");
        connect(ctxShadow_, &QToolButton::clicked, this, [this](bool v) {
            if (updatingProps_) return;
            if (scene_) scene_->commitActiveInlineTextEdit();
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            if (v) {
                if (obj->metadata["textShadowColor"].empty()) obj->metadata["textShadowColor"] = "#0F172A";
                if (parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.0) <= 0.05) obj->metadata["textShadowOffsetMm"] = "0.8";
            } else {
                obj->metadata.erase("textShadowColor");
                obj->metadata.erase("textShadowOffsetMm");
            }
            doc_.invalidateApproval();
            pushDocMutation("Toggle Text Shadow", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });

        l->addWidget(ctxFont_);
        l->addWidget(decBtn);
        l->addWidget(ctxFontSize_);
        l->addWidget(incBtn);
        l->addWidget(ctxBold_);
        l->addWidget(ctxItalic_);
        l->addWidget(ctxUnderline_);
        l->addWidget(ctxUpper_);
        l->addWidget(ctxAlignL_);
        l->addWidget(ctxAlignC_);
        l->addWidget(ctxAlignR_);
        l->addWidget(ctxAlignJ_);
        l->addWidget(ctxTextColor_);
        l->addWidget(ctxTextRot_);
        l->addWidget(ctxWarp_);
        l->addWidget(ctxOutline_);
        l->addWidget(ctxShadow_);
        l->addStretch(1);
    }

    // Index 2: Image Selected
    {
        QHBoxLayout* l = nullptr;
        auto* p2 = makeCtxPage(l);
        auto* repBtn = new QPushButton("Replace Photo…", p2);
        repBtn->setFixedHeight(24);
        connect(repBtn, &QPushButton::clicked, this, [this]() {
            if (auto* obj = findSelectedObject()) replaceImageById(QString::fromStdString(obj->id));
        });
        ctxCropBtn_ = new QToolButton(p2);
        ctxCropBtn_->setObjectName("ctxToggle");
        ctxCropBtn_->setIcon(makeIcon("crop", ic, 15));
        ctxCropBtn_->setText("Crop");
        ctxCropBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        ctxCropBtn_->setToolTip("Crop / pan inside image (C)");
        connect(ctxCropBtn_, &QToolButton::clicked, this, [this]() {
            if (scene_ && !scene_->enterCropModeForSelected()) {
                selectTool(canvas::CanvasTool::Crop);
            }
        });
        ctxClipShape_ = new QComboBox(p2);
        populateClipShapes(ctxClipShape_);
        ctxClipShape_->setFixedWidth(104);
        ctxClipShape_->setToolTip("Image Mask Shape");
        connect(ctxClipShape_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (updatingProps_ || idx < 0) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->metadata["clipShape"] = ctxClipShape_->currentData().toString().toStdString();
            pushDocMutation("Change Clip Mask", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });
        ctxGradMode_ = new QComboBox(p2);
        populateGradModes(ctxGradMode_);
        ctxGradMode_->setFixedWidth(108);
        ctxGradMode_->setToolTip("Gradient Opacity Fade");
        connect(ctxGradMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (updatingProps_ || idx < 0) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->metadata["gradientMask"] = ctxGradMode_->currentData().toString().toStdString();
            pushDocMutation("Change Gradient Fade", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });
        ctxImgOpacity_ = new QSpinBox(p2);
        ctxImgOpacity_->setRange(5, 100);
        ctxImgOpacity_->setSuffix("%");
        ctxImgOpacity_->setFixedWidth(64);
        ctxImgOpacity_->setKeyboardTracking(false);
        ctxImgOpacity_->setToolTip("Opacity (keys 1-9, 0)");
        connect(ctxImgOpacity_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int pct) {
            if (!updatingProps_) setSelectedOpacityPct(pct);
        });

        l->addWidget(repBtn);
        l->addWidget(ctxCropBtn_);
        l->addWidget(new QLabel("Mask:", p2));
        l->addWidget(ctxClipShape_);
        l->addWidget(new QLabel("Fade:", p2));
        l->addWidget(ctxGradMode_);
        l->addWidget(new QLabel("Opacity:", p2));
        l->addWidget(ctxImgOpacity_);
        l->addStretch(1);
    }

    // Index 3: Shape (Rect / Ellipse)
    {
        QHBoxLayout* l = nullptr;
        auto* p3 = makeCtxPage(l);
        ctxShapeColor_ = new QPushButton(p3);
        ctxShapeColor_->setObjectName("swatchChip");
        ctxShapeColor_->setFixedSize(26, 22);
        ctxShapeColor_->setToolTip("Fill Color");
        connect(ctxShapeColor_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);

        ctxShapeVariant_ = new QComboBox(p3);
        populateShapeVariants(ctxShapeVariant_);
        ctxShapeVariant_->setFixedWidth(108);
        ctxShapeVariant_->setToolTip("Decorative Shape Style");
        connect(ctxShapeVariant_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (updatingProps_ || idx < 0) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->metadata["shapeVariant"] = ctxShapeVariant_->currentData().toString().toStdString();
            pushDocMutation("Change Shape Style", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });

        ctxShapeOpacity_ = new QSpinBox(p3);
        ctxShapeOpacity_->setRange(5, 100);
        ctxShapeOpacity_->setSuffix("%");
        ctxShapeOpacity_->setFixedWidth(64);
        ctxShapeOpacity_->setKeyboardTracking(false);
        connect(ctxShapeOpacity_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int pct) {
            if (!updatingProps_) setSelectedOpacityPct(pct);
        });

        auto* fwdBtn = new QToolButton(p3);
        fwdBtn->setIcon(makeIcon("step_fwd", ic, 15));
        fwdBtn->setText("Forward");
        fwdBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        fwdBtn->setToolTip("Bring Forward (Ctrl+])");
        connect(fwdBtn, &QToolButton::clicked, this, [this]() { stepLayerOrder(1); });

        auto* bckBtn = new QToolButton(p3);
        bckBtn->setIcon(makeIcon("step_back", ic, 15));
        bckBtn->setText("Back");
        bckBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        bckBtn->setToolTip("Send Backward (Ctrl+[)");
        connect(bckBtn, &QToolButton::clicked, this, [this]() { stepLayerOrder(-1); });

        ctxShapeLock_ = new QToolButton(p3);
        ctxShapeLock_->setObjectName("ctxToggle");
        ctxShapeLock_->setIcon(makeIcon("lock", ic, 15));
        ctxShapeLock_->setText("Lock");
        ctxShapeLock_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        ctxShapeLock_->setCheckable(true);
        ctxShapeLock_->setToolTip("Lock / Unlock (Ctrl+L)");
        connect(ctxShapeLock_, &QToolButton::clicked, this, &MainWindow::toggleSelectedLock);

        l->addWidget(new QLabel("Fill:", p3));
        l->addWidget(ctxShapeColor_);
        l->addWidget(ctxShapeVariant_);
        l->addWidget(new QLabel("Opacity:", p3));
        l->addWidget(ctxShapeOpacity_);
        l->addWidget(fwdBtn);
        l->addWidget(bckBtn);
        l->addWidget(ctxShapeLock_);
        l->addStretch(1);
    }

    // Index 4: CalendarGrid / Legend
    {
        QHBoxLayout* l = nullptr;
        auto* p4 = makeCtxPage(l);

        ctxCalPart_ = new QComboBox(p4);
        ctxCalPart_->setFixedWidth(116);
        ctxCalPart_->setToolTip("Select which calendar or legend text element to style (or click directly on the canvas)");
        populateCalPartCombo(ctxCalPart_, false);
        connect(ctxCalPart_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (updatingProps_ || idx < 0) return;
            activeCalSubPart_ = ctxCalPart_->currentData().toString();
            if (auto* obj = findSelectedObject()) {
                if (scene_) scene_->setActiveSubPart(QString::fromStdString(obj->id), activeCalSubPart_);
                syncPropertiesPanel(QString::fromStdString(obj->id));
            }
        });

        ctxCalFont_ = makeFontCombo(p4);
        ctxCalFont_->setFixedWidth(128);
        ctxCalFont_->setToolTip("Font Family for selected calendar/legend text");
        auto commitCalCtxFont = [this]() {
            if (updatingProps_) return;
            QString fam = ctxCalFont_->currentText().trimmed();
            if (fam.isEmpty()) return;
            auto* obj = findSelectedObject();
            if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
            std::string key = calPartPrefix(activeCalSubPart_) + "Font";
            if (QString::fromStdString(parseMetaStrSafe(*obj, key)) == fam) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->metadata[key] = fam.toStdString();
            doc_.invalidateApproval();
            pushDocMutation("Calendar Font", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        };
        connect(ctxCalFont_, &QComboBox::textActivated, this, [commitCalCtxFont](const QString&) { commitCalCtxFont(); });
        connect(ctxCalFont_->lineEdit(), &QLineEdit::editingFinished, this, commitCalCtxFont);

        auto* cDec = new QToolButton(p4);
        cDec->setObjectName("ctxToggle");
        cDec->setText("A-");
        cDec->setFocusPolicy(Qt::NoFocus);
        cDec->setToolTip("Decrease Size (-2 pt)");
        connect(cDec, &QToolButton::clicked, this, [this]() { stepFontSize(-2); });

        ctxCalFontSize_ = makeFontSizeCombo(p4);
        ctxCalFontSize_->setFixedWidth(60);
        auto commitCalCtxSize = [this]() {
            if (updatingProps_) return;
            double pt = parseFontSizePt(ctxCalFontSize_->currentText());
            if (pt <= 0.5) return;
            setActiveCalPartSizePt(pt);
        };
        connect(ctxCalFontSize_, &QComboBox::textActivated, this, [commitCalCtxSize](const QString&) { commitCalCtxSize(); });
        connect(ctxCalFontSize_->lineEdit(), &QLineEdit::editingFinished, this, commitCalCtxSize);

        auto* cInc = new QToolButton(p4);
        cInc->setObjectName("ctxToggle");
        cInc->setText("A+");
        cInc->setFocusPolicy(Qt::NoFocus);
        cInc->setToolTip("Increase Size (+2 pt)");
        connect(cInc, &QToolButton::clicked, this, [this]() { stepFontSize(2); });

        ctxCalBold_ = new QToolButton(p4);
        ctxCalBold_->setObjectName("ctxToggle");
        ctxCalBold_->setIcon(makeIcon("bold", ic, 15));
        ctxCalBold_->setCheckable(true);
        ctxCalBold_->setFocusPolicy(Qt::NoFocus);
        ctxCalBold_->setToolTip("Bold (Ctrl+B)");
        connect(ctxCalBold_, &QToolButton::clicked, this, &MainWindow::toggleTextBold);

        ctxCalItalic_ = new QToolButton(p4);
        ctxCalItalic_->setObjectName("ctxToggle");
        ctxCalItalic_->setIcon(makeIcon("italic", ic, 15));
        ctxCalItalic_->setCheckable(true);
        ctxCalItalic_->setFocusPolicy(Qt::NoFocus);
        ctxCalItalic_->setToolTip("Italic (Ctrl+I)");
        connect(ctxCalItalic_, &QToolButton::clicked, this, &MainWindow::toggleTextItalic);

        ctxCalPartColor_ = new QPushButton(p4);
        ctxCalPartColor_->setObjectName("swatchChip");
        ctxCalPartColor_->setFixedSize(22, 22);
        ctxCalPartColor_->setFocusPolicy(Qt::NoFocus);
        ctxCalPartColor_->setToolTip("Text Color for selected calendar/legend element");
        connect(ctxCalPartColor_, &QPushButton::clicked, this, [this]() { pickCalPartColor(false); });

        ctxCalColor_ = new QPushButton(p4);
        ctxCalColor_->setObjectName("swatchChip");
        ctxCalColor_->setFixedSize(22, 22);
        ctxCalColor_->setFocusPolicy(Qt::NoFocus);
        ctxCalColor_->setToolTip("Header Accent Color");
        connect(ctxCalColor_, &QPushButton::clicked, this, &MainWindow::pickCalHeaderAccentColor);

        ctxCalHol_ = new QCheckBox("Holidays", p4);
        ctxCalHol_->setChecked(showHolidays_);
        connect(ctxCalHol_, &QCheckBox::toggled, this, [this](bool v) {
            if (updatingProps_) return;
            showHolidays_ = v;
            if (calShowHol_) calShowHol_->setChecked(v);
            refreshCanvas();
        });
        ctxCalThaban_ = new QCheckBox("Thaban", p4);
        ctxCalThaban_->setChecked(showThaban_);
        connect(ctxCalThaban_, &QCheckBox::toggled, this, [this](bool v) {
            if (updatingProps_) return;
            showThaban_ = v;
            if (calShowThaban_) calShowThaban_->setChecked(v);
            refreshCanvas();
        });
        ctxCalBiling_ = new QCheckBox("Bilingual", p4);
        ctxCalBiling_->setChecked(bilingualWeekdays_);
        connect(ctxCalBiling_, &QCheckBox::toggled, this, [this](bool v) {
            if (updatingProps_) return;
            bilingualWeekdays_ = v;
            if (calBilingualDow_) calBilingualDow_->setChecked(v);
            refreshCanvas();
        });

        l->addWidget(ctxCalPart_);
        l->addWidget(ctxCalFont_);
        l->addWidget(cDec);
        l->addWidget(ctxCalFontSize_);
        l->addWidget(cInc);
        l->addWidget(ctxCalBold_);
        l->addWidget(ctxCalItalic_);
        l->addWidget(ctxCalPartColor_);
        l->addSpacing(4);
        l->addWidget(new QLabel("Accent:", p4));
        l->addWidget(ctxCalColor_);
        l->addWidget(ctxCalHol_);
        l->addWidget(ctxCalThaban_);
        l->addWidget(ctxCalBiling_);
        l->addStretch(1);
    }

    // Index 5: Multi-selection (2+ objects)
    {
        QHBoxLayout* l = nullptr;
        auto* p5 = makeCtxPage(l);
        auto addAlignBtn = [&](const char* iconName, const char* tip, auto fn) {
            auto* b = new QToolButton(p5);
            b->setIcon(makeIcon(iconName, ic, 15));
            b->setToolTip(tip);
            connect(b, &QToolButton::clicked, this, fn);
            l->addWidget(b);
        };
        addAlignBtn("align_l",  "Align Left", [this]() { alignSelected(0); });
        addAlignBtn("center_h", "Center Horizontally", [this]() { alignSelected(1); });
        addAlignBtn("align_r",  "Align Right", [this]() { alignSelected(2); });
        addAlignBtn("align_t",  "Align Top", [this]() { alignSelected(3); });
        addAlignBtn("center_v", "Center Vertically", [this]() { alignSelected(4); });
        addAlignBtn("align_b",  "Align Bottom", [this]() { alignSelected(5); });
        addAlignBtn("dist_h",   "Distribute Horizontally", [this]() { distributeSelected(true); });
        addAlignBtn("dist_v",   "Distribute Vertically", [this]() { distributeSelected(false); });
        l->addSpacing(6);
        auto* dupB = new QToolButton(p5);
        dupB->setIcon(makeIcon("duplicate", ic, 15));
        dupB->setText("Duplicate");
        dupB->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(dupB, &QToolButton::clicked, this, &MainWindow::duplicateSelectedObject);
        auto* delB = new QToolButton(p5);
        delB->setIcon(makeIcon("trash", QColor("#f87171"), 15));
        delB->setText("Delete");
        delB->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(delB, &QToolButton::clicked, this, &MainWindow::deleteSelectedObject);
        l->addWidget(dupB);
        l->addWidget(delB);
        l->addStretch(1);
    }

    optionsBar_->addWidget(ctxOptionsStack_);
    optionsBar_->addSeparator();

    // Right cluster: Zoom + Proof + Print Studio + Shortcuts
    addIconAct("zoom_out", "Zoom Out (Ctrl+-)", [this]() {
        view_->scale(1.0 / 1.2, 1.0 / 1.2);
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        updateStatusBar();
    });
    ctxZoomLbl_ = new QLabel("100%", optionsBar_);
    ctxZoomLbl_->setFixedWidth(38);
    ctxZoomLbl_->setAlignment(Qt::AlignCenter);
    ctxZoomLbl_->setToolTip("Current zoom (Ctrl+0 Fit, Ctrl+1 100%)");
    optionsBar_->addWidget(ctxZoomLbl_);
    addIconAct("zoom_in", "Zoom In (Ctrl++)", [this]() {
        view_->scale(1.2, 1.2);
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        updateStatusBar();
    });
    addIconAct("fit", "Fit Page to Window (Ctrl+0)", [this]() { fitPage(); });
    optionsBar_->addSeparator();

    auto* proofBtn = new QToolButton(optionsBar_);
    proofBtn->setIcon(makeIcon("proof", ic, 16));
    proofBtn->setText("Proof");
    proofBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    proofBtn->setToolTip("Live Print Proof & 2-Up Spread (Ctrl+Shift+P)");
    connect(proofBtn, &QToolButton::clicked, this, &MainWindow::openPrintProofDialog);
    optionsBar_->addWidget(proofBtn);

    auto* printBtn = new QToolButton(optionsBar_);
    printBtn->setObjectName("accentToolBtn");
    printBtn->setIcon(makeIcon("print", QColor("#ffffff"), 16));
    printBtn->setText("Print Studio");
    printBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    printBtn->setToolTip("Preflight, CMYK Prepress PDF & Imposition (Ctrl+P)");
    connect(printBtn, &QToolButton::clicked, this, &MainWindow::openPrintStudio);
    optionsBar_->addWidget(printBtn);

    auto* keysBtn = new QToolButton(optionsBar_);
    keysBtn->setIcon(makeIcon("shortcuts", ic, 16));
    keysBtn->setToolTip("Keyboard Shortcuts (F1 or ?)");
    connect(keysBtn, &QToolButton::clicked, this, &MainWindow::openShortcutsDialog);
    optionsBar_->addWidget(keysBtn);
}

void MainWindow::setupDocks() {
    QColor ic = darkTheme_ ? QColor("#e5e7eb") : QColor("#1e293b");

    // Photoshop-style split Right Dock: Top tabs (Properties | Calendar | Insert) / Bottom always-visible Layers
    rightDock_ = new QDockWidget("Studio", this);
    rightDock_->setMinimumWidth(300);
    rightDock_->setMaximumWidth(420);

    auto* splitter = new QSplitter(Qt::Vertical, rightDock_);
    splitter->setChildrenCollapsible(false);

    rightTabs_ = new QTabWidget(splitter);
    rightTabs_->setUsesScrollButtons(false);
    rightTabs_->setIconSize(QSize(14, 14));

    // ---- Tab 1: Contextual Properties ----
    auto* propsScroll = new QScrollArea(rightTabs_);
    propsScroll->setObjectName("propsScroll");
    propsScroll->setWidgetResizable(true);
    propsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* propsBody = new QWidget(propsScroll);
    propsBody->setObjectName("dockBody");
    auto* pLay = new QVBoxLayout(propsBody);
    pLay->setContentsMargins(8, 8, 8, 8);
    pLay->setSpacing(6);

    // Header row: icon + selected object label + quick dup/del
    auto* hdrRow = new QHBoxLayout();
    hdrRow->setSpacing(5);
    selIconLabel_ = new QLabel(propsBody);
    selIconLabel_->setFixedSize(18, 18);
    selLabel_ = new QLabel("Page", propsBody);
    selLabel_->setStyleSheet("font-weight: 700; font-size: 12px;");
    selDupBtn_ = new QPushButton(propsBody);
    selDupBtn_->setObjectName("secondaryBtn");
    selDupBtn_->setIcon(makeIcon("duplicate", ic, 14));
    selDupBtn_->setFixedSize(26, 24);
    selDupBtn_->setToolTip("Duplicate (Ctrl+J)");
    connect(selDupBtn_, &QPushButton::clicked, this, &MainWindow::duplicateSelectedObject);
    selDelBtn_ = new QPushButton(propsBody);
    selDelBtn_->setObjectName("dangerBtn");
    selDelBtn_->setIcon(makeIcon("trash", QColor("#ffffff"), 14));
    selDelBtn_->setFixedSize(26, 24);
    selDelBtn_->setToolTip("Delete (Del)");
    connect(selDelBtn_, &QPushButton::clicked, this, &MainWindow::deleteSelectedObject);
    hdrRow->addWidget(selIconLabel_);
    hdrRow->addWidget(selLabel_, 1);
    hdrRow->addWidget(selDupBtn_);
    hdrRow->addWidget(selDelBtn_);
    pLay->addLayout(hdrRow);

    auto makeSwatchGrid = [&](QWidget* parent) {
        auto* row = new QHBoxLayout();
        row->setSpacing(3);
        for (const auto& sw : kPresetSwatches) {
            auto* b = new QPushButton(parent);
            b->setObjectName("swatchChip");
            b->setFixedSize(22, 20);
            b->setFocusPolicy(Qt::NoFocus);
            b->setToolTip(sw.name);
            b->setStyleSheet(QString("background-color: rgb(%1,%2,%3); border: 1px solid #525252; border-radius: 3px;")
                                 .arg(sw.r).arg(sw.g).arg(sw.b));
            document::Color c{document::ColorSpace::RGB, 0, 0, 0, 0, "", sw.r, sw.g, sw.b, 1.0};
            connect(b, &QPushButton::clicked, this, [this, c]() { applyFillColorToSelected(c); });
            row->addWidget(b);
        }
        row->addStretch(1);
        return row;
    };

    // Card 0: Empty / Page Overview
    emptyPropsCard_ = new QGroupBox("PAGE OVERVIEW", propsBody);
    auto* epLay = new QVBoxLayout(emptyPropsCard_);
    epLay->setSpacing(6);
    emptyPageInfo_ = new QLabel(emptyPropsCard_);
    emptyPageInfo_->setWordWrap(true);
    emptyPageInfo_->setStyleSheet("color: #a1a1aa;");
    epLay->addWidget(emptyPageInfo_);
    emptyRulersChk_ = new QCheckBox("Rulers (Ctrl+R)", emptyPropsCard_);
    emptyRulersChk_->setChecked(showRulers_);
    connect(emptyRulersChk_, &QCheckBox::toggled, this, [this](bool v) {
        if (!updatingProps_ && v != showRulers_) toggleRulers();
    });
    emptyGuidesChk_ = new QCheckBox("Column && Center Guides (Ctrl+;)", emptyPropsCard_);
    emptyGuidesChk_->setChecked(guideColumns_ > 0 || showCenterGuides_);
    connect(emptyGuidesChk_, &QCheckBox::toggled, this, [this](bool v) {
        if (updatingProps_) return;
        guideColumns_ = v ? 3 : 0;
        showCenterGuides_ = v;
        if (gdCols_) gdCols_->setValue(guideColumns_);
        if (gdCenter_) gdCenter_->setChecked(showCenterGuides_);
        refreshCanvas();
    });
    emptyGridChk_ = new QCheckBox("10 mm Snap Grid (Ctrl+')", emptyPropsCard_);
    emptyGridChk_->setChecked(showGrid_);
    connect(emptyGridChk_, &QCheckBox::toggled, this, [this](bool v) {
        if (!updatingProps_ && v != showGrid_) toggleGrid();
    });
    emptyBleedChk_ = new QCheckBox("Bleed && Safe Zone", emptyPropsCard_);
    emptyBleedChk_->setChecked(showBleed_);
    connect(emptyBleedChk_, &QCheckBox::toggled, this, [this](bool v) {
        if (updatingProps_) return;
        showBleed_ = v; showSafe_ = v;
        if (gdBleed_) gdBleed_->setChecked(v);
        if (gdSafe_) gdSafe_->setChecked(v);
        if (ctxBleedToggle_) ctxBleedToggle_->setChecked(v);
        refreshCanvas();
    });
    epLay->addWidget(emptyRulersChk_);
    epLay->addWidget(emptyGuidesChk_);
    epLay->addWidget(emptyGridChk_);
    epLay->addWidget(emptyBleedChk_);
    auto* tplBtn = new QPushButton("Change Template…", emptyPropsCard_);
    tplBtn->setObjectName("secondaryBtn");
    connect(tplBtn, &QPushButton::clicked, this, &MainWindow::openNewProjectDialog);
    auto* thBtn = new QPushButton("Browse CMYK Print Themes →", emptyPropsCard_);
    thBtn->setObjectName("secondaryBtn");
    connect(thBtn, &QPushButton::clicked, this, &MainWindow::openCalendarTab);
    auto* shBtn = new QPushButton("Keyboard Shortcuts (F1 / ?)", emptyPropsCard_);
    shBtn->setObjectName("secondaryBtn");
    connect(shBtn, &QPushButton::clicked, this, &MainWindow::openShortcutsDialog);
    epLay->addWidget(tplBtn);
    epLay->addWidget(thBtn);
    epLay->addWidget(shBtn);
    pLay->addWidget(emptyPropsCard_);

    // Shared applyProp helper for instant controls
    auto applyProp = [this]() {
        if (updatingProps_) return;
        if (scene_) scene_->commitActiveInlineTextEdit();
        auto* obj = findSelectedObject();
        if (!obj) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->bounds.x = document::mmToUm(propX_->value());
        obj->bounds.y = document::mmToUm(propY_->value());
        obj->bounds.w = document::mmToUm(propW_->value());
        obj->bounds.h = document::mmToUm(propH_->value());
        obj->metadata["rotationDeg"] = std::to_string(propRotation_->value());
        obj->locked = propLock_->isChecked();
        if (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText) {
            obj->text = propText_->toPlainText().toStdString();
            QString fam = propFont_->currentText().trimmed();
            if (!fam.isEmpty()) obj->fontFamily = fam.toStdString();
            obj->metadata["fontBold"] = propBoldBtn_->isChecked() ? "1" : "0";
            obj->metadata["fontItalic"] = propItalicBtn_->isChecked() ? "1" : "0";
            obj->metadata["fontUnderline"] = propUnderlineBtn_->isChecked() ? "1" : "0";
            obj->metadata["fontStrike"] = propStrikeBtn_->isChecked() ? "1" : "0";
            obj->metadata["textUppercase"] = propUpperBtn_->isChecked() ? "1" : "0";
            obj->metadata["textAlign"] = propAlign_->currentData().toString().toStdString();
            obj->metadata["letterSpacing"] = std::to_string(propTracking_->value());
            obj->metadata["lineHeightPct"] = std::to_string(propLineHeight_->value());
            if (propTextOutline_->isChecked()) {
                if (obj->metadata["textStrokeColor"].empty()) obj->metadata["textStrokeColor"] = "#FFFFFF";
                obj->metadata["textStrokeWidthMm"] = std::to_string(propStrokeWidth_->value());
            } else {
                obj->metadata.erase("textStrokeColor");
                obj->metadata.erase("textStrokeWidthMm");
            }
            if (propTextShadow_->isChecked()) {
                if (obj->metadata["textShadowColor"].empty()) obj->metadata["textShadowColor"] = "#0F172A";
                obj->metadata["textShadowOffsetMm"] = std::to_string(propShadowOffset_->value());
            } else {
                obj->metadata.erase("textShadowColor");
                obj->metadata.erase("textShadowOffsetMm");
            }
            if (propTextBg_->isChecked()) {
                if (obj->metadata["textBgColor"].empty()) obj->metadata["textBgColor"] = "#1E3A8A";
            } else {
                obj->metadata.erase("textBgColor");
            }
        } else if (obj->kind == document::ObjectKind::Rect) {
            obj->metadata["shapeVariant"] = propShapeVariant_->currentData().toString().toStdString();
            obj->metadata["cornerRadiusMm"] = std::to_string(propCornerRadius_->value());
        } else if (obj->kind == document::ObjectKind::Image) {
            obj->metadata["clipShape"] = propClipShape_->currentData().toString().toStdString();
            obj->metadata["gradientMask"] = imgGradMode_->currentData().toString().toStdString();
            if (imgPreset_) obj->metadata["photoPreset"] = imgPreset_->currentData().toString().toStdString();
            if (imgFlipHBtn_) obj->metadata["flipH"] = imgFlipHBtn_->isChecked() ? "1" : "0";
            if (imgFlipVBtn_) obj->metadata["flipV"] = imgFlipVBtn_->isChecked() ? "1" : "0";
            obj->metadata["cropLeft"] = std::to_string(imgCropL_->value());
            obj->metadata["cropTop"] = std::to_string(imgCropT_->value());
            obj->metadata["cropRight"] = std::to_string(imgCropR_->value());
            obj->metadata["cropBottom"] = std::to_string(imgCropB_->value());
            obj->metadata["grayscale"] = imgGray_->isChecked() ? "1" : "0";
        }
        doc_.invalidateApproval();
        pushDocMutation("Edit Properties", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    };

    // Debounced live text update from multi-line Properties box
    propTextTimer_ = new QTimer(this);
    propTextTimer_->setSingleShot(true);
    propTextTimer_->setInterval(150);
    connect(propTextTimer_, &QTimer::timeout, this, [this]() {
        if (updatingProps_) return;
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
        std::string next = propText_->toPlainText().toStdString();
        if (next == obj->text) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->text = next;
        doc_.invalidateApproval();
        pushDocMutation("Edit Text", before);
        refreshCanvas();
    });

    // Card 1: Text & Typography (full Photoshop-grade Character + Paragraph + Effects panel)
    textPropsCard_ = new QGroupBox("TYPOGRAPHY", propsBody);
    auto* tForm = new QFormLayout(textPropsCard_);
    tForm->setContentsMargins(6, 8, 6, 6);
    tForm->setSpacing(5);

    propText_ = new QPlainTextEdit(textPropsCard_);
    propText_->setPlaceholderText("Enter text… (supports English, Meitei Mayek, Bengali)");
    propText_->setFixedHeight(44);
    propText_->setTabChangesFocus(true);

    propFont_ = makeFontCombo(textPropsCard_);

    auto* szRow = new QHBoxLayout();
    szRow->setSpacing(3);
    auto* tDec = new QToolButton(textPropsCard_);
    tDec->setObjectName("ctxToggle"); tDec->setText("A-"); tDec->setFocusPolicy(Qt::NoFocus);
    connect(tDec, &QToolButton::clicked, this, [this]() { stepFontSize(-2); });
    propFontSize_ = makeFontSizeCombo(textPropsCard_);
    auto* tInc = new QToolButton(textPropsCard_);
    tInc->setObjectName("ctxToggle"); tInc->setText("A+"); tInc->setFocusPolicy(Qt::NoFocus);
    connect(tInc, &QToolButton::clicked, this, [this]() { stepFontSize(2); });
    auto* tAuto = new QToolButton(textPropsCard_);
    tAuto->setObjectName("ctxToggle"); tAuto->setText("Auto"); tAuto->setFocusPolicy(Qt::NoFocus);
    tAuto->setToolTip("Reset font size to auto-fit box height");
    connect(tAuto, &QToolButton::clicked, this, [this]() {
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata.erase("fontSizePt");
        doc_.invalidateApproval();
        pushDocMutation("Auto Font Size", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    });
    szRow->addWidget(tDec);
    szRow->addWidget(propFontSize_, 1);
    szRow->addWidget(tInc);
    szRow->addWidget(tAuto);

    propFontSizeSlider_ = new QSlider(Qt::Horizontal, textPropsCard_);
    propFontSizeSlider_->setRange(6, 120);
    propFontSizeSlider_->setValue(18);
    propFontSizeSlider_->setFocusPolicy(Qt::NoFocus);
    propFontSizeSlider_->setToolTip("Drag to resize font live");

    auto makeStyleToggle = [&](const char* ico, const char* tip) {
        auto* b = new QToolButton(textPropsCard_);
        b->setObjectName("ctxToggle");
        b->setIcon(makeIcon(ico, ic, 15));
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(tip);
        return b;
    };
    auto makeStyleTextBtn = [&](const QString& label, const char* tip, bool checkable) {
        auto* b = new QToolButton(textPropsCard_);
        b->setObjectName("ctxToggle");
        b->setText(label);
        b->setCheckable(checkable);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(tip);
        return b;
    };
    auto* stRow = new QHBoxLayout();
    stRow->setSpacing(2);
    propBoldBtn_ = makeStyleToggle("bold", "Bold (Ctrl+B)");
    propItalicBtn_ = makeStyleToggle("italic", "Italic (Ctrl+I)");
    propUnderlineBtn_ = makeStyleToggle("underline", "Underline (Ctrl+U)");
    propStrikeBtn_ = makeStyleToggle("strike", "Strikethrough");
    propUpperBtn_ = makeStyleToggle("caps", "ALL CAPS (Ctrl+Shift+K)");
    propSmallCapsBtn_ = makeStyleTextBtn("Tt", "Small Caps (Ctrl+Shift+H)", true);
    propSuperBtn_ = makeStyleTextBtn("T¹", "Superscript", true);
    propSubBtn_ = makeStyleTextBtn("T₁", "Subscript", true);
    connect(propSmallCapsBtn_, &QToolButton::clicked, this, &MainWindow::toggleTextSmallCaps);
    connect(propSuperBtn_, &QToolButton::clicked, this, [this]() { toggleTextSuperSub(1); });
    connect(propSubBtn_, &QToolButton::clicked, this, [this]() { toggleTextSuperSub(2); });
    stRow->addWidget(propBoldBtn_);
    stRow->addWidget(propItalicBtn_);
    stRow->addWidget(propUnderlineBtn_);
    stRow->addWidget(propStrikeBtn_);
    stRow->addWidget(propUpperBtn_);
    stRow->addWidget(propSmallCapsBtn_);
    stRow->addWidget(propSuperBtn_);
    stRow->addWidget(propSubBtn_);
    stRow->addStretch(1);

    propAlign_ = new QComboBox(textPropsCard_);
    propAlign_->addItem("Left", "left");
    propAlign_->addItem("Center", "center");
    propAlign_->addItem("Right", "right");
    propAlign_->addItem("Justify", "justify");
    propVAlignT_ = makeStyleToggle("valign_t", "Align Top");
    propVAlignM_ = makeStyleToggle("valign_m", "Align Middle");
    propVAlignB_ = makeStyleToggle("valign_b", "Align Bottom");
    connect(propVAlignT_, &QToolButton::clicked, this, [this]() { setTextVAlign("top"); });
    connect(propVAlignM_, &QToolButton::clicked, this, [this]() { setTextVAlign("middle"); });
    connect(propVAlignB_, &QToolButton::clicked, this, [this]() { setTextVAlign("bottom"); });
    auto* alRow = new QHBoxLayout();
    alRow->setSpacing(2);
    alRow->addWidget(propAlign_, 1);
    alRow->addWidget(propVAlignT_);
    alRow->addWidget(propVAlignM_);
    alRow->addWidget(propVAlignB_);

    propTracking_ = new QSpinBox(textPropsCard_);
    propTracking_->setRange(-25, 100);
    propTracking_->setSuffix("%");
    propTracking_->setKeyboardTracking(false);
    propTracking_->setToolTip("Tracking / Letter Spacing (%) — Alt+Left/Right");
    propLineHeight_ = new QSpinBox(textPropsCard_);
    propLineHeight_->setRange(80, 250);
    propLineHeight_->setSingleStep(5);
    propLineHeight_->setValue(120);
    propLineHeight_->setSuffix("%");
    propLineHeight_->setKeyboardTracking(false);
    propLineHeight_->setToolTip("Leading / Line Height (%) — Alt+Up/Down");
    propBaseline_ = new QDoubleSpinBox(textPropsCard_);
    propBaseline_->setRange(-40.0, 40.0);
    propBaseline_->setSingleStep(0.5);
    propBaseline_->setDecimals(1);
    propBaseline_->setSuffix("pt");
    propBaseline_->setKeyboardTracking(false);
    propBaseline_->setToolTip("Baseline Shift (pt)");
    connect(propBaseline_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double pt) {
        if (updatingProps_) return;
        setTextBaselineShiftPt(pt);
    });
    auto* spRow = new QHBoxLayout();
    spRow->setSpacing(2);
    spRow->addWidget(new QLabel("L", textPropsCard_));
    spRow->addWidget(propLineHeight_, 1);
    spRow->addWidget(new QLabel("T", textPropsCard_));
    spRow->addWidget(propTracking_, 1);
    spRow->addWidget(new QLabel("B", textPropsCard_));
    spRow->addWidget(propBaseline_, 1);

    propTextColorBtn_ = new QPushButton("Font Color…", textPropsCard_);
    propTextColorBtn_->setObjectName("secondaryBtn");
    propTextColorBtn_->setFocusPolicy(Qt::NoFocus);
    propTextColorBtn_->setToolTip("Set font color for whole text box or highlighted words");
    connect(propTextColorBtn_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);

    auto pickMetaColor = [this](const std::string& metaKey, const QString& title, const QString& fallbackHex) {
        auto* obj = findSelectedObject();
        if (!obj) return;
        QColor cur(QString::fromStdString(parseMetaStrSafe(*obj, metaKey, fallbackHex.toStdString())));
        QColor chosen = QColorDialog::getColor(cur, this, title);
        if (!chosen.isValid()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata[metaKey] = chosen.name().toUpper().toStdString();
        if (metaKey == "textStrokeColor" && parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.0) <= 0.05) {
            obj->metadata["textStrokeWidthMm"] = "0.7";
        }
        if (metaKey == "textShadowColor" && parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.0) <= 0.05) {
            obj->metadata["textShadowOffsetMm"] = "0.8";
        }
        doc_.invalidateApproval();
        pushDocMutation("Change Text Effect Color", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    };

    propTextOutline_ = new QCheckBox("Outline", textPropsCard_);
    propStrokeColorBtn_ = new QPushButton(textPropsCard_);
    propStrokeColorBtn_->setObjectName("swatchChip");
    propStrokeColorBtn_->setFixedSize(22, 20);
    propStrokeColorBtn_->setToolTip("Outline Color");
    connect(propStrokeColorBtn_, &QPushButton::clicked, this, [pickMetaColor]() {
        pickMetaColor("textStrokeColor", "Text Outline Color", "#FFFFFF");
    });
    propStrokeWidth_ = new QDoubleSpinBox(textPropsCard_);
    propStrokeWidth_->setRange(0.1, 3.0);
    propStrokeWidth_->setSingleStep(0.1);
    propStrokeWidth_->setValue(0.7);
    propStrokeWidth_->setSuffix(" mm");
    propStrokeWidth_->setKeyboardTracking(false);
    auto* outRow = new QHBoxLayout();
    outRow->setSpacing(3);
    outRow->addWidget(propTextOutline_);
    outRow->addWidget(propStrokeColorBtn_);
    outRow->addWidget(propStrokeWidth_, 1);

    propTextShadow_ = new QCheckBox("Shadow", textPropsCard_);
    propShadowColorBtn_ = new QPushButton(textPropsCard_);
    propShadowColorBtn_->setObjectName("swatchChip");
    propShadowColorBtn_->setFixedSize(22, 20);
    propShadowColorBtn_->setToolTip("Shadow Color");
    connect(propShadowColorBtn_, &QPushButton::clicked, this, [pickMetaColor]() {
        pickMetaColor("textShadowColor", "Text Shadow Color", "#0F172A");
    });
    propShadowOffset_ = new QDoubleSpinBox(textPropsCard_);
    propShadowOffset_->setRange(0.1, 4.0);
    propShadowOffset_->setSingleStep(0.1);
    propShadowOffset_->setValue(0.8);
    propShadowOffset_->setSuffix(" mm");
    propShadowOffset_->setKeyboardTracking(false);
    auto* shdRow = new QHBoxLayout();
    shdRow->setSpacing(3);
    shdRow->addWidget(propTextShadow_);
    shdRow->addWidget(propShadowColorBtn_);
    shdRow->addWidget(propShadowOffset_, 1);

    propTextBg_ = new QCheckBox("Background Pill", textPropsCard_);
    propTextBgColorBtn_ = new QPushButton(textPropsCard_);
    propTextBgColorBtn_->setObjectName("swatchChip");
    propTextBgColorBtn_->setFixedSize(22, 20);
    propTextBgColorBtn_->setToolTip("Background Pill Color");
    connect(propTextBgColorBtn_, &QPushButton::clicked, this, [pickMetaColor]() {
        pickMetaColor("textBgColor", "Text Background Color", "#1E3A8A");
    });
    auto* bgRow = new QHBoxLayout();
    bgRow->setSpacing(3);
    bgRow->addWidget(propTextBg_);
    bgRow->addWidget(propTextBgColorBtn_);
    bgRow->addStretch(1);

    auto* scriptRow = new QHBoxLayout();
    scriptRow->setSpacing(2);
    auto makeScriptBtn = [&](const QString& label, const QString& mode, const QString& tip) {
        auto* b = new QToolButton(textPropsCard_);
        b->setObjectName("ctxToggle");
        b->setText(label);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, mode]() { convertSelectedTextScript(mode); });
        return b;
    };
    scriptRow->addWidget(makeScriptBtn("→ Mayek", "mayek", "Convert Bengali-script Manipuri to Meitei Mayek"));
    scriptRow->addWidget(makeScriptBtn("→ বাংলা", "bengali", "Convert Meitei Mayek to Bengali script"));
    scriptRow->addWidget(makeScriptBtn("Lat→M", "latin", "Transliterate Romanized Manipuri to Meitei Mayek"));
    scriptRow->addWidget(makeScriptBtn("Swap", "swap", "Swap Bengali ↔ Meitei Mayek in one pass"));

    auto makeCompactSpin = [&](double minV, double maxV, const QString& sfx) {
        auto* s = new QDoubleSpinBox(textPropsCard_);
        s->setRange(minV, maxV);
        s->setDecimals(1);
        s->setSuffix(sfx);
        s->setKeyboardTracking(false);
        return s;
    };
    propTxtX_ = makeCompactSpin(-500.0, 2000.0, "");
    propTxtX_->setToolTip("Text X Position (mm)");
    propTxtY_ = makeCompactSpin(-500.0, 2000.0, "");
    propTxtY_->setToolTip("Text Y Position (mm)");
    propTxtRot_ = makeCompactSpin(-180.0, 180.0, "°");
    propTxtRot_->setDecimals(0);
    propTxtRot_->setSingleStep(5.0);
    propTxtRot_->setToolTip("Text Rotation Angle (°)");
    auto commitTxtPos = [this]() {
        if (updatingProps_) return;
        auto* obj = findSelectedObject();
        if (!obj) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->bounds.x = document::mmToUm(propTxtX_->value());
        obj->bounds.y = document::mmToUm(propTxtY_->value());
        doc_.invalidateApproval();
        pushDocMutation("Move Text", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    };
    connect(propTxtX_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [commitTxtPos](double) { commitTxtPos(); });
    connect(propTxtY_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [commitTxtPos](double) { commitTxtPos(); });
    connect(propTxtRot_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double deg) {
        if (updatingProps_) return;
        setSelectedObjectRotationDeg(deg);
    });
    auto* rLeftBtn = new QToolButton(textPropsCard_);
    rLeftBtn->setObjectName("ctxToggle"); rLeftBtn->setText("↺"); rLeftBtn->setToolTip("Rotate -90°"); rLeftBtn->setFocusPolicy(Qt::NoFocus);
    connect(rLeftBtn, &QToolButton::clicked, this, [this]() {
        if (auto* obj = findSelectedObject()) setSelectedObjectRotationDeg(parseMetaDoubleSafe(*obj, "rotationDeg", 0.0) - 90.0);
    });
    auto* rRightBtn = new QToolButton(textPropsCard_);
    rRightBtn->setObjectName("ctxToggle"); rRightBtn->setText("↻"); rRightBtn->setToolTip("Rotate +90°"); rRightBtn->setFocusPolicy(Qt::NoFocus);
    connect(rRightBtn, &QToolButton::clicked, this, [this]() {
        if (auto* obj = findSelectedObject()) setSelectedObjectRotationDeg(parseMetaDoubleSafe(*obj, "rotationDeg", 0.0) + 90.0);
    });
    auto* prRow = new QHBoxLayout();
    prRow->setSpacing(2);
    prRow->addWidget(new QLabel("X", textPropsCard_));
    prRow->addWidget(propTxtX_, 1);
    prRow->addWidget(new QLabel("Y", textPropsCard_));
    prRow->addWidget(propTxtY_, 1);
    prRow->addWidget(new QLabel("R", textPropsCard_));
    prRow->addWidget(propTxtRot_, 1);
    prRow->addWidget(rLeftBtn);
    prRow->addWidget(rRightBtn);

    auto* presetRow = new QHBoxLayout();
    presetRow->setSpacing(2);
    auto addPresetBtn = [&](const QString& lbl, const QString& tip, auto fn) {
        auto* b = new QToolButton(textPropsCard_);
        b->setObjectName("ctxToggle");
        b->setText(lbl);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, this, fn);
        presetRow->addWidget(b, 1);
    };
    addPresetBtn("Mast", "Apply Masthead preset", [this]() { applyCharacterPreset("masthead"); });
    addPresetBtn("Hero", "Apply Hero Display preset", [this]() { applyCharacterPreset("hero"); });
    addPresetBtn("Gold", "Apply Gold Foil preset", [this]() { applyCharacterPreset("gold_foil"); });
    addPresetBtn("Badge", "Apply Pill Badge preset", [this]() { applyCharacterPreset("pill_badge"); });
    addPresetBtn("Cp", "Copy Type Style (Ctrl+Alt+C)", [this]() { copySelectedTextStyle(); });
    addPresetBtn("Ps", "Paste Type Style (Ctrl+Alt+V)", [this]() { pasteSelectedTextStyle(); });

    propHScale_ = new QSpinBox(textPropsCard_);
    propHScale_->setRange(50, 200);
    propHScale_->setSingleStep(5);
    propHScale_->setValue(100);
    propHScale_->setSuffix("%");
    propHScale_->setKeyboardTracking(false);
    propHScale_->setToolTip("Horizontal Scale (%)");
    propVScale_ = new QSpinBox(textPropsCard_);
    propVScale_->setRange(50, 200);
    propVScale_->setSingleStep(5);
    propVScale_->setValue(100);
    propVScale_->setSuffix("%");
    propVScale_->setKeyboardTracking(false);
    propVScale_->setToolTip("Vertical Scale (%)");
    propTextPad_ = makeCompactSpin(0.0, 20.0, "");
    propTextPad_->setToolTip("Inner Text Frame Padding (mm)");
    connect(propHScale_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int h) {
        if (updatingProps_) return;
        setTextHVScale(h, propVScale_ ? propVScale_->value() : 100);
    });
    connect(propVScale_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (updatingProps_) return;
        setTextHVScale(propHScale_ ? propHScale_->value() : 100, v);
    });
    connect(propTextPad_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double mm) {
        if (updatingProps_) return;
        applyTextMetaKey("textPadMm", QString::number(mm, 'f', 1).toStdString(), "Text Padding");
    });
    auto* scRow = new QHBoxLayout();
    scRow->setSpacing(2);
    scRow->addWidget(new QLabel("H", textPropsCard_));
    scRow->addWidget(propHScale_, 1);
    scRow->addWidget(new QLabel("V", textPropsCard_));
    scRow->addWidget(propVScale_, 1);
    scRow->addWidget(new QLabel("P", textPropsCard_));
    scRow->addWidget(propTextPad_, 1);

    propWarpMode_ = new QComboBox(textPropsCard_);
    propWarpMode_->addItem("None", "none");
    propWarpMode_->addItem("Arc", "arc");
    propWarpMode_->addItem("Arch", "arch");
    propWarpMode_->addItem("Flag", "flag");
    propWarpMode_->addItem("Wave", "wave");
    propWarpMode_->addItem("Rise", "rise");
    propWarpBend_ = new QDoubleSpinBox(textPropsCard_);
    propWarpBend_->setRange(-60.0, 60.0);
    propWarpBend_->setSingleStep(5.0);
    propWarpBend_->setDecimals(0);
    propWarpBend_->setSuffix("%");
    propWarpBend_->setKeyboardTracking(false);
    propWarpBend_->setToolTip("Warp Bend (-60%..+60%)");
    auto commitWarp = [this]() {
        if (updatingProps_) return;
        QString wm = propWarpMode_->currentData().toString();
        double bd = propWarpBend_->value();
        if (wm != "none" && std::abs(bd) < 0.5) bd = 20.0;
        if (wm == "none") bd = 0.0;
        setTextWarp(wm, bd);
    };
    connect(propWarpMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [commitWarp](int) { commitWarp(); });
    connect(propWarpBend_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [commitWarp](double) { commitWarp(); });
    auto* warpRow = new QHBoxLayout();
    warpRow->setSpacing(3);
    warpRow->addWidget(propWarpMode_, 1);
    warpRow->addWidget(propWarpBend_, 1);

    auto* syncAllTextBtn = new QPushButton("Sync Text / Style to All Pages", textPropsCard_);
    syncAllTextBtn->setObjectName("secondaryBtn");
    syncAllTextBtn->setFocusPolicy(Qt::NoFocus);
    syncAllTextBtn->setToolTip("Apply this brand header, footer, or custom text object across all calendar pages");
    connect(syncAllTextBtn, &QPushButton::clicked, this, &MainWindow::applyTextToAllPages);

    tForm->addRow("Preset:", presetRow);
    tForm->addRow("Text:", propText_);
    tForm->addRow("Script:", scriptRow);
    tForm->addRow("Font:", propFont_);
    tForm->addRow("Size:", szRow);
    tForm->addRow("", propFontSizeSlider_);
    tForm->addRow("Style:", stRow);
    tForm->addRow("Align:", alRow);
    tForm->addRow("Space:", spRow);
    tForm->addRow("Scale:", scRow);
    tForm->addRow("Warp:", warpRow);
    tForm->addRow("Color:", propTextColorBtn_);
    tForm->addRow("", makeSwatchGrid(textPropsCard_));
    tForm->addRow("Pos/R:", prRow);
    tForm->addRow("", outRow);
    tForm->addRow("", shdRow);
    tForm->addRow("", bgRow);
    tForm->addRow("", syncAllTextBtn);
    pLay->addWidget(textPropsCard_);

    // Card 2: Image
    imagePropsCard_ = new QGroupBox("IMAGE && MASK", propsBody);
    auto* iForm = new QFormLayout(imagePropsCard_);
    iForm->setContentsMargins(6, 8, 6, 6);
    iForm->setSpacing(5);
    auto* imgBtns = new QHBoxLayout();
    auto* repBtn = new QPushButton("Replace Photo…", imagePropsCard_);
    auto* cropBtn = new QPushButton("Crop (C)", imagePropsCard_);
    cropBtn->setObjectName("secondaryBtn");
    connect(repBtn, &QPushButton::clicked, this, [this]() {
        if (auto* obj = findSelectedObject()) replaceImageById(QString::fromStdString(obj->id));
    });
    connect(cropBtn, &QPushButton::clicked, this, [this]() {
        if (scene_ && !scene_->enterCropModeForSelected()) selectTool(canvas::CanvasTool::Crop);
    });
    imgBtns->addWidget(repBtn, 1);
    imgBtns->addWidget(cropBtn);
    iForm->addRow(imgBtns);

    propClipShape_ = new QComboBox(imagePropsCard_);
    populateClipShapes(propClipShape_);
    imgGradMode_ = new QComboBox(imagePropsCard_);
    populateGradModes(imgGradMode_);

    auto wireLiveSlider = [&](QSlider* sl, QLabel* lbl, const std::string& metaKey, const QString& suffix, const QString& undoName) {
        connect(sl, &QSlider::sliderPressed, this, [this]() {
            sliderDragging_ = true;
            sliderBeforeSnap_ = DocumentLayoutSnapshot::capture(doc_);
        });
        connect(sl, &QSlider::valueChanged, this, [this, lbl, metaKey, suffix](int val) {
            lbl->setText(QString::number(val) + suffix);
            if (updatingProps_) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            obj->metadata[metaKey] = std::to_string(val);
            refreshCanvas();
        });
        connect(sl, &QSlider::sliderReleased, this, [this, undoName]() {
            if (sliderDragging_) {
                sliderDragging_ = false;
                doc_.invalidateApproval();
                pushDocMutation(undoName, std::move(sliderBeforeSnap_));
            }
        });
    };

    imgGradStrengthSlider_ = new QSlider(Qt::Horizontal, imagePropsCard_);
    imgGradStrengthSlider_->setRange(0, 100);
    imgGradStrengthLbl_ = new QLabel("80%", imagePropsCard_);
    imgGradStrengthLbl_->setFixedWidth(34);
    auto* gsRow = new QHBoxLayout(); gsRow->addWidget(imgGradStrengthSlider_, 1); gsRow->addWidget(imgGradStrengthLbl_);
    wireLiveSlider(imgGradStrengthSlider_, imgGradStrengthLbl_, "gradientStrength", "%", "Adjust Fade Strength");

    imgBrightSlider_ = new QSlider(Qt::Horizontal, imagePropsCard_);
    imgBrightSlider_->setRange(-100, 100);
    imgBrightLbl_ = new QLabel("0", imagePropsCard_);
    imgBrightLbl_->setFixedWidth(34);
    auto* brRow = new QHBoxLayout(); brRow->addWidget(imgBrightSlider_, 1); brRow->addWidget(imgBrightLbl_);
    wireLiveSlider(imgBrightSlider_, imgBrightLbl_, "brightness", "", "Adjust Brightness");

    imgContrastSlider_ = new QSlider(Qt::Horizontal, imagePropsCard_);
    imgContrastSlider_->setRange(-100, 100);
    imgContrastLbl_ = new QLabel("0", imagePropsCard_);
    imgContrastLbl_->setFixedWidth(34);
    auto* ctRow = new QHBoxLayout(); ctRow->addWidget(imgContrastSlider_, 1); ctRow->addWidget(imgContrastLbl_);
    wireLiveSlider(imgContrastSlider_, imgContrastLbl_, "contrast", "", "Adjust Contrast");

    imgPreset_ = new QComboBox(imagePropsCard_);
    imgPreset_->addItem("Original", "original");
    imgPreset_->addItem("Vivid", "vivid");
    imgPreset_->addItem("Warm", "warm");
    imgPreset_->addItem("Cool", "cool");
    imgPreset_->addItem("B&W", "bw");
    imgPreset_->addItem("Vintage", "vintage");
    imgPreset_->addItem("Fade", "fade");

    imgSatSlider_ = new QSlider(Qt::Horizontal, imagePropsCard_);
    imgSatSlider_->setRange(-100, 100);
    imgSatLbl_ = new QLabel("0", imagePropsCard_);
    imgSatLbl_->setFixedWidth(34);
    auto* satRow = new QHBoxLayout(); satRow->addWidget(imgSatSlider_, 1); satRow->addWidget(imgSatLbl_);
    wireLiveSlider(imgSatSlider_, imgSatLbl_, "saturation", "", "Adjust Saturation");

    imgStraightenSlider_ = new QSlider(Qt::Horizontal, imagePropsCard_);
    imgStraightenSlider_->setRange(-45, 45);
    imgStraightenLbl_ = new QLabel("0°", imagePropsCard_);
    imgStraightenLbl_->setFixedWidth(34);
    auto* strRow = new QHBoxLayout(); strRow->addWidget(imgStraightenSlider_, 1); strRow->addWidget(imgStraightenLbl_);
    wireLiveSlider(imgStraightenSlider_, imgStraightenLbl_, "straightenDeg", "°", "Straighten Image");

    imgFlipHBtn_ = new QToolButton(imagePropsCard_);
    imgFlipHBtn_->setObjectName("ctxToggle");
    imgFlipHBtn_->setText("Flip H");
    imgFlipHBtn_->setCheckable(true);
    imgFlipHBtn_->setFocusPolicy(Qt::NoFocus);
    imgFlipVBtn_ = new QToolButton(imagePropsCard_);
    imgFlipVBtn_->setObjectName("ctxToggle");
    imgFlipVBtn_->setText("Flip V");
    imgFlipVBtn_->setCheckable(true);
    imgFlipVBtn_->setFocusPolicy(Qt::NoFocus);
    auto* resetImgBtn = new QToolButton(imagePropsCard_);
    resetImgBtn->setObjectName("ctxToggle");
    resetImgBtn->setText("Reset");
    resetImgBtn->setToolTip("Reset photo color adjustments, flip, and straighten");
    resetImgBtn->setFocusPolicy(Qt::NoFocus);
    connect(resetImgBtn, &QToolButton::clicked, this, &MainWindow::resetImageAdjustments);
    auto* flipRow = new QHBoxLayout();
    flipRow->setSpacing(3);
    flipRow->addWidget(imgFlipHBtn_, 1);
    flipRow->addWidget(imgFlipVBtn_, 1);
    flipRow->addWidget(resetImgBtn, 1);

    auto* aspectRow = new QHBoxLayout();
    aspectRow->setSpacing(2);
    struct AspDef { const char* lbl; double rw; double rh; };
    static constexpr AspDef kAspects[] = {
        {"Free", 0, 0}, {"1:1", 1, 1}, {"4:3", 4, 3}, {"16:9", 16, 9}, {"3:2", 3, 2}, {"4:5", 4, 5}
    };
    for (const auto& a : kAspects) {
        auto* b = new QToolButton(imagePropsCard_);
        b->setObjectName("ctxToggle");
        b->setText(a.lbl);
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, rw = a.rw, rh = a.rh]() {
            applyImageAspectCrop(rw, rh);
        });
        aspectRow->addWidget(b);
    }

    imgGray_ = new QCheckBox("Black && White (Grayscale)", imagePropsCard_);

    imgCropL_ = new QSpinBox(imagePropsCard_); imgCropL_->setRange(0, 45); imgCropL_->setKeyboardTracking(false); imgCropL_->setToolTip("Crop Left %");
    imgCropT_ = new QSpinBox(imagePropsCard_); imgCropT_->setRange(0, 45); imgCropT_->setKeyboardTracking(false); imgCropT_->setToolTip("Crop Top %");
    imgCropR_ = new QSpinBox(imagePropsCard_); imgCropR_->setRange(0, 45); imgCropR_->setKeyboardTracking(false); imgCropR_->setToolTip("Crop Right %");
    imgCropB_ = new QSpinBox(imagePropsCard_); imgCropB_->setRange(0, 45); imgCropB_->setKeyboardTracking(false); imgCropB_->setToolTip("Crop Bottom %");
    auto* cropRow = new QHBoxLayout();
    cropRow->setSpacing(3);
    cropRow->addWidget(imgCropL_); cropRow->addWidget(imgCropT_);
    cropRow->addWidget(imgCropR_); cropRow->addWidget(imgCropB_);

    iForm->addRow("Preset:", imgPreset_);
    iForm->addRow("Mask:", propClipShape_);
    iForm->addRow("Fade:", imgGradMode_);
    iForm->addRow("Strength:", gsRow);
    iForm->addRow("Bright:", brRow);
    iForm->addRow("Contrast:", ctRow);
    iForm->addRow("Sat:", satRow);
    iForm->addRow("Level:", strRow);
    iForm->addRow("Orient:", flipRow);
    iForm->addRow("", imgGray_);
    iForm->addRow("Aspect:", aspectRow);
    iForm->addRow("Crop %:", cropRow);
    pLay->addWidget(imagePropsCard_);

    // Card 3: Shape (Rect / Ellipse)
    shapePropsCard_ = new QGroupBox("SHAPE", propsBody);
    auto* shForm = new QFormLayout(shapePropsCard_);
    shForm->setContentsMargins(6, 8, 6, 6);
    shForm->setSpacing(5);
    propShapeColorBtn_ = new QPushButton("Fill Color…", shapePropsCard_);
    propShapeColorBtn_->setObjectName("secondaryBtn");
    connect(propShapeColorBtn_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);
    propShapeVariantLbl_ = new QLabel("Style:", shapePropsCard_);
    propShapeVariant_ = new QComboBox(shapePropsCard_);
    populateShapeVariants(propShapeVariant_);
    propCornerRadLbl_ = new QLabel("Radius:", shapePropsCard_);
    propCornerRadius_ = new QDoubleSpinBox(shapePropsCard_);
    propCornerRadius_->setRange(0.0, 40.0);
    propCornerRadius_->setSuffix(" mm");
    propCornerRadius_->setKeyboardTracking(false);
    shForm->addRow("Fill:", propShapeColorBtn_);
    shForm->addRow("", makeSwatchGrid(shapePropsCard_));
    shForm->addRow(propShapeVariantLbl_, propShapeVariant_);
    shForm->addRow(propCornerRadLbl_, propCornerRadius_);
    pLay->addWidget(shapePropsCard_);

    // Card 4: Calendar & Legend Typography
    calObjPropsCard_ = new QGroupBox("CALENDAR && LEGEND TYPOGRAPHY", propsBody);
    auto* coLay = new QFormLayout(calObjPropsCard_);
    coLay->setContentsMargins(6, 8, 6, 6);
    coLay->setSpacing(5);

    auto* hintLbl = new QLabel("Click any text on the calendar to style it.", calObjPropsCard_);
    hintLbl->setStyleSheet("color: #9ca3af; font-size: 11px;");
    hintLbl->setWordWrap(true);
    coLay->addRow(hintLbl);

    propCalPart_ = new QComboBox(calObjPropsCard_);
    populateCalPartCombo(propCalPart_, false);
    connect(propCalPart_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (updatingProps_ || idx < 0) return;
        activeCalSubPart_ = propCalPart_->currentData().toString();
        if (auto* obj = findSelectedObject()) {
            if (scene_) scene_->setActiveSubPart(QString::fromStdString(obj->id), activeCalSubPart_);
            syncPropertiesPanel(QString::fromStdString(obj->id));
        }
    });

    propCalFont_ = makeFontCombo(calObjPropsCard_);
    auto commitCalPropFont = [this]() {
        if (updatingProps_) return;
        QString fam = propCalFont_->currentText().trimmed();
        if (fam.isEmpty()) return;
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
        std::string key = calPartPrefix(activeCalSubPart_) + "Font";
        if (QString::fromStdString(parseMetaStrSafe(*obj, key)) == fam) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata[key] = fam.toStdString();
        doc_.invalidateApproval();
        pushDocMutation("Calendar Font", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    };
    connect(propCalFont_, &QComboBox::textActivated, this, [commitCalPropFont](const QString&) { commitCalPropFont(); });
    connect(propCalFont_->lineEdit(), &QLineEdit::editingFinished, this, commitCalPropFont);

    auto* cSzRow = new QHBoxLayout();
    cSzRow->setSpacing(3);
    auto* cPDec = new QToolButton(calObjPropsCard_);
    cPDec->setObjectName("ctxToggle"); cPDec->setText("A-"); cPDec->setFocusPolicy(Qt::NoFocus);
    connect(cPDec, &QToolButton::clicked, this, [this]() { stepFontSize(-2); });
    propCalFontSize_ = makeFontSizeCombo(calObjPropsCard_);
    auto commitCalPropSize = [this]() {
        if (updatingProps_) return;
        double pt = parseFontSizePt(propCalFontSize_->currentText());
        if (pt <= 0.5) return;
        setActiveCalPartSizePt(pt);
    };
    connect(propCalFontSize_, &QComboBox::textActivated, this, [commitCalPropSize](const QString&) { commitCalPropSize(); });
    connect(propCalFontSize_->lineEdit(), &QLineEdit::editingFinished, this, commitCalPropSize);
    auto* cPInc = new QToolButton(calObjPropsCard_);
    cPInc->setObjectName("ctxToggle"); cPInc->setText("A+"); cPInc->setFocusPolicy(Qt::NoFocus);
    connect(cPInc, &QToolButton::clicked, this, [this]() { stepFontSize(2); });
    auto* cPAuto = new QToolButton(calObjPropsCard_);
    cPAuto->setObjectName("ctxToggle"); cPAuto->setText("Auto"); cPAuto->setFocusPolicy(Qt::NoFocus);
    cPAuto->setToolTip("Reset this element to automatic template size");
    connect(cPAuto, &QToolButton::clicked, this, [this]() {
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata.erase(calPartPrefix(activeCalSubPart_) + "SizePt");
        doc_.invalidateApproval();
        pushDocMutation("Auto Calendar Font Size", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    });
    cSzRow->addWidget(cPDec);
    cSzRow->addWidget(propCalFontSize_, 1);
    cSzRow->addWidget(cPInc);
    cSzRow->addWidget(cPAuto);

    propCalFontSizeSlider_ = new QSlider(Qt::Horizontal, calObjPropsCard_);
    propCalFontSizeSlider_->setRange(6, 72);
    propCalFontSizeSlider_->setValue(14);
    propCalFontSizeSlider_->setToolTip("Drag to resize selected calendar/legend text live");

    auto* cStRow = new QHBoxLayout();
    cStRow->setSpacing(3);
    propCalBoldBtn_ = makeStyleToggle("bold", "Bold (Ctrl+B)");
    propCalItalicBtn_ = makeStyleToggle("italic", "Italic (Ctrl+I)");
    connect(propCalBoldBtn_, &QToolButton::clicked, this, &MainWindow::toggleTextBold);
    connect(propCalItalicBtn_, &QToolButton::clicked, this, &MainWindow::toggleTextItalic);
    cStRow->addWidget(propCalBoldBtn_);
    cStRow->addWidget(propCalItalicBtn_);
    cStRow->addStretch(1);

    propCalPartColorBtn_ = new QPushButton("Text Color…", calObjPropsCard_);
    propCalPartColorBtn_->setObjectName("secondaryBtn");
    connect(propCalPartColorBtn_, &QPushButton::clicked, this, [this]() { pickCalPartColor(false); });

    propCalSunColorLbl_ = new QLabel("Sunday:", calObjPropsCard_);
    propCalSunColorBtn_ = new QPushButton("Sun / Holiday…", calObjPropsCard_);
    propCalSunColorBtn_->setObjectName("secondaryBtn");
    connect(propCalSunColorBtn_, &QPushButton::clicked, this, [this]() { pickCalPartColor(true); });

    propCalAlignL_ = makeStyleToggle("text_l", "Align Element Left");
    propCalAlignC_ = makeStyleToggle("text_c", "Align Element Center");
    propCalAlignR_ = makeStyleToggle("text_r", "Align Element Right");
    connect(propCalAlignL_, &QToolButton::clicked, this, [this]() { setCalPartAlign("left"); });
    connect(propCalAlignC_, &QToolButton::clicked, this, [this]() { setCalPartAlign("center"); });
    connect(propCalAlignR_, &QToolButton::clicked, this, [this]() { setCalPartAlign("right"); });
    auto* cAlRow = new QHBoxLayout();
    cAlRow->setSpacing(3);
    cAlRow->addWidget(propCalAlignL_);
    cAlRow->addWidget(propCalAlignC_);
    cAlRow->addWidget(propCalAlignR_);
    cAlRow->addStretch(1);

    auto makeCalPosSpin = [&](double minV, double maxV, const QString& sfx) {
        auto* s = new QDoubleSpinBox(calObjPropsCard_);
        s->setRange(minV, maxV);
        s->setDecimals(1);
        s->setSuffix(sfx);
        s->setKeyboardTracking(false);
        return s;
    };
    propCalOffX_ = makeCalPosSpin(-120.0, 120.0, "");
    propCalOffX_->setToolTip("Element Horizontal Offset (mm)");
    propCalOffY_ = makeCalPosSpin(-120.0, 120.0, "");
    propCalOffY_->setToolTip("Element Vertical Offset (mm)");
    propCalRot_ = makeCalPosSpin(-180.0, 180.0, "°");
    propCalRot_->setDecimals(0);
    propCalRot_->setSingleStep(5.0);
    propCalRot_->setToolTip("Element Rotation (°)");
    auto commitCalPosRot = [this]() {
        if (updatingProps_) return;
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
        std::string pfx = calPartPrefix(activeCalSubPart_);
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata[pfx + "OffsetXMm"] = std::to_string(propCalOffX_->value());
        obj->metadata[pfx + "OffsetYMm"] = std::to_string(propCalOffY_->value());
        obj->metadata[pfx + "RotDeg"] = std::to_string(propCalRot_->value());
        doc_.invalidateApproval();
        pushDocMutation("Position / Rotate Element", before);
        refreshCanvas();
    };
    connect(propCalOffX_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [commitCalPosRot](double) { commitCalPosRot(); });
    connect(propCalOffY_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [commitCalPosRot](double) { commitCalPosRot(); });
    connect(propCalRot_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [commitCalPosRot](double) { commitCalPosRot(); });
    auto* cResetPosBtn = new QToolButton(calObjPropsCard_);
    cResetPosBtn->setObjectName("ctxToggle");
    cResetPosBtn->setText("0");
    cResetPosBtn->setToolTip("Reset element offset and rotation");
    cResetPosBtn->setFocusPolicy(Qt::NoFocus);
    connect(cResetPosBtn, &QToolButton::clicked, this, &MainWindow::resetCalSubPartPosRot);
    auto* cPrRow = new QHBoxLayout();
    cPrRow->setSpacing(2);
    cPrRow->addWidget(new QLabel("X", calObjPropsCard_));
    cPrRow->addWidget(propCalOffX_, 1);
    cPrRow->addWidget(new QLabel("Y", calObjPropsCard_));
    cPrRow->addWidget(propCalOffY_, 1);
    cPrRow->addWidget(new QLabel("R", calObjPropsCard_));
    cPrRow->addWidget(propCalRot_, 1);
    cPrRow->addWidget(cResetPosBtn);

    propCalColorBtn_ = new QPushButton("Header Accent…", calObjPropsCard_);
    propCalColorBtn_->setObjectName("secondaryBtn");
    connect(propCalColorBtn_, &QPushButton::clicked, this, &MainWindow::pickCalHeaderAccentColor);

    auto* applyAllBtn = new QPushButton("Apply Typography to All Pages", calObjPropsCard_);
    applyAllBtn->setObjectName("secondaryBtn");
    applyAllBtn->setToolTip("Copy all customized calendar/legend font settings to every page in this project");
    connect(applyAllBtn, &QPushButton::clicked, this, &MainWindow::applyCalTypographyToAllPages);

    auto* openCalTab = new QPushButton("Open Calendar Settings →", calObjPropsCard_);
    openCalTab->setObjectName("secondaryBtn");
    connect(openCalTab, &QPushButton::clicked, this, [this]() { if (rightTabs_) rightTabs_->setCurrentIndex(1); });

    coLay->addRow("Element:", propCalPart_);
    coLay->addRow("Font:", propCalFont_);
    coLay->addRow("Size:", cSzRow);
    coLay->addRow("", propCalFontSizeSlider_);
    coLay->addRow("Style:", cStRow);
    coLay->addRow("Align:", cAlRow);
    coLay->addRow("Pos/R:", cPrRow);
    coLay->addRow("Color:", propCalPartColorBtn_);
    coLay->addRow("", makeSwatchGrid(calObjPropsCard_));
    coLay->addRow(propCalSunColorLbl_, propCalSunColorBtn_);
    coLay->addRow("Accent:", propCalColorBtn_);
    coLay->addRow(applyAllBtn);
    coLay->addRow(openCalTab);
    pLay->addWidget(calObjPropsCard_);

    // Card 5: Compact Transform (shown whenever an object is selected)
    transformCard_ = new QGroupBox("TRANSFORM", propsBody);
    auto* trGrid = new QGridLayout(transformCard_);
    trGrid->setContentsMargins(6, 8, 6, 6);
    trGrid->setHorizontalSpacing(5);
    trGrid->setVerticalSpacing(5);

    auto makeMmSpin = [&](QWidget* par, double minV, double maxV) {
        auto* s = new QDoubleSpinBox(par);
        s->setRange(minV, maxV);
        s->setDecimals(1);
        s->setSuffix(" mm");
        s->setKeyboardTracking(false);
        return s;
    };
    propX_ = makeMmSpin(transformCard_, -500, 2000);
    propY_ = makeMmSpin(transformCard_, -500, 2000);
    propW_ = makeMmSpin(transformCard_, 1, 2000);
    propH_ = makeMmSpin(transformCard_, 1, 2000);
    propRotation_ = new QDoubleSpinBox(transformCard_);
    propRotation_->setRange(-180.0, 180.0);
    propRotation_->setSingleStep(5.0);
    propRotation_->setDecimals(1);
    propRotation_->setSuffix("°");
    propRotation_->setKeyboardTracking(false);
    propLock_ = new QCheckBox("Lock (Ctrl+L)", transformCard_);

    trGrid->addWidget(new QLabel("X", transformCard_), 0, 0);
    trGrid->addWidget(propX_, 0, 1);
    trGrid->addWidget(new QLabel("Y", transformCard_), 0, 2);
    trGrid->addWidget(propY_, 0, 3);
    trGrid->addWidget(new QLabel("W", transformCard_), 1, 0);
    trGrid->addWidget(propW_, 1, 1);
    trGrid->addWidget(new QLabel("H", transformCard_), 1, 2);
    trGrid->addWidget(propH_, 1, 3);
    trGrid->addWidget(new QLabel("R°", transformCard_), 2, 0);
    trGrid->addWidget(propRotation_, 2, 1);
    trGrid->addWidget(propLock_, 2, 2, 1, 2);

    propOpacitySlider_ = new QSlider(Qt::Horizontal, transformCard_);
    propOpacitySlider_->setRange(5, 100);
    propOpacitySlider_->setValue(100);
    propOpacityLbl_ = new QLabel("100%", transformCard_);
    propOpacityLbl_->setFixedWidth(36);
    trGrid->addWidget(new QLabel("Op", transformCard_), 3, 0);
    trGrid->addWidget(propOpacitySlider_, 3, 1, 1, 2);
    trGrid->addWidget(propOpacityLbl_, 3, 3);

    auto* alignRow = new QHBoxLayout();
    alignRow->setSpacing(2);
    auto addSmallAlign = [&](const char* ico, const char* tip, int mode) {
        auto* b = new QToolButton(transformCard_);
        b->setIcon(makeIcon(ico, ic, 14));
        b->setToolTip(tip);
        connect(b, &QToolButton::clicked, this, [this, mode]() { alignSelected(mode); });
        alignRow->addWidget(b);
    };
    addSmallAlign("align_l",  "Align Left", 0);
    addSmallAlign("center_h", "Center Horizontal", 1);
    addSmallAlign("align_r",  "Align Right", 2);
    addSmallAlign("align_t",  "Align Top", 3);
    addSmallAlign("center_v", "Center Vertical", 4);
    addSmallAlign("align_b",  "Align Bottom", 5);
    alignRow->addStretch(1);
    trGrid->addLayout(alignRow, 4, 0, 1, 4);
    pLay->addWidget(transformCard_);
    pLay->addStretch(1);

    propsScroll->setWidget(propsBody);
    rightTabs_->addTab(propsScroll, makeIcon("tab_props", ic, 14), "Properties");

    // Live opacity slider helper shared between Properties and Layers panel
    auto wireOpacitySlider = [&](QSlider* sl) {
        connect(sl, &QSlider::sliderPressed, this, [this]() {
            sliderDragging_ = true;
            sliderBeforeSnap_ = DocumentLayoutSnapshot::capture(doc_);
        });
        connect(sl, &QSlider::valueChanged, this, [this](int val) {
            if (propOpacityLbl_) propOpacityLbl_->setText(QString::number(val) + "%");
            if (layerOpacityLbl_) layerOpacityLbl_->setText(QString::number(val) + "%");
            if (updatingProps_) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            updatingProps_ = true;
            if (propOpacitySlider_ && propOpacitySlider_->value() != val) propOpacitySlider_->setValue(val);
            if (layerOpacitySlider_ && layerOpacitySlider_->value() != val) layerOpacitySlider_->setValue(val);
            if (ctxImgOpacity_ && ctxImgOpacity_->value() != val) ctxImgOpacity_->setValue(val);
            if (ctxShapeOpacity_ && ctxShapeOpacity_->value() != val) ctxShapeOpacity_->setValue(val);
            updatingProps_ = false;
            obj->opacity = val / 100.0;
            refreshCanvas();
        });
        connect(sl, &QSlider::sliderReleased, this, [this]() {
            if (sliderDragging_) {
                sliderDragging_ = false;
                doc_.invalidateApproval();
                pushDocMutation("Adjust Opacity", std::move(sliderBeforeSnap_));
            }
        });
    };
    wireOpacitySlider(propOpacitySlider_);

    // Live font size slider for Text / VariableText (single-step undo)
    connect(propFontSizeSlider_, &QSlider::sliderPressed, this, [this]() {
        sliderDragging_ = true;
        sliderBeforeSnap_ = DocumentLayoutSnapshot::capture(doc_);
    });
    connect(propFontSizeSlider_, &QSlider::valueChanged, this, [this](int val) {
        if (updatingProps_) return;
        QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
        bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                          selLen > 0 && selLen < totalLen;
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
        if (hasPartial && selOid.toStdString() == obj->id) {
            auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
            richtext::TextSpan patch;
            patch.sizePt = static_cast<double>(val);
            auto updated = richtext::applySpanStyle(spans, richtext::utf8CodepointLength(obj->text),
                                                    selStart, selLen, patch);
            std::string ser = richtext::serializeSpans(updated);
            if (ser.empty()) obj->metadata.erase("richRuns");
            else obj->metadata["richRuns"] = std::move(ser);
        } else {
            obj->metadata["fontSizePt"] = std::to_string(val);
            auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
            if (!spans.empty()) {
                auto cleared = richtext::clearSpanProperty(spans, false, true, false, false, false);
                std::string ser = richtext::serializeSpans(cleared);
                if (ser.empty()) obj->metadata.erase("richRuns");
                else obj->metadata["richRuns"] = std::move(ser);
            }
        }
        updatingProps_ = true;
        setFontSizeComboText(propFontSize_, val);
        setFontSizeComboText(ctxFontSize_, val);
        updatingProps_ = false;
        refreshCanvas();
        if (hasPartial && fromPropBox && propText_) {
            QTextCursor c = propText_->textCursor();
            c.setPosition(selStart);
            c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(c);
        }
    });
    connect(propFontSizeSlider_, &QSlider::sliderReleased, this, [this]() {
        if (sliderDragging_) {
            sliderDragging_ = false;
            doc_.invalidateApproval();
            pushDocMutation("Font Size", std::move(sliderBeforeSnap_));
        }
    });

    // Live font size slider for Calendar / Legend sub-part (single-step undo)
    connect(propCalFontSizeSlider_, &QSlider::sliderPressed, this, [this]() {
        sliderDragging_ = true;
        sliderBeforeSnap_ = DocumentLayoutSnapshot::capture(doc_);
    });
    connect(propCalFontSizeSlider_, &QSlider::valueChanged, this, [this](int val) {
        if (updatingProps_) return;
        auto* obj = findSelectedObject();
        if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
        obj->metadata[calPartPrefix(activeCalSubPart_) + "SizePt"] = std::to_string(val);
        updatingProps_ = true;
        setFontSizeComboText(propCalFontSize_, val);
        setFontSizeComboText(ctxCalFontSize_, val);
        updatingProps_ = false;
        refreshCanvas();
    });
    connect(propCalFontSizeSlider_, &QSlider::sliderReleased, this, [this]() {
        if (sliderDragging_) {
            sliderDragging_ = false;
            doc_.invalidateApproval();
            pushDocMutation("Calendar Font Size", std::move(sliderBeforeSnap_));
        }
    });

    // Connect all live property controls
    connect(propX_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propY_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propW_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propH_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propRotation_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propLock_, &QCheckBox::toggled, this, applyProp);
    connect(propText_, &QPlainTextEdit::textChanged, this, [this]() {
        if (!updatingProps_ && propTextTimer_) propTextTimer_->start();
    });
    auto commitPropFont = [this]() {
        if (updatingProps_) return;
        QString fam = propFont_->currentText().trimmed();
        if (fam.isEmpty()) return;
        setActiveFontFamily(fam);
    };
    connect(propFont_, &QComboBox::textActivated, this, [commitPropFont](const QString&) { commitPropFont(); });
    connect(propFont_->lineEdit(), &QLineEdit::editingFinished, this, commitPropFont);
    auto commitPropSize = [this]() {
        if (updatingProps_) return;
        double pt = parseFontSizePt(propFontSize_->currentText());
        if (pt <= 0.5) return;
        setActiveTextSizePt(pt);
    };
    connect(propFontSize_, &QComboBox::textActivated, this, [commitPropSize](const QString&) { commitPropSize(); });
    connect(propFontSize_->lineEdit(), &QLineEdit::editingFinished, this, commitPropSize);
    connect(propBoldBtn_, &QToolButton::clicked, this, applyProp);
    connect(propItalicBtn_, &QToolButton::clicked, this, applyProp);
    connect(propUnderlineBtn_, &QToolButton::clicked, this, applyProp);
    connect(propStrikeBtn_, &QToolButton::clicked, this, applyProp);
    connect(propUpperBtn_, &QToolButton::clicked, this, applyProp);
    connect(propAlign_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propTracking_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(propLineHeight_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(propTextOutline_, &QCheckBox::toggled, this, applyProp);
    connect(propStrokeWidth_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propTextShadow_, &QCheckBox::toggled, this, applyProp);
    connect(propShadowOffset_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propTextBg_, &QCheckBox::toggled, this, applyProp);
    connect(propShapeVariant_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propCornerRadius_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propClipShape_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(imgGradMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(imgCropL_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgCropT_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgCropR_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgCropB_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgGray_, &QCheckBox::toggled, this, applyProp);
    connect(imgPreset_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(imgFlipHBtn_, &QToolButton::clicked, this, applyProp);
    connect(imgFlipVBtn_, &QToolButton::clicked, this, applyProp);

    // ---- Tab 2: Calendar Settings (live toggles!) ----
    auto* calScroll = new QScrollArea(rightTabs_);
    calScroll->setObjectName("propsScroll");
    calScroll->setWidgetResizable(true);
    calScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* calWidget = new QWidget(calScroll);
    calWidget->setObjectName("dockBody");
    auto* cForm = new QFormLayout(calWidget);
    cForm->setContentsMargins(8, 8, 8, 8);
    cForm->setSpacing(5);
    calYear_ = new QSpinBox(calWidget); calYear_->setRange(1900, 2199); calYear_->setValue(2027);
    calStartMonth_ = new QSpinBox(calWidget); calStartMonth_->setRange(1, 12); calStartMonth_->setValue(1);
    calCount_ = new QSpinBox(calWidget); calCount_->setRange(1, 24); calCount_->setValue(12);
    calWeekStart_ = new QComboBox(calWidget); calWeekStart_->addItems({"Sunday", "Monday"});
    calNumeral_ = new QComboBox(calWidget);
    calNumeral_->addItems({"Latin (0-9)", "Meitei Mayek", "Bengali", "Devanagari"});
    calThabanScript_ = new QComboBox(calWidget);
    calThabanScript_->addItems({"Meitei Mayek (ꯄꯣꯏꯅꯨ)", "Bengali (পোইনু)", "English (Poinu)"});
    calFixed6_ = new QCheckBox("Fixed 6-row grid", calWidget);
    calCompact5_ = new QCheckBox("Compact 5-row wrap (24/31)", calWidget);
    calBilingualDow_ = new QCheckBox("Bilingual weekday headers", calWidget); calBilingualDow_->setChecked(true);
    calIso_ = new QCheckBox("Show ISO week numbers", calWidget);
    calShowHol_ = new QCheckBox("Show holidays", calWidget); calShowHol_->setChecked(true);
    calShowThaban_ = new QCheckBox("Show Thaban lunar labels", calWidget); calShowThaban_->setChecked(true);
    calShowAdjacent_ = new QCheckBox("Show adjacent month dates", calWidget);
    calShowAdjacent_->setChecked(showAdjacentDates_);
    auto* regenBtn = new QPushButton("Regenerate Calendar Dates", calWidget);
    connect(regenBtn, &QPushButton::clicked, this, &MainWindow::regenerateCalendarFromInspector);

    // Display options update canvas LIVE
    connect(calShowHol_, &QCheckBox::toggled, this, [this](bool v) { showHolidays_ = v; refreshCanvas(); });
    connect(calShowThaban_, &QCheckBox::toggled, this, [this](bool v) { showThaban_ = v; refreshCanvas(); });
    connect(calShowAdjacent_, &QCheckBox::toggled, this, [this](bool v) { showAdjacentDates_ = v; refreshCanvas(); });
    connect(calBilingualDow_, &QCheckBox::toggled, this, [this](bool v) { bilingualWeekdays_ = v; refreshCanvas(); });
    connect(calIso_, &QCheckBox::toggled, this, [this](bool v) { showIsoWeeks_ = v; refreshCanvas(); });
    connect(calNumeral_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        numeralScript_ = static_cast<localization::NumeralScript>(idx);
        refreshCanvas();
    });
    connect(calThabanScript_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int ti) {
        thabanScript_ = (ti == 0) ? localization::LocaleId::MniMtei
                                  : (ti == 1 ? localization::LocaleId::MniBeng : localization::LocaleId::En);
        secondaryWeekdayLocale_ = (ti == 0) ? localization::LocaleId::MniMtei : localization::LocaleId::MniBeng;
        refreshCanvas();
    });

    cForm->addRow("Year:", calYear_);
    cForm->addRow("Start Month:", calStartMonth_);
    cForm->addRow("Months:", calCount_);
    cForm->addRow("Week Start:", calWeekStart_);
    cForm->addRow("Numerals:", calNumeral_);
    cForm->addRow("Thaban:", calThabanScript_);
    cForm->addRow("", calFixed6_);
    cForm->addRow("", calCompact5_);
    cForm->addRow("", calBilingualDow_);
    cForm->addRow("", calIso_);
    cForm->addRow("", calShowHol_);
    cForm->addRow("", calShowThaban_);
    cForm->addRow("", calShowAdjacent_);
    cForm->addRow("", regenBtn);

    // ---- FOGRA39L CMYK Print Color Themes ----
    auto* themeBox = new QGroupBox("PRINT COLOR THEMES (CMYK)", calWidget);
    auto* tLay = new QVBoxLayout(themeBox);
    tLay->setContentsMargins(6, 8, 6, 6);
    tLay->setSpacing(5);

    auto* thForm = new QFormLayout();
    thForm->setSpacing(4);
    themeGroup_ = new QComboBox(themeBox);
    for (const auto& g : color::paletteGroups()) {
        themeGroup_->addItem(QString::fromStdString(g));
    }
    themePalette_ = new QComboBox(themeBox);
    themePalette_->setIconSize(QSize(48, 12));
    thForm->addRow("Group:", themeGroup_);
    thForm->addRow("Theme:", themePalette_);
    tLay->addLayout(thForm);

    auto* chipRow = new QHBoxLayout();
    chipRow->setSpacing(3);
    for (int i = 0; i < 6; ++i) {
        auto* chip = new QLabel(themeBox);
        chip->setFixedHeight(18);
        chip->setMinimumWidth(24);
        chip->setStyleSheet("background: #334155; border: 1px solid #475569; border-radius: 3px;");
        chipRow->addWidget(chip, 1);
        themeSwatchChips_[static_cast<size_t>(i)] = chip;
    }
    tLay->addLayout(chipRow);

    themeContrastLbl_ = new QLabel("Contrast: —", themeBox);
    themeContrastLbl_->setStyleSheet("color: #9ca3af; font-size: 11px;");
    tLay->addWidget(themeContrastLbl_);

    auto* applyRow = new QHBoxLayout();
    applyRow->setSpacing(4);
    auto* applyPageBtn = new QPushButton("Apply Page", themeBox);
    auto* applyThemeAllBtn = new QPushButton("All Pages", themeBox);
    applyThemeAllBtn->setObjectName("secondaryBtn");
    auto* aseBtn = new QPushButton(".ASE…", themeBox);
    aseBtn->setObjectName("secondaryBtn");
    aseBtn->setToolTip("Export CMYK palette as Adobe Swatch Exchange (.ase)");
    applyRow->addWidget(applyPageBtn, 1);
    applyRow->addWidget(applyThemeAllBtn, 1);
    applyRow->addWidget(aseBtn);
    tLay->addLayout(applyRow);

    auto populateThemePalettes = [this]() {
        if (!themeGroup_ || !themePalette_) return;
        currentThemePalettes_ = color::palettesForGroup(themeGroup_->currentText().toStdString(), 36);
        themePalette_->blockSignals(true);
        themePalette_->clear();
        for (const auto& pal : currentThemePalettes_) {
            QPixmap pm(48, 12);
            pm.fill(Qt::transparent);
            QPainter pp(&pm);
            const color::CmykColor cols[6] = {pal.heading, pal.subheading, pal.bodyText, pal.accent, pal.background, pal.secondaryBg};
            for (int i = 0; i < 6; ++i) {
                auto rgb = fograLut_.cmykToRgb(cols[i]);
                pp.fillRect(i * 8, 0, 8, 12, QColor(rgb.r, rgb.g, rgb.b));
            }
            pp.end();
            themePalette_->addItem(QIcon(pm), QString::fromStdString(pal.name));
        }
        themePalette_->blockSignals(false);
        refreshPrintThemePreview();
    };
    connect(themeGroup_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [populateThemePalettes](int) {
        populateThemePalettes();
    });
    connect(themePalette_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        refreshPrintThemePreview();
    });
    connect(applyPageBtn, &QPushButton::clicked, this, [this]() {
        int idx = themePalette_->currentIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < currentThemePalettes_.size()) {
            applyPrintTheme(currentThemePalettes_[static_cast<size_t>(idx)], false);
        }
    });
    connect(applyThemeAllBtn, &QPushButton::clicked, this, [this]() {
        int idx = themePalette_->currentIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < currentThemePalettes_.size()) {
            applyPrintTheme(currentThemePalettes_[static_cast<size_t>(idx)], true);
        }
    });
    connect(aseBtn, &QPushButton::clicked, this, &MainWindow::exportCurrentPrintThemeAse);
    populateThemePalettes();

    cForm->addRow(themeBox);
    calScroll->setWidget(calWidget);
    rightTabs_->addTab(calScroll, makeIcon("tab_cal", ic, 14), "Calendar");

    // ---- Tab 3: Insert Modules & Guides ----
    auto* insScroll = new QScrollArea(rightTabs_);
    insScroll->setObjectName("propsScroll");
    insScroll->setWidgetResizable(true);
    insScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* insBody = new QWidget(insScroll);
    insBody->setObjectName("dockBody");
    auto* insLay = new QVBoxLayout(insBody);
    insLay->setContentsMargins(8, 8, 8, 8);
    insLay->setSpacing(6);

    auto* modBox = new QGroupBox("QUICK MODULES", insBody);
    auto* mLay = new QGridLayout(modBox);
    mLay->setContentsMargins(6, 8, 6, 6);
    mLay->setSpacing(4);
    struct ModDef { const char* id; const char* label; };
    static constexpr ModDef kModules[] = {
        {"header",         "+ Header"},
        {"footer",         "+ Footer"},
        {"calendar-month", "+ Month Grid"},
        {"hero-image",     "+ Hero Image"},
        {"photo-collage",  "+ 3-Photo Strip"},
        {"holiday-legend", "+ Holiday Box"},
        {"branding-block", "+ Brand Block"},
        {"dept-strip",     "+ Dept Strip"},
        {"notes-box",      "+ Notes Box"}
    };
    for (int i = 0; i < 9; ++i) {
        auto* btn = new QPushButton(kModules[i].label, modBox);
        btn->setObjectName("secondaryBtn");
        QString id = kModules[i].id;
        connect(btn, &QPushButton::clicked, this, [this, id]() { insertModule(id); });
        mLay->addWidget(btn, i / 2, i % 2);
    }
    insLay->addWidget(modBox);

    auto* gdBox = new QGroupBox("GUIDES && GRID", insBody);
    auto* gForm = new QFormLayout(gdBox);
    gForm->setContentsMargins(6, 8, 6, 6);
    gForm->setSpacing(5);
    gdGridChk_ = new QCheckBox("Snap Grid (Ctrl+')", gdBox); gdGridChk_->setChecked(showGrid_);
    gdStep_ = new QDoubleSpinBox(gdBox); gdStep_->setRange(2.0, 100.0); gdStep_->setValue(gridStepMm_); gdStep_->setSuffix(" mm");
    gdCols_ = new QSpinBox(gdBox); gdCols_->setRange(0, 12); gdCols_->setValue(guideColumns_);
    gdRows_ = new QSpinBox(gdBox); gdRows_->setRange(0, 12); gdRows_->setValue(guideRows_);
    gdGutter_ = new QDoubleSpinBox(gdBox); gdGutter_->setRange(0.0, 30.0); gdGutter_->setValue(guideGutterMm_); gdGutter_->setSuffix(" mm");
    gdCenter_ = new QCheckBox("Center Guides", gdBox); gdCenter_->setChecked(showCenterGuides_);
    gdSafe_ = new QCheckBox("Safe Margin Box", gdBox); gdSafe_->setChecked(showSafe_);
    gdBleed_ = new QCheckBox("Bleed Box", gdBox); gdBleed_->setChecked(showBleed_);

    auto applyGuides = [this]() {
        showGrid_ = gdGridChk_->isChecked();
        gridStepMm_ = gdStep_->value();
        guideColumns_ = gdCols_->value();
        guideRows_ = gdRows_->value();
        guideGutterMm_ = gdGutter_->value();
        showCenterGuides_ = gdCenter_->isChecked();
        showSafe_ = gdSafe_->isChecked();
        showBleed_ = gdBleed_->isChecked();
        if (ctxGridToggle_) ctxGridToggle_->setChecked(showGrid_);
        if (ctxGuideToggle_) ctxGuideToggle_->setChecked(guideColumns_ > 0 || showCenterGuides_);
        if (ctxBleedToggle_) ctxBleedToggle_->setChecked(showBleed_);
        if (emptyGridChk_) emptyGridChk_->setChecked(showGrid_);
        if (emptyGuidesChk_) emptyGuidesChk_->setChecked(guideColumns_ > 0 || showCenterGuides_);
        if (emptyBleedChk_) emptyBleedChk_->setChecked(showBleed_);
        refreshCanvas();
    };
    connect(gdGridChk_, &QCheckBox::toggled, this, applyGuides);
    connect(gdStep_, &QDoubleSpinBox::editingFinished, this, applyGuides);
    connect(gdCols_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyGuides);
    connect(gdRows_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyGuides);
    connect(gdGutter_, &QDoubleSpinBox::editingFinished, this, applyGuides);
    connect(gdCenter_, &QCheckBox::toggled, this, applyGuides);
    connect(gdSafe_, &QCheckBox::toggled, this, applyGuides);
    connect(gdBleed_, &QCheckBox::toggled, this, applyGuides);

    gForm->addRow("", gdGridChk_);
    gForm->addRow("Step:", gdStep_);
    gForm->addRow("Columns:", gdCols_);
    gForm->addRow("Rows:", gdRows_);
    gForm->addRow("Gutter:", gdGutter_);
    gForm->addRow("", gdCenter_);
    gForm->addRow("", gdSafe_);
    gForm->addRow("", gdBleed_);
    insLay->addWidget(gdBox);
    insLay->addStretch(1);
    insScroll->setWidget(insBody);
    rightTabs_->addTab(insScroll, makeIcon("tab_modules", ic, 14), "Insert");

    // ---- Always-Visible Bottom Photoshop Layers Panel ----
    auto* layersPane = new QWidget(splitter);
    layersPane->setObjectName("dockBody");
    auto* lLay = new QVBoxLayout(layersPane);
    lLay->setContentsMargins(8, 6, 8, 6);
    lLay->setSpacing(5);

    auto* lHdr = new QHBoxLayout();
    auto* lTitle = new QLabel("LAYERS", layersPane);
    lTitle->setObjectName("sectionHdr");
    layerOpacitySlider_ = new QSlider(Qt::Horizontal, layersPane);
    layerOpacitySlider_->setRange(5, 100);
    layerOpacitySlider_->setValue(100);
    layerOpacitySlider_->setToolTip("Selected Layer Opacity (keys 1-9, 0)");
    layerOpacityLbl_ = new QLabel("100%", layersPane);
    layerOpacityLbl_->setFixedWidth(34);
    wireOpacitySlider(layerOpacitySlider_);
    lHdr->addWidget(lTitle);
    lHdr->addSpacing(6);
    lHdr->addWidget(new QLabel("Op:", layersPane));
    lHdr->addWidget(layerOpacitySlider_, 1);
    lHdr->addWidget(layerOpacityLbl_);
    lLay->addLayout(lHdr);

    layersList_ = new QListWidget(layersPane);
    layersList_->setAlternatingRowColors(true);
    lLay->addWidget(layersList_, 1);

    auto* lBar = new QHBoxLayout();
    lBar->setSpacing(3);
    auto addLayerBtn = [&](const char* iconName, const char* tip, auto fn, bool danger = false) {
        auto* b = new QToolButton(layersPane);
        b->setIcon(makeIcon(iconName, danger ? QColor("#f87171") : ic, 15));
        b->setToolTip(tip);
        b->setFixedHeight(24);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, fn);
        lBar->addWidget(b);
    };
    addLayerBtn("eye",       "Hide / Show Layer (Ctrl+,)", &MainWindow::toggleSelectedVisibility);
    addLayerBtn("lock",      "Lock / Unlock Layer (Ctrl+L)", &MainWindow::toggleSelectedLock);
    addLayerBtn("up",        "Bring Forward (Ctrl+])", [this]() { stepLayerOrder(1); });
    addLayerBtn("down",      "Send Backward (Ctrl+[)", [this]() { stepLayerOrder(-1); });
    addLayerBtn("duplicate", "Duplicate Layer (Ctrl+J)", &MainWindow::duplicateSelectedObject);
    addLayerBtn("trash",     "Delete Layer (Del)", &MainWindow::deleteSelectedObject, true);
    lLay->addLayout(lBar);

    connect(layersList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || !scene_) return;
        scene_->selectObjectById(item->data(Qt::UserRole).toString());
    });
    connect(layersList_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item || !scene_) return;
        QString oid = item->data(Qt::UserRole).toString();
        scene_->selectObjectById(oid);
        if (!scene_->beginInlineTextEdit(oid)) {
            toggleSelectedVisibility();
        }
    });

    splitter->addWidget(rightTabs_);
    splitter->addWidget(layersPane);
    splitter->setStretchFactor(0, 68);
    splitter->setStretchFactor(1, 32);
    splitter->setSizes({470, 220});
    rightDock_->setWidget(splitter);
    addDockWidget(Qt::RightDockWidgetArea, rightDock_);

    // Slim Bottom Page Filmstrip
    pagesDock_ = new QDockWidget("Pages", this);
    auto* pContainer = new QWidget(pagesDock_);
    pContainer->setObjectName("dockBody");
    auto* pagesLay = new QHBoxLayout(pContainer);
    pagesLay->setContentsMargins(6, 3, 6, 3);
    pagesList_ = new QListWidget(pContainer);
    pagesList_->setViewMode(QListView::IconMode);
    pagesList_->setFlow(QListView::LeftToRight);
    pagesList_->setWrapping(false);
    pagesList_->setMovement(QListView::Static);
    pagesList_->setResizeMode(QListView::Adjust);
    pagesList_->setIconSize(QSize(64, 48));
    pagesList_->setGridSize(QSize(82, 72));
    pagesList_->setSpacing(3);
    pagesList_->setFixedHeight(80);
    connect(pagesList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && static_cast<size_t>(row) < doc_.pages.size()) {
            currentPageIndex_ = static_cast<size_t>(row);
            refreshCanvas();
            syncPropertiesPanel("");
            updateStatusBar();
        }
    });
    pagesLay->addWidget(pagesList_, 1);

    auto* dupBtn = new QPushButton("+ Page", pContainer);
    dupBtn->setIcon(makeIcon("duplicate", ic, 14));
    dupBtn->setObjectName("secondaryBtn");
    dupBtn->setToolTip("Duplicate current page");
    connect(dupBtn, &QPushButton::clicked, this, [this]() {
        if (currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        auto copy = doc_.pages[currentPageIndex_];
        copy.id += "-copy-" + std::to_string(doc_.pages.size() + 1);
        copy.name += " Copy";
        doc_.pages.insert(doc_.pages.begin() + static_cast<ptrdiff_t>(currentPageIndex_ + 1), copy);
        pushDocMutation("Duplicate Page", before);
        refreshPagesList();
    });
    pagesLay->addWidget(dupBtn);
    pagesDock_->setWidget(pContainer);
    addDockWidget(Qt::BottomDockWidgetArea, pagesDock_);
}

void MainWindow::syncSwatchButton(QPushButton* btn, const document::Color& c) {
    if (!btn) return;
    QString hex = QString::fromStdString(export_engine::SvgExporter::colorToCssHex(c));
    QColor qc(hex);
    double luma = 0.299 * qc.red() + 0.587 * qc.green() + 0.114 * qc.blue();
    QString fg = (luma > 160.0) ? "#0f172a" : "#ffffff";
    btn->setStyleSheet(QString("background-color: %1; color: %2; border: 1px solid #71717a; border-radius: 4px; font-weight: 600;")
                           .arg(hex, fg));
}

void MainWindow::populateCalPartCombo(QComboBox* cb, bool isLegend) {
    if (!cb) return;
    bool wasBlocked = cb->blockSignals(true);
    cb->clear();
    if (isLegend) {
        cb->addItem("Legend Heading", "legendTitle");
        cb->addItem("Legend Items",   "legendBody");
    } else {
        cb->addItem("Month Title",     "monthTitle");
        cb->addItem("Bilingual Month", "subMonth");
        cb->addItem("Weekday Headers", "weekday");
        cb->addItem("Date Numbers",    "dateNum");
        cb->addItem("Thaban Lunar",    "thaban");
        cb->addItem("Cell Holidays",   "holidayCell");
    }
    cb->blockSignals(wasBlocked);
}

void MainWindow::syncCalTypographyControls(const document::DocObject* obj) {
    if (!obj) return;
    bool isLegend = (obj->kind == document::ObjectKind::Legend);
    auto ensureValidPart = [&]() {
        if (isLegend) {
            if (activeCalSubPart_ != "legendTitle" && activeCalSubPart_ != "legendBody") {
                activeCalSubPart_ = "legendTitle";
            }
        } else {
            if (activeCalSubPart_ != "monthTitle" && activeCalSubPart_ != "subMonth" &&
                activeCalSubPart_ != "weekday" && activeCalSubPart_ != "dateNum" &&
                activeCalSubPart_ != "thaban" && activeCalSubPart_ != "holidayCell") {
                activeCalSubPart_ = "monthTitle";
            }
        }
    };
    ensureValidPart();

    if (ctxCalPart_) {
        bool needRepop = (ctxCalPart_->count() != (isLegend ? 2 : 6));
        if (needRepop) populateCalPartCombo(ctxCalPart_, isLegend);
        int idx = ctxCalPart_->findData(activeCalSubPart_);
        ctxCalPart_->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    if (propCalPart_) {
        bool needRepop = (propCalPart_->count() != (isLegend ? 2 : 6));
        if (needRepop) populateCalPartCombo(propCalPart_, isLegend);
        int idx = propCalPart_->findData(activeCalSubPart_);
        propCalPart_->setCurrentIndex(idx >= 0 ? idx : 0);
    }

    std::string pfx = calPartPrefix(activeCalSubPart_);
    QString fam = QString::fromStdString(parseMetaStrSafe(*obj, pfx + "Font", "Noto Sans"));
    if (ctxCalFont_) ctxCalFont_->setCurrentText(fam);
    if (propCalFont_) propCalFont_->setCurrentText(fam);

    double effPt = effectiveCalPartSizePt(*obj, activeCalSubPart_);
    setFontSizeComboText(ctxCalFontSize_, effPt);
    setFontSizeComboText(propCalFontSize_, effPt);
    if (propCalFontSizeSlider_) {
        propCalFontSizeSlider_->setValue(std::clamp(static_cast<int>(std::round(effPt)), 6, 72));
    }

    bool defBold = (activeCalSubPart_ == "monthTitle" || activeCalSubPart_ == "weekday" ||
                    activeCalSubPart_ == "dateNum" || activeCalSubPart_ == "holidayCell" ||
                    activeCalSubPart_ == "legendTitle");
    bool isBold = (parseMetaStrSafe(*obj, pfx + "Bold", defBold ? "1" : "0") == "1");
    bool isItalic = (parseMetaStrSafe(*obj, pfx + "Italic", "0") == "1");
    bool allowBold = (activeCalSubPart_ != "subMonth" && activeCalSubPart_ != "thaban");
    bool allowItalic = (activeCalSubPart_ != "thaban" && activeCalSubPart_ != "holidayCell");

    if (ctxCalBold_) { ctxCalBold_->setEnabled(allowBold); ctxCalBold_->setChecked(isBold); }
    if (propCalBoldBtn_) { propCalBoldBtn_->setEnabled(allowBold); propCalBoldBtn_->setChecked(isBold); }
    if (ctxCalItalic_) { ctxCalItalic_->setEnabled(allowItalic); ctxCalItalic_->setChecked(isItalic); }
    if (propCalItalicBtn_) { propCalItalicBtn_->setEnabled(allowItalic); propCalItalicBtn_->setChecked(isItalic); }

    auto defaultPartHex = [&]() -> std::string {
        if (activeCalSubPart_ == "monthTitle" || activeCalSubPart_ == "subMonth") return "#FFFFFF";
        if (activeCalSubPart_ == "weekday") return "#1E293B";
        if (activeCalSubPart_ == "dateNum") return "#0F172A";
        if (activeCalSubPart_ == "thaban") return "#475569";
        if (activeCalSubPart_ == "holidayCell") return "#C00000";
        if (activeCalSubPart_ == "legendTitle") return "#334155";
        return "#1E293B";
    };
    QColor curPartCol(QString::fromStdString(parseMetaStrSafe(*obj, pfx + "Color", defaultPartHex())));
    document::Color partDc{document::ColorSpace::RGB, 0, 0, 0, 0, "",
                           static_cast<uint8_t>(curPartCol.red()),
                           static_cast<uint8_t>(curPartCol.green()),
                           static_cast<uint8_t>(curPartCol.blue()), 1.0};
    syncSwatchButton(ctxCalPartColor_, partDc);
    syncSwatchButton(propCalPartColorBtn_, partDc);

    bool showSun = (activeCalSubPart_ == "weekday" || activeCalSubPart_ == "dateNum");
    if (propCalSunColorLbl_) propCalSunColorLbl_->setVisible(showSun);
    if (propCalSunColorBtn_) {
        propCalSunColorBtn_->setVisible(showSun);
        if (showSun) {
            std::string sk = (activeCalSubPart_ == "weekday") ? "calSunColor" : "calDateSunColor";
            QColor sc(QString::fromStdString(parseMetaStrSafe(*obj, sk, "#C00000")));
            document::Color sdc{document::ColorSpace::RGB, 0, 0, 0, 0, "",
                                static_cast<uint8_t>(sc.red()),
                                static_cast<uint8_t>(sc.green()),
                                static_cast<uint8_t>(sc.blue()), 1.0};
            syncSwatchButton(propCalSunColorBtn_, sdc);
        }
    }
    std::string defAlign = (activeCalSubPart_ == "weekday") ? "center"
                         : (activeCalSubPart_ == "subMonth" ? "right" : "left");
    std::string al = parseMetaStrSafe(*obj, pfx + "Align", defAlign);
    if (propCalAlignL_) propCalAlignL_->setChecked(al == "left");
    if (propCalAlignC_) propCalAlignC_->setChecked(al == "center");
    if (propCalAlignR_) propCalAlignR_->setChecked(al == "right");
    if (propCalOffX_) {
        QSignalBlocker b(propCalOffX_);
        propCalOffX_->setValue(parseMetaDoubleSafe(*obj, pfx + "OffsetXMm", 0.0));
    }
    if (propCalOffY_) {
        QSignalBlocker b(propCalOffY_);
        propCalOffY_->setValue(parseMetaDoubleSafe(*obj, pfx + "OffsetYMm", 0.0));
    }
    if (propCalRot_) {
        QSignalBlocker b(propCalRot_);
        propCalRot_->setValue(parseMetaDoubleSafe(*obj, pfx + "RotDeg", 0.0));
    }
    syncSwatchButton(propCalColorBtn_, obj->fill);
}

void MainWindow::pickCalPartColor(bool secondary) {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
    std::string key;
    if (secondary) {
        key = (activeCalSubPart_ == "weekday") ? "calSunColor" : "calDateSunColor";
    } else {
        key = calPartPrefix(activeCalSubPart_) + "Color";
    }
    QColor cur(QString::fromStdString(parseMetaStrSafe(*obj, key, secondary ? "#C00000" : "#0F172A")));
    QColor chosen = QColorDialog::getColor(cur, this, secondary ? "Sunday / Holiday Text Color" : "Element Text Color");
    if (!chosen.isValid()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata[key] = chosen.name().toUpper().toStdString();
    doc_.invalidateApproval();
    pushDocMutation("Calendar Text Color", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::pickCalHeaderAccentColor() {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
    QColor cur(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(obj->fill)));
    QColor chosen = QColorDialog::getColor(cur, this, "Header Accent Color");
    if (!chosen.isValid()) return;
    document::Color nc{document::ColorSpace::RGB, 0, 0, 0, 0, "",
                       static_cast<uint8_t>(chosen.red()),
                       static_cast<uint8_t>(chosen.green()),
                       static_cast<uint8_t>(chosen.blue()), 1.0};
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->fill = nc;
    doc_.invalidateApproval();
    pushDocMutation("Header Accent Color", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setCalPartAlign(const QString& align) {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata[calPartPrefix(activeCalSubPart_) + "Align"] = align.toStdString();
    doc_.invalidateApproval();
    pushDocMutation("Align Calendar Element", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::resetCalSubPartPosRot() {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
    std::string pfx = calPartPrefix(activeCalSubPart_);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata.erase(pfx + "OffsetXMm");
    obj->metadata.erase(pfx + "OffsetYMm");
    obj->metadata.erase(pfx + "RotDeg");
    doc_.invalidateApproval();
    pushDocMutation("Reset Element Position", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setSelectedCalSubPartPosRot(const QString& align, double offXMm, double offYMm, double rotDeg) {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
    std::string pfx = calPartPrefix(activeCalSubPart_);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (!align.isEmpty()) obj->metadata[pfx + "Align"] = align.toStdString();
    obj->metadata[pfx + "OffsetXMm"] = QString::number(offXMm, 'f', 1).toStdString();
    obj->metadata[pfx + "OffsetYMm"] = QString::number(offYMm, 'f', 1).toStdString();
    double normRot = std::remainder(rotDeg, 360.0);
    if (normRot <= -180.0) normRot += 360.0;
    obj->metadata[pfx + "RotDeg"] = QString::number(normRot, 'f', 1).toStdString();
    doc_.invalidateApproval();
    pushDocMutation("Position / Rotate Element", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

bool MainWindow::activeTextSubSelection(QString& oidOut, int& selStartOut, int& selLenOut, int& totalLenOut, bool& fromPropBoxOut) {
    if (scene_) {
        QString oid, liveText;
        int sStart = 0, sLen = 0;
        if (scene_->activeInlineSelection(oid, sStart, sLen, liveText) && sLen > 0) {
            oidOut = oid;
            selStartOut = sStart;
            selLenOut = sLen;
            totalLenOut = static_cast<int>(liveText.size());
            fromPropBoxOut = false;
            return true;
        }
    }
    auto* obj = findSelectedObject();
    if (obj && (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText) && propText_) {
        QTextCursor cur = propText_->textCursor();
        if (cur.hasSelection()) {
            int s0 = cur.selectionStart();
            int len = cur.selectionEnd() - s0;
            if (len > 0) {
                oidOut = QString::fromStdString(obj->id);
                selStartOut = s0;
                selLenOut = len;
                totalLenOut = static_cast<int>(propText_->toPlainText().size());
                fromPropBoxOut = true;
                return true;
            }
        }
    }
    return false;
}

void MainWindow::applyRichTextSpan(const QString& objectId, int selStart, int selLen,
                                   const QString& colorHex, double sizePt, int bold, int italic, int underline) {
    if (currentPageIndex_ >= doc_.pages.size() || selLen <= 0) return;
    document::DocObject* obj = nullptr;
    std::string targetId = objectId.toStdString();
    for (auto& o : doc_.pages[currentPageIndex_].objects) {
        if (o.id == targetId) {
            obj = &o;
            break;
        }
    }
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;

    richtext::TextSpan patch;
    patch.colorHex = colorHex.toUpper().toStdString();
    patch.sizePt = sizePt;
    patch.bold = bold;
    patch.italic = italic;
    patch.underline = underline;
    if (patch.isEmptyOverride()) return;

    auto before = DocumentLayoutSnapshot::capture(doc_);
    auto existing = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
    auto updated = richtext::applySpanStyle(existing, richtext::utf8CodepointLength(obj->text),
                                            selStart, selLen, patch);
    std::string ser = richtext::serializeSpans(updated);
    if (ser.empty()) obj->metadata.erase("richRuns");
    else obj->metadata["richRuns"] = std::move(ser);
    doc_.invalidateApproval();
    pushDocMutation("Style Selected Text", before);
    refreshCanvas();
    syncPropertiesPanel(objectId);
}

void MainWindow::setSelectedObjectRotationDeg(double deg) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) return;
    double norm = std::remainder(deg, 360.0);
    if (norm <= -180.0) norm += 360.0;
    double rounded = std::round(norm * 10.0) / 10.0;
    if (std::abs(rounded) < 0.05) rounded = 0.0;
    std::string val = (std::abs(rounded - std::round(rounded)) < 0.05)
                          ? std::to_string(static_cast<int>(std::round(rounded)))
                          : QString::number(rounded, 'f', 1).toStdString();
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (rounded == 0.0) obj->metadata.erase("rotationDeg");
    else obj->metadata["rotationDeg"] = val;
    doc_.invalidateApproval();
    pushDocMutation("Rotate Object", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::applyCalTypographyToAllPages() {
    auto* src = findSelectedObject();
    if (!src || (src->kind != document::ObjectKind::CalendarGrid && src->kind != document::ObjectKind::Legend)) return;
    bool isLegend = (src->kind == document::ObjectKind::Legend);
    std::string pfx = isLegend ? "leg" : "cal";
    std::vector<std::pair<std::string, std::string>> toCopy;
    for (const auto& [k, v] : src->metadata) {
        if (k.rfind(pfx, 0) == 0) toCopy.emplace_back(k, v);
    }
    if (toCopy.empty()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    int count = 0;
    for (auto& page : doc_.pages) {
        for (auto& o : page.objects) {
            if (o.kind != src->kind) continue;
            for (const auto& [k, v] : toCopy) {
                o.metadata[k] = v;
            }
            ++count;
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Apply Typography to All Pages", before);
    refreshPagesList();
    refreshCanvas();
    statusBar()->showMessage(QString("Applied typography settings to %1 %2 across all pages.")
                                 .arg(count).arg(isLegend ? "legends" : "calendars"), 3500);
}

void MainWindow::applyTextMetaKey(const std::string& key, const std::string& val, const QString& label) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata[key] = val;
    doc_.invalidateApproval();
    pushDocMutation(label, before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setActiveFontFamily(const QString& fam) {
    QString clean = fam.trimmed();
    if (clean.isEmpty()) return;
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) {
        defaultTextFont_ = clean;
        return;
    }
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto before = DocumentLayoutSnapshot::capture(doc_);
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        richtext::TextSpan patch;
        patch.fontFamily = clean.toStdString();
        auto updated = richtext::applySpanStyle(spans, richtext::utf8CodepointLength(obj->text),
                                                selStart, selLen, patch);
        std::string ser = richtext::serializeSpans(updated);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
        doc_.invalidateApproval();
        pushDocMutation("Font Family (Selection)", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
        if (!fromPropBox && scene_) scene_->beginInlineTextEdit(selOid, selStart, selLen);
        else if (fromPropBox && propText_) {
            QTextCursor c = propText_->textCursor();
            c.setPosition(selStart);
            c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(c);
        }
        return;
    }
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->fontFamily = clean.toStdString();
    auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
    if (!spans.empty()) {
        auto cleared = richtext::clearSpanProperty(spans, false, false, false, false, false, true);
        std::string ser = richtext::serializeSpans(cleared);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    }
    doc_.invalidateApproval();
    pushDocMutation("Change Font", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::applyTextToAllPages() {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* src = findSelectedObject();
    if (!src || (src->kind != document::ObjectKind::Text && src->kind != document::ObjectKind::VariableText)) return;
    document::DocObject srcCopy = *src;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    int count = 0;
    std::string suffix = srcCopy.id;
    if (currentPageIndex_ < doc_.pages.size()) {
        const std::string& pPrefix = doc_.pages[currentPageIndex_].id + "-";
        if (suffix.rfind(pPrefix, 0) == 0) suffix = suffix.substr(pPrefix.size());
    }
    for (size_t pi = 0; pi < doc_.pages.size(); ++pi) {
        if (pi == currentPageIndex_) { ++count; continue; }
        auto& page = doc_.pages[pi];
        bool updated = false;
        for (auto& o : page.objects) {
            if (o.kind != document::ObjectKind::Text && o.kind != document::ObjectKind::VariableText) continue;
            bool matchVar = (!srcCopy.variableKey.empty() && o.variableKey == srcCopy.variableKey);
            bool matchName = (srcCopy.variableKey.empty() && !srcCopy.name.empty() && o.name == srcCopy.name);
            if (matchVar || matchName) {
                o.text = srcCopy.text;
                o.fontFamily = srcCopy.fontFamily;
                o.fill = srcCopy.fill;
                o.opacity = srcCopy.opacity;
                o.bounds = srcCopy.bounds;
                o.metadata = srcCopy.metadata;
                updated = true;
                ++count;
                break;
            }
        }
        if (!updated && srcCopy.variableKey.empty()) {
            document::DocObject clone = srcCopy;
            clone.id = page.id + "-" + suffix;
            page.objects.push_back(std::move(clone));
            ++count;
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Sync Text to All Pages", before);
    refreshPagesList();
    refreshCanvas();
    statusBar()->showMessage(QString("Synced '%1' across %2 pages.")
                                 .arg(QString::fromStdString(srcCopy.name.empty() ? srcCopy.id : srcCopy.name))
                                 .arg(count), 3500);
}

void MainWindow::applyCharacterPreset(const QString& presetId) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata.erase("richRuns");
    if (presetId == "masthead") {
        obj->fontFamily = "Noto Sans";
        obj->fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 255, 255, 255, 1.0};
        obj->metadata["fontSizePt"] = "28";
        obj->metadata["fontBold"] = "1";
        obj->metadata["fontItalic"] = "0";
        obj->metadata["letterSpacing"] = "8";
        obj->metadata["textUppercase"] = "1";
        obj->metadata["textSmallCaps"] = "0";
        obj->metadata["textAlign"] = "center";
        obj->metadata["textVAlign"] = "middle";
        obj->metadata.erase("textBgColor");
        obj->metadata["textShadowColor"] = "#0F172A";
        obj->metadata["textShadowOffsetMm"] = "0.6";
    } else if (presetId == "hero") {
        obj->fontFamily = "Noto Sans";
        obj->fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
        obj->metadata["fontSizePt"] = "34";
        obj->metadata["fontBold"] = "1";
        obj->metadata["letterSpacing"] = "2";
        obj->metadata["lineHeightPct"] = "108";
        obj->metadata["textAlign"] = "center";
        obj->metadata["textVAlign"] = "middle";
    } else if (presetId == "gold_foil") {
        obj->fontFamily = "Noto Sans";
        obj->fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 253, 224, 71, 1.0};
        obj->metadata["fontSizePt"] = "24";
        obj->metadata["fontBold"] = "1";
        obj->metadata["textSmallCaps"] = "1";
        obj->metadata["letterSpacing"] = "12";
        obj->metadata["textStrokeColor"] = "#78350F";
        obj->metadata["textStrokeWidthMm"] = "0.4";
        obj->metadata["textShadowColor"] = "#1E293B";
        obj->metadata["textShadowOffsetMm"] = "0.7";
    } else if (presetId == "pill_badge") {
        obj->fontFamily = "Noto Sans";
        obj->fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
        obj->metadata["fontSizePt"] = "11";
        obj->metadata["fontBold"] = "1";
        obj->metadata["textUppercase"] = "1";
        obj->metadata["letterSpacing"] = "8";
        obj->metadata["textBgColor"] = "#FEF08A";
        obj->metadata["textAlign"] = "center";
        obj->metadata["textVAlign"] = "middle";
    }
    doc_.invalidateApproval();
    pushDocMutation("Apply Type Preset", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setTextWarp(const QString& warp, double bendPct) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (warp.isEmpty() || warp == "none" || std::abs(bendPct) < 0.5) {
        obj->metadata.erase("textWarp");
        obj->metadata.erase("textWarpBend");
    } else {
        obj->metadata["textWarp"] = warp.toStdString();
        obj->metadata["textWarpBend"] = QString::number(std::clamp(bendPct, -60.0, 60.0), 'f', 0).toStdString();
    }
    doc_.invalidateApproval();
    pushDocMutation("Text Warp", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setTextBaselineShiftPt(double pt) {
    double clamped = std::clamp(pt, -40.0, 40.0);
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        richtext::TextSpan patch;
        patch.baselineShiftPt = clamped;
        auto updated = richtext::applySpanStyle(spans, richtext::utf8CodepointLength(obj->text),
                                                selStart, selLen, patch);
        std::string ser = richtext::serializeSpans(updated);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    } else {
        if (std::abs(clamped) < 0.05) obj->metadata.erase("baselineShiftPt");
        else obj->metadata["baselineShiftPt"] = QString::number(clamped, 'f', 1).toStdString();
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        if (!spans.empty()) {
            auto cleared = richtext::clearSpanProperty(spans, false, false, false, false, false, false, true);
            std::string ser = richtext::serializeSpans(cleared);
            if (ser.empty()) obj->metadata.erase("richRuns");
            else obj->metadata["richRuns"] = std::move(ser);
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Baseline Shift", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setTextHVScale(int hPct, int vPct) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    int ch = std::clamp(hPct, 50, 200);
    int cv = std::clamp(vPct, 50, 200);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (ch == 100) obj->metadata.erase("textHScale");
    else obj->metadata["textHScale"] = std::to_string(ch);
    if (cv == 100) obj->metadata.erase("textVScale");
    else obj->metadata["textVScale"] = std::to_string(cv);
    doc_.invalidateApproval();
    pushDocMutation("Scale Text", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextSmallCaps() {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    bool cur = (parseMetaIntSafe(*obj, "textSmallCaps", 0) != 0);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        bool atSel = cur;
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && sp.smallCaps >= 0) {
                atSel = (sp.smallCaps != 0);
                break;
            }
        }
        richtext::TextSpan patch;
        patch.smallCaps = atSel ? 0 : 1;
        auto updated = richtext::applySpanStyle(spans, richtext::utf8CodepointLength(obj->text),
                                                selStart, selLen, patch);
        std::string ser = richtext::serializeSpans(updated);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    } else {
        obj->metadata["textSmallCaps"] = cur ? "0" : "1";
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        if (!spans.empty()) {
            auto cleared = richtext::clearSpanProperty(spans, false, false, false, false, false, false, false, false, true);
            std::string ser = richtext::serializeSpans(cleared);
            if (ser.empty()) obj->metadata.erase("richRuns");
            else obj->metadata["richRuns"] = std::move(ser);
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Toggle Small Caps", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextSuperSub(int mode) {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    int cur = parseMetaIntSafe(*obj, "textSuperSub", 0);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        int atSel = cur;
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && sp.superSub >= 0) {
                atSel = sp.superSub;
                break;
            }
        }
        richtext::TextSpan patch;
        patch.superSub = (atSel == mode) ? 0 : mode;
        auto updated = richtext::applySpanStyle(spans, richtext::utf8CodepointLength(obj->text),
                                                selStart, selLen, patch);
        std::string ser = richtext::serializeSpans(updated);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    } else {
        int next = (cur == mode) ? 0 : mode;
        if (next == 0) obj->metadata.erase("textSuperSub");
        else obj->metadata["textSuperSub"] = std::to_string(next);
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        if (!spans.empty()) {
            auto cleared = richtext::clearSpanProperty(spans, false, false, false, false, false, false, false, true, false);
            std::string ser = richtext::serializeSpans(cleared);
            if (ser.empty()) obj->metadata.erase("richRuns");
            else obj->metadata["richRuns"] = std::move(ser);
        }
    }
    doc_.invalidateApproval();
    pushDocMutation(mode == 1 ? "Toggle Superscript" : "Toggle Subscript", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::copySelectedTextStyle() {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    hasCopiedTextStyle_ = true;
    copiedFontFamily_ = obj->fontFamily;
    copiedTextFill_ = obj->fill;
    copiedTextMeta_.clear();
    static constexpr const char* kKeys[] = {
        "fontSizePt", "fontBold", "fontItalic", "fontUnderline", "fontStrike",
        "textUppercase", "textSmallCaps", "textSuperSub", "textAlign", "textVAlign",
        "letterSpacing", "lineHeightPct", "baselineShiftPt", "textHScale", "textVScale",
        "textPadMm", "textWarp", "textWarpBend", "textStrokeColor", "textStrokeWidthMm",
        "textShadowColor", "textShadowOffsetMm", "textBgColor"
    };
    for (const char* k : kKeys) {
        if (auto it = obj->metadata.find(k); it != obj->metadata.end()) copiedTextMeta_[k] = it->second;
    }
    statusBar()->showMessage("Copied type style (Ctrl+Alt+V to paste).", 2500);
}

void MainWindow::pasteSelectedTextStyle() {
    if (!hasCopiedTextStyle_) return;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->fontFamily = copiedFontFamily_;
    obj->fill = copiedTextFill_;
    static constexpr const char* kKeys[] = {
        "fontSizePt", "fontBold", "fontItalic", "fontUnderline", "fontStrike",
        "textUppercase", "textSmallCaps", "textSuperSub", "textAlign", "textVAlign",
        "letterSpacing", "lineHeightPct", "baselineShiftPt", "textHScale", "textVScale",
        "textPadMm", "textWarp", "textWarpBend", "textStrokeColor", "textStrokeWidthMm",
        "textShadowColor", "textShadowOffsetMm", "textBgColor", "richRuns"
    };
    for (const char* k : kKeys) obj->metadata.erase(k);
    for (const auto& [k, v] : copiedTextMeta_) obj->metadata[k] = v;
    doc_.invalidateApproval();
    pushDocMutation("Paste Type Style", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
    statusBar()->showMessage("Pasted type style.", 2000);
}

void MainWindow::setActiveTextSizePt(double pt) {
    double clamped = std::clamp(pt, 4.0, 200.0);
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (obj && (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText)) {
        if (hasPartial && selOid.toStdString() == obj->id) {
            applyRichTextSpan(selOid, selStart, selLen, "", clamped);
            if (!fromPropBox && scene_) {
                scene_->beginInlineTextEdit(selOid, selStart, selLen);
            } else if (fromPropBox && propText_) {
                QTextCursor c = propText_->textCursor();
                c.setPosition(selStart);
                c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
                propText_->setTextCursor(c);
            }
            return;
        }
        auto before = DocumentLayoutSnapshot::capture(doc_);
        double rounded = std::round(clamped * 10.0) / 10.0;
        std::string s = (std::abs(rounded - std::round(rounded)) < 0.05)
                            ? std::to_string(static_cast<int>(std::round(rounded)))
                            : QString::number(rounded, 'f', 1).toStdString();
        obj->metadata["fontSizePt"] = s;
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        if (!spans.empty()) {
            auto cleared = richtext::clearSpanProperty(spans, false, true, false, false, false);
            std::string ser = richtext::serializeSpans(cleared);
            if (ser.empty()) obj->metadata.erase("richRuns");
            else obj->metadata["richRuns"] = std::move(ser);
        }
        doc_.invalidateApproval();
        pushDocMutation("Font Size", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    } else {
        defaultTextSizePt_ = static_cast<int>(std::round(clamped));
        setFontSizeComboText(ctxFontSize_, defaultTextSizePt_);
    }
}

void MainWindow::setActiveCalPartSizePt(double pt) {
    double clamped = std::clamp(pt, 4.0, 120.0);
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::CalendarGrid && obj->kind != document::ObjectKind::Legend)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    double rounded = std::round(clamped * 10.0) / 10.0;
    std::string s = (std::abs(rounded - std::round(rounded)) < 0.05)
                        ? std::to_string(static_cast<int>(std::round(rounded)))
                        : QString::number(rounded, 'f', 1).toStdString();
    obj->metadata[calPartPrefix(activeCalSubPart_) + "SizePt"] = s;
    doc_.invalidateApproval();
    pushDocMutation("Calendar Font Size", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::applyFillColorToSelected(const document::Color& c) {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextColor_ = c;
            syncSwatchButton(ctxTextColor_, c);
            syncSwatchButton(toolColorSwatch_, c);
        }
        return;
    }
    if ((obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText) &&
        hasPartial && selOid.toStdString() == obj->id) {
        QColor qc(c.r, c.g, c.b);
        applyRichTextSpan(selOid, selStart, selLen, qc.name().toUpper(), 0.0);
        if (!fromPropBox && scene_) {
            scene_->beginInlineTextEdit(selOid, selStart, selLen);
        } else if (fromPropBox && propText_) {
            QTextCursor tc = propText_->textCursor();
            tc.setPosition(selStart);
            tc.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(tc);
        }
        return;
    }
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (obj->kind == document::ObjectKind::CalendarGrid || obj->kind == document::ObjectKind::Legend) {
        QColor qc(c.r, c.g, c.b);
        obj->metadata[calPartPrefix(activeCalSubPart_) + "Color"] = qc.name().toUpper().toStdString();
    } else {
        obj->fill = c;
        if (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText) {
            auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
            if (!spans.empty()) {
                auto cleared = richtext::clearSpanProperty(spans, true, false, false, false, false);
                std::string ser = richtext::serializeSpans(cleared);
                if (ser.empty()) obj->metadata.erase("richRuns");
                else obj->metadata["richRuns"] = std::move(ser);
            }
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Change Color", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::pickColorForSelected() {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            QColor cur(defaultTextColor_.r, defaultTextColor_.g, defaultTextColor_.b);
            QColor chosen = QColorDialog::getColor(cur, this, "Default Text Color");
            if (!chosen.isValid()) return;
            defaultTextColor_ = {document::ColorSpace::RGB, 0, 0, 0, 0, "",
                                 static_cast<uint8_t>(chosen.red()),
                                 static_cast<uint8_t>(chosen.green()),
                                 static_cast<uint8_t>(chosen.blue()), 1.0};
            syncSwatchButton(ctxTextColor_, defaultTextColor_);
            syncSwatchButton(toolColorSwatch_, defaultTextColor_);
        }
        return;
    }
    if (obj->kind == document::ObjectKind::CalendarGrid || obj->kind == document::ObjectKind::Legend) {
        pickCalPartColor(false);
        return;
    }
    bool isText = (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText);
    QColor cur(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(obj->fill)));
    if (isText && hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && !sp.colorHex.empty()) {
                QColor sc(QString::fromStdString(sp.colorHex));
                if (sc.isValid()) cur = sc;
                break;
            }
        }
    }
    QColor chosen = QColorDialog::getColor(cur, this, isText ? "Font Color" : "Choose Color");
    if (!chosen.isValid()) return;
    if (isText && hasPartial && selOid.toStdString() == obj->id) {
        applyRichTextSpan(selOid, selStart, selLen, chosen.name().toUpper(), 0.0);
        if (!fromPropBox && scene_) {
            scene_->beginInlineTextEdit(selOid, selStart, selLen);
        } else if (fromPropBox && propText_) {
            QTextCursor tc = propText_->textCursor();
            tc.setPosition(selStart);
            tc.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(tc);
        }
        return;
    }
    document::Color nc{document::ColorSpace::RGB, 0, 0, 0, 0, "",
                       static_cast<uint8_t>(chosen.red()),
                       static_cast<uint8_t>(chosen.green()),
                       static_cast<uint8_t>(chosen.blue()), 1.0};
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->fill = nc;
    if (isText) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        if (!spans.empty()) {
            auto cleared = richtext::clearSpanProperty(spans, true, false, false, false, false);
            std::string ser = richtext::serializeSpans(cleared);
            if (ser.empty()) obj->metadata.erase("richRuns");
            else obj->metadata["richRuns"] = std::move(ser);
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Change Color", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::syncContextBar(const document::DocObject* obj, int selCount) {
    if (!ctxOptionsStack_) return;
    if (!obj || selCount == 0) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            ctxOptionsStack_->setCurrentIndex(1);
            if (ctxFont_) ctxFont_->setCurrentText(defaultTextFont_);
            setFontSizeComboText(ctxFontSize_, defaultTextSizePt_);
            if (ctxBold_) ctxBold_->setChecked(defaultTextBold_);
            if (ctxItalic_) ctxItalic_->setChecked(defaultTextItalic_);
            if (ctxUnderline_) ctxUnderline_->setChecked(defaultTextUnderline_);
            if (ctxUpper_) ctxUpper_->setChecked(defaultTextUpper_);
            if (ctxAlignL_) ctxAlignL_->setChecked(defaultTextAlign_ == "left");
            if (ctxAlignC_) ctxAlignC_->setChecked(defaultTextAlign_ == "center");
            if (ctxAlignR_) ctxAlignR_->setChecked(defaultTextAlign_ == "right");
            if (ctxAlignJ_) ctxAlignJ_->setChecked(defaultTextAlign_ == "justify");
            syncSwatchButton(ctxTextColor_, defaultTextColor_);
            if (ctxTextRot_) { QSignalBlocker b(ctxTextRot_); ctxTextRot_->setValue(0.0); }
            if (ctxWarp_) { QSignalBlocker b(ctxWarp_); ctxWarp_->setCurrentIndex(0); }
            if (ctxOutline_) ctxOutline_->setChecked(false);
            if (ctxShadow_) ctxShadow_->setChecked(false);
            return;
        }
        ctxOptionsStack_->setCurrentIndex(0);
        if (ctxGuideToggle_) ctxGuideToggle_->setChecked(guideColumns_ > 0 || showCenterGuides_);
        if (ctxGridToggle_) ctxGridToggle_->setChecked(showGrid_);
        if (ctxBleedToggle_) ctxBleedToggle_->setChecked(showBleed_);
        return;
    }
    if (selCount >= 2) {
        ctxOptionsStack_->setCurrentIndex(5);
        return;
    }
    switch (obj->kind) {
        case document::ObjectKind::Text:
        case document::ObjectKind::VariableText: {
            ctxOptionsStack_->setCurrentIndex(1);
            QString fam = obj->fontFamily.empty() ? QStringLiteral("Noto Sans") : QString::fromStdString(obj->fontFamily);
            ctxFont_->setCurrentText(fam);
            setFontSizeComboText(ctxFontSize_, effectiveTextFontSizePt(*obj));
            bool isBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name" &&
                           obj->metadata.find("fontBold") == obj->metadata.end()) ||
                          (parseMetaIntSafe(*obj, "fontBold", 0) != 0);
            ctxBold_->setChecked(isBold);
            ctxItalic_->setChecked(parseMetaIntSafe(*obj, "fontItalic", 0) != 0);
            if (ctxUnderline_) ctxUnderline_->setChecked(parseMetaIntSafe(*obj, "fontUnderline", 0) != 0);
            if (ctxUpper_) ctxUpper_->setChecked(parseMetaIntSafe(*obj, "textUppercase", 0) != 0);
            std::string al = parseMetaStrSafe(*obj, "textAlign", "left");
            ctxAlignL_->setChecked(al == "left");
            ctxAlignC_->setChecked(al == "center");
            ctxAlignR_->setChecked(al == "right");
            if (ctxAlignJ_) ctxAlignJ_->setChecked(al == "justify");
            syncSwatchButton(ctxTextColor_, obj->fill);
            if (ctxTextRot_) { QSignalBlocker b(ctxTextRot_); ctxTextRot_->setValue(parseMetaDoubleSafe(*obj, "rotationDeg", 0.0)); }
            if (ctxWarp_) {
                QSignalBlocker b(ctxWarp_);
                int wi = ctxWarp_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "textWarp", "none")));
                ctxWarp_->setCurrentIndex(wi >= 0 ? wi : 0);
            }
            ctxOutline_->setChecked(parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.0) > 0.05);
            ctxShadow_->setChecked(parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.0) > 0.05);
            break;
        }
        case document::ObjectKind::Image: {
            ctxOptionsStack_->setCurrentIndex(2);
            int ci = ctxClipShape_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "clipShape", "rect")));
            ctxClipShape_->setCurrentIndex(ci >= 0 ? ci : 0);
            int gi = ctxGradMode_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "gradientMask", "none")));
            ctxGradMode_->setCurrentIndex(gi >= 0 ? gi : 0);
            ctxImgOpacity_->setValue(static_cast<int>(std::round(obj->opacity * 100.0)));
            break;
        }
        case document::ObjectKind::Rect:
        case document::ObjectKind::Ellipse: {
            ctxOptionsStack_->setCurrentIndex(3);
            syncSwatchButton(ctxShapeColor_, obj->fill);
            bool isRect = (obj->kind == document::ObjectKind::Rect);
            ctxShapeVariant_->setVisible(isRect);
            if (isRect) {
                int si = ctxShapeVariant_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "shapeVariant", "")));
                ctxShapeVariant_->setCurrentIndex(si >= 0 ? si : 0);
            }
            ctxShapeOpacity_->setValue(static_cast<int>(std::round(obj->opacity * 100.0)));
            ctxShapeLock_->setChecked(obj->locked);
            break;
        }
        case document::ObjectKind::CalendarGrid:
        case document::ObjectKind::Legend: {
            ctxOptionsStack_->setCurrentIndex(4);
            syncCalTypographyControls(obj);
            syncSwatchButton(ctxCalColor_, obj->fill);
            ctxCalHol_->setChecked(showHolidays_);
            ctxCalThaban_->setChecked(showThaban_);
            ctxCalBiling_->setChecked(bilingualWeekdays_);
            break;
        }
        default:
            ctxOptionsStack_->setCurrentIndex(0);
            break;
    }
}

void MainWindow::syncPropertiesPanel(const QString& /*objectId*/) {
    updatingProps_ = true;
    auto* obj = findSelectedObject();
    QStringList selIds = scene_ ? scene_->selectedObjectIds() : QStringList{};
    int selCount = static_cast<int>(selIds.size());
    if (!obj) selCount = 0;

    bool hasObj = (obj != nullptr);
    emptyPropsCard_->setVisible(!hasObj);
    transformCard_->setVisible(hasObj);
    selDupBtn_->setEnabled(hasObj);
    selDelBtn_->setEnabled(hasObj);

    bool isText = hasObj && (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText);
    bool isImg  = hasObj && (obj->kind == document::ObjectKind::Image);
    bool isRect = hasObj && (obj->kind == document::ObjectKind::Rect);
    bool isEll  = hasObj && (obj->kind == document::ObjectKind::Ellipse);
    bool isCal  = hasObj && (obj->kind == document::ObjectKind::CalendarGrid || obj->kind == document::ObjectKind::Legend);

    textPropsCard_->setVisible(isText);
    imagePropsCard_->setVisible(isImg);
    shapePropsCard_->setVisible(isRect || isEll);
    calObjPropsCard_->setVisible(isCal);

    if (!obj) {
        selLabel_->setText("Page");
        selIconLabel_->setPixmap(makeIcon("new", QColor("#9ca3af"), 16).pixmap(16, 16));
        if (currentPageIndex_ < doc_.pages.size()) {
            const auto& p = doc_.pages[currentPageIndex_];
            emptyPageInfo_->setText(
                QString("%1\n%2 × %3 mm  (Bleed %4 mm)\nPage %5 of %6")
                    .arg(QString::fromStdString(p.name))
                    .arg(document::umToMm(p.boxes.trimBox.w), 0, 'f', 1)
                    .arg(document::umToMm(p.boxes.trimBox.h), 0, 'f', 1)
                    .arg(document::umToMm(p.boxes.bleedUm), 0, 'f', 1)
                    .arg(currentPageIndex_ + 1)
                    .arg(doc_.pages.size()));
        }
        if (emptyRulersChk_) emptyRulersChk_->setChecked(showRulers_);
        if (emptyGuidesChk_) emptyGuidesChk_->setChecked(guideColumns_ > 0 || showCenterGuides_);
        if (emptyGridChk_) emptyGridChk_->setChecked(showGrid_);
        if (emptyBleedChk_) emptyBleedChk_->setChecked(showBleed_);
        if (layerOpacitySlider_) { layerOpacitySlider_->setValue(100); layerOpacityLbl_->setText("100%"); }
        syncContextBar(nullptr, 0);
        updatingProps_ = false;
        return;
    }

    selIconLabel_->setPixmap(layerKindIcon(obj->kind).pixmap(16, 16));
    if (selCount > 1) {
        selLabel_->setText(QString("%1 layers selected").arg(selCount));
    } else {
        selLabel_->setText(QString::fromStdString(obj->name.empty() ? obj->id : obj->name));
    }

    // Transform
    propX_->setValue(document::umToMm(obj->bounds.x));
    propY_->setValue(document::umToMm(obj->bounds.y));
    propW_->setValue(document::umToMm(obj->bounds.w));
    propH_->setValue(document::umToMm(obj->bounds.h));
    propRotation_->setValue(parseMetaDoubleSafe(*obj, "rotationDeg", 0.0));
    propLock_->setChecked(obj->locked);
    int opPct = std::clamp(static_cast<int>(std::round(obj->opacity * 100.0)), 5, 100);
    propOpacitySlider_->setValue(opPct);
    propOpacityLbl_->setText(QString::number(opPct) + "%");
    layerOpacitySlider_->setValue(opPct);
    layerOpacityLbl_->setText(QString::number(opPct) + "%");
    syncSwatchButton(toolColorSwatch_, obj->fill);

    if (isText) {
        QString txt = QString::fromStdString(obj->text);
        if (propText_->toPlainText() != txt) {
            propText_->setPlainText(txt);
        }
        QString fam = obj->fontFamily.empty() ? QStringLiteral("Noto Sans") : QString::fromStdString(obj->fontFamily);
        propFont_->setCurrentText(fam);
        double effPt = effectiveTextFontSizePt(*obj);
        setFontSizeComboText(propFontSize_, effPt);
        propFontSizeSlider_->setValue(std::clamp(static_cast<int>(std::round(effPt)), 6, 120));
        bool isBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name" &&
                       obj->metadata.find("fontBold") == obj->metadata.end()) ||
                      (parseMetaIntSafe(*obj, "fontBold", 0) != 0);
        propBoldBtn_->setChecked(isBold);
        propItalicBtn_->setChecked(parseMetaIntSafe(*obj, "fontItalic", 0) != 0);
        propUnderlineBtn_->setChecked(parseMetaIntSafe(*obj, "fontUnderline", 0) != 0);
        propStrikeBtn_->setChecked(parseMetaIntSafe(*obj, "fontStrike", 0) != 0);
        propUpperBtn_->setChecked(parseMetaIntSafe(*obj, "textUppercase", 0) != 0);
        int ai = propAlign_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "textAlign", "left")));
        propAlign_->setCurrentIndex(ai >= 0 ? ai : 0);
        std::string va = parseMetaStrSafe(*obj, "textVAlign", "top");
        propVAlignT_->setChecked(va == "top");
        propVAlignM_->setChecked(va == "middle");
        propVAlignB_->setChecked(va == "bottom");
        propTracking_->setValue(parseMetaIntSafe(*obj, "letterSpacing", 0));
        propLineHeight_->setValue(parseMetaIntSafe(*obj, "lineHeightPct", 120));

        bool hasOut = (parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.0) > 0.05);
        propTextOutline_->setChecked(hasOut);
        propStrokeWidth_->setValue(hasOut ? parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.7) : 0.7);
        QColor stCol(QString::fromStdString(parseMetaStrSafe(*obj, "textStrokeColor", "#FFFFFF")));
        syncSwatchButton(propStrokeColorBtn_, {document::ColorSpace::RGB, 0, 0, 0, 0, "",
                                               static_cast<uint8_t>(stCol.red()),
                                               static_cast<uint8_t>(stCol.green()),
                                               static_cast<uint8_t>(stCol.blue()), 1.0});

        bool hasShd = (parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.0) > 0.05);
        propTextShadow_->setChecked(hasShd);
        propShadowOffset_->setValue(hasShd ? parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.8) : 0.8);
        QColor shCol(QString::fromStdString(parseMetaStrSafe(*obj, "textShadowColor", "#0F172A")));
        syncSwatchButton(propShadowColorBtn_, {document::ColorSpace::RGB, 0, 0, 0, 0, "",
                                               static_cast<uint8_t>(shCol.red()),
                                               static_cast<uint8_t>(shCol.green()),
                                               static_cast<uint8_t>(shCol.blue()), 1.0});

        std::string bgHex = parseMetaStrSafe(*obj, "textBgColor", "");
        propTextBg_->setChecked(!bgHex.empty());
        QColor bgCol(QString::fromStdString(bgHex.empty() ? "#1E3A8A" : bgHex));
        syncSwatchButton(propTextBgColorBtn_, {document::ColorSpace::RGB, 0, 0, 0, 0, "",
                                               static_cast<uint8_t>(bgCol.red()),
                                               static_cast<uint8_t>(bgCol.green()),
                                               static_cast<uint8_t>(bgCol.blue()), 1.0});

        syncSwatchButton(propTextColorBtn_, obj->fill);
        if (propSmallCapsBtn_) propSmallCapsBtn_->setChecked(parseMetaIntSafe(*obj, "textSmallCaps", 0) != 0);
        int ssMode = parseMetaIntSafe(*obj, "textSuperSub", 0);
        if (propSuperBtn_) propSuperBtn_->setChecked(ssMode == 1);
        if (propSubBtn_) propSubBtn_->setChecked(ssMode == 2);
        if (propBaseline_) propBaseline_->setValue(parseMetaDoubleSafe(*obj, "baselineShiftPt", 0.0));
        if (propHScale_) propHScale_->setValue(parseMetaIntSafe(*obj, "textHScale", 100));
        if (propVScale_) propVScale_->setValue(parseMetaIntSafe(*obj, "textVScale", 100));
        if (propTextPad_) propTextPad_->setValue(parseMetaDoubleSafe(*obj, "textPadMm", 0.0));
        if (propWarpMode_) {
            int wi = propWarpMode_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "textWarp", "none")));
            propWarpMode_->setCurrentIndex(wi >= 0 ? wi : 0);
        }
        if (propWarpBend_) propWarpBend_->setValue(parseMetaDoubleSafe(*obj, "textWarpBend", 0.0));
        if (propTxtX_) propTxtX_->setValue(document::umToMm(obj->bounds.x));
        if (propTxtY_) propTxtY_->setValue(document::umToMm(obj->bounds.y));
        if (propTxtRot_) propTxtRot_->setValue(parseMetaDoubleSafe(*obj, "rotationDeg", 0.0));
    }
    if (isImg) {
        int ci = propClipShape_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "clipShape", "rect")));
        propClipShape_->setCurrentIndex(ci >= 0 ? ci : 0);
        int gi = imgGradMode_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "gradientMask", "none")));
        imgGradMode_->setCurrentIndex(gi >= 0 ? gi : 0);
        int gs = parseMetaIntSafe(*obj, "gradientStrength", 80);
        imgGradStrengthSlider_->setValue(gs);
        imgGradStrengthLbl_->setText(QString::number(gs) + "%");
        int br = parseMetaIntSafe(*obj, "brightness", 0);
        imgBrightSlider_->setValue(br);
        imgBrightLbl_->setText(QString::number(br));
        int ct = parseMetaIntSafe(*obj, "contrast", 0);
        imgContrastSlider_->setValue(ct);
        imgContrastLbl_->setText(QString::number(ct));
        imgCropL_->setValue(parseMetaIntSafe(*obj, "cropLeft", 0));
        imgCropT_->setValue(parseMetaIntSafe(*obj, "cropTop", 0));
        imgCropR_->setValue(parseMetaIntSafe(*obj, "cropRight", 0));
        imgCropB_->setValue(parseMetaIntSafe(*obj, "cropBottom", 0));
        imgGray_->setChecked(parseMetaIntSafe(*obj, "grayscale", 0) != 0);
        if (imgPreset_) {
            int pi = imgPreset_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "photoPreset", "original")));
            imgPreset_->setCurrentIndex(pi >= 0 ? pi : 0);
        }
        if (imgSatSlider_ && imgSatLbl_) {
            int sat = parseMetaIntSafe(*obj, "saturation", 0);
            imgSatSlider_->setValue(sat);
            imgSatLbl_->setText(QString::number(sat));
        }
        if (imgStraightenSlider_ && imgStraightenLbl_) {
            int deg = parseMetaIntSafe(*obj, "straightenDeg", 0);
            imgStraightenSlider_->setValue(deg);
            imgStraightenLbl_->setText(QString::number(deg) + "°");
        }
        if (imgFlipHBtn_) imgFlipHBtn_->setChecked(parseMetaStrSafe(*obj, "flipH", "0") == "1");
        if (imgFlipVBtn_) imgFlipVBtn_->setChecked(parseMetaStrSafe(*obj, "flipV", "0") == "1");
    }
    if (isRect || isEll) {
        syncSwatchButton(propShapeColorBtn_, obj->fill);
        propShapeVariantLbl_->setVisible(isRect);
        propShapeVariant_->setVisible(isRect);
        propCornerRadLbl_->setVisible(isRect);
        propCornerRadius_->setVisible(isRect);
        if (isRect) {
            int si = propShapeVariant_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "shapeVariant", "")));
            propShapeVariant_->setCurrentIndex(si >= 0 ? si : 0);
            propCornerRadius_->setValue(parseMetaDoubleSafe(*obj, "cornerRadiusMm", 0.0));
        }
    }
    if (isCal) {
        syncCalTypographyControls(obj);
    }

    if (layersList_) {
        layersList_->blockSignals(true);
        for (int i = 0; i < layersList_->count(); ++i) {
            if (layersList_->item(i)->data(Qt::UserRole).toString().toStdString() == obj->id) {
                layersList_->setCurrentRow(i);
                break;
            }
        }
        layersList_->blockSignals(false);
    }

    syncContextBar(obj, selCount);
    updatingProps_ = false;
}

void MainWindow::refreshCanvas() {
    if (!scene_ || currentPageIndex_ >= doc_.pages.size()) return;
    const calendar::MonthGrid* month = nullptr;
    const auto& page = doc_.pages[currentPageIndex_];
    for (const auto& m : calendar_.months) {
        std::string key = std::to_string(m.year) + "-" + (m.month < 10 ? "0" : "") + std::to_string(m.month);
        if (page.id.find(key) != std::string::npos || page.name.find(key) != std::string::npos) {
            month = &m;
            break;
        }
    }
    if (!month && !calendar_.months.empty()) month = &calendar_.months.front();

    canvas::CanvasRenderOptions opts;
    opts.showBleed = showBleed_;
    opts.showSafe = showSafe_;
    opts.showBinding = showBinding_;
    opts.showGrid = showGrid_;
    opts.gridStepMm = gridStepMm_;
    opts.guideColumns = guideColumns_;
    opts.guideRows = guideRows_;
    opts.guideGutterMm = guideGutterMm_;
    opts.showCenterGuides = showCenterGuides_;
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    opts.showIsoWeeks = showIsoWeeks_;
    opts.showAdjacentDates = showAdjacentDates_;
    opts.bilingualWeekdays = bilingualWeekdays_;
    opts.softProofCmyk = softProofCmyk_;
    opts.fograLut = &fograLut_;
    opts.numeralScript = numeralScript_;
    opts.thabanScript = thabanScript_;
    opts.secondaryWeekdayLocale = secondaryWeekdayLocale_;
    opts.primaryDict = dict_;
    scene_->renderPage(doc_, currentPageIndex_, month, opts, &calendar_);
    refreshLayersList();
    if (pagesList_ && currentPageIndex_ < static_cast<size_t>(pagesList_->count())) {
        pagesList_->item(static_cast<int>(currentPageIndex_))
            ->setIcon(QIcon(renderPageThumbnail(doc_, currentPageIndex_, 64, 48)));
    }
}

void MainWindow::refreshPagesList() {
    if (!pagesList_) return;
    bool same = (pagesList_->count() == static_cast<int>(doc_.pages.size()));
    if (same) {
        for (int i = 0; i < pagesList_->count(); ++i) {
            if (pagesList_->item(i)->data(Qt::UserRole).toString().toStdString() !=
                doc_.pages[static_cast<size_t>(i)].id) {
                same = false;
                break;
            }
        }
    }
    if (same) {
        for (int i = 0; i < pagesList_->count(); ++i) {
            pagesList_->item(i)->setIcon(QIcon(renderPageThumbnail(doc_, static_cast<size_t>(i), 64, 48)));
        }
        return;
    }
    pagesList_->blockSignals(true);
    pagesList_->clear();
    for (size_t i = 0; i < doc_.pages.size(); ++i) {
        const auto& p = doc_.pages[i];
        QString label = QString::fromStdString(p.name);
        if (label.size() > 11) label = label.left(10) + "…";
        auto* item = new QListWidgetItem(
            QIcon(renderPageThumbnail(doc_, i, 64, 48)), label);
        item->setData(Qt::UserRole, QString::fromStdString(p.id));
        item->setToolTip(QString::fromStdString(p.name));
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignBottom);
        pagesList_->addItem(item);
    }
    if (currentPageIndex_ < doc_.pages.size()) {
        pagesList_->setCurrentRow(static_cast<int>(currentPageIndex_));
    }
    pagesList_->blockSignals(false);
}

void MainWindow::refreshLayersList() {
    if (!layersList_ || currentPageIndex_ >= doc_.pages.size()) return;
    QString selectedId = scene_ ? scene_->selectedObjectId() : QString();
    layersList_->setIconSize(QSize(15, 15));
    layersList_->blockSignals(true);
    layersList_->clear();
    std::vector<const document::DocObject*> sorted;
    for (const auto& o : doc_.pages[currentPageIndex_].objects) {
        if (o.kind == document::ObjectKind::DateCell ||
            o.kind == document::ObjectKind::FinishingMark) {
            continue;
        }
        sorted.push_back(&o);
    }
    std::sort(sorted.begin(), sorted.end(), [](const document::DocObject* a, const document::DocObject* b) {
        return a->zOrder > b->zOrder;
    });
    for (const auto* o : sorted) {
        QString label = QString::fromStdString(o->name.empty() ? o->id : o->name);
        if (!o->visible) label += "  (hidden)";
        if (o->locked) label += "  [L]";
        auto* item = new QListWidgetItem(layerKindIcon(o->kind), label);
        item->setData(Qt::UserRole, QString::fromStdString(o->id));
        item->setToolTip(QString("%1 (z=%2) — double-click to edit/toggle").arg(QString::fromStdString(document::toString(o->kind))).arg(o->zOrder));
        if (!o->visible) item->setForeground(QColor("#71717a"));
        layersList_->addItem(item);
        if (!selectedId.isEmpty() && QString::fromStdString(o->id) == selectedId) {
            layersList_->setCurrentItem(item);
        }
    }
    layersList_->blockSignals(false);
}

document::DocObject* MainWindow::findSelectedObject() {
    if (currentPageIndex_ >= doc_.pages.size() || !scene_) return nullptr;
    std::string target = scene_->selectedObjectId().toStdString();
    if (target.empty()) return nullptr;
    for (auto& o : doc_.pages[currentPageIndex_].objects) {
        if (o.id == target) return &o;
    }
    return nullptr;
}

void MainWindow::selectObjectById(const QString& id) {
    if (scene_) scene_->selectObjectById(id);
    syncPropertiesPanel(id);
}

void MainWindow::setPanelsHidden(bool hidden) {
    panelsHidden_ = hidden;
    if (toolsBar_) toolsBar_->setVisible(!hidden);
    if (optionsBar_) optionsBar_->setVisible(!hidden);
    if (rightDock_) rightDock_->setVisible(!hidden);
    if (pagesDock_) pagesDock_->setVisible(!hidden);
    fitPage();
}

void MainWindow::regenerateCalendarFromInspector() {
    auto before = DocumentLayoutSnapshot::capture(doc_);
    calendar::WeekRules rules;
    rules.firstWeekday = calWeekStart_->currentIndex() == 1 ? calendar::WeekStart::Monday : calendar::WeekStart::Sunday;
    rules.fixedSixRows = calFixed6_->isChecked();
    rules.compactFiveRowWrap = calCompact5_ && calCompact5_->isChecked();
    compactFiveRowWrap_ = rules.compactFiveRowWrap;
    bilingualWeekdays_ = calBilingualDow_ ? calBilingualDow_->isChecked() : true;
    rules.includeIsoWeeks = calIso_->isChecked();
    showIsoWeeks_ = rules.includeIsoWeeks;
    showHolidays_ = calShowHol_->isChecked();
    showThaban_ = calShowThaban_->isChecked();
    showAdjacentDates_ = calShowAdjacent_ ? calShowAdjacent_->isChecked() : false;
    numeralScript_ = static_cast<localization::NumeralScript>(calNumeral_->currentIndex());
    if (calThabanScript_) {
        int ti = calThabanScript_->currentIndex();
        thabanScript_ = (ti == 0) ? localization::LocaleId::MniMtei
                                  : (ti == 1 ? localization::LocaleId::MniBeng : localization::LocaleId::En);
        secondaryWeekdayLocale_ = (ti == 0) ? localization::LocaleId::MniMtei : localization::LocaleId::MniBeng;
    }

    calendar_ = calendar::CalendarService::generate(
        {calYear_->value(), calStartMonth_->value(), calCount_->value()}, rules);
    calendar::CalendarService::attachDatasets(calendar_, holidays_, "", doc_.holidayDatasetHash,
                                              thaban_, "", doc_.thabanDatasetHash);
    document::LayoutService::regenerate(doc_, calendar_);
    pushDocMutation("Regenerate Calendar", before);
    refreshCanvas();
    updateStatusBar();
}

void MainWindow::pushDocMutation(const QString& label, DocumentLayoutSnapshot beforeState) {
    undoStack_.push(new MutateDocumentCommand(
        label, &doc_,
        std::move(beforeState),
        DocumentLayoutSnapshot::capture(doc_),
        [this]() { refreshPagesList(); refreshCanvas(); syncPropertiesPanel(scene_ ? scene_->selectedObjectId() : ""); updateStatusBar(); }
    ));
}

void MainWindow::insertObject(document::ObjectKind kind, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    document::DocObject o;
    o.id = "obj-" + std::to_string(doc_.pages[currentPageIndex_].objects.size() + 1) + "-" + std::to_string(doc_.revision);
    o.kind = kind;
    o.name = document::toString(kind);
    o.bounds = {xUm, yUm, wUm, hUm};
    o.zOrder = 20;
    o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 37, 99, 235, 1.0};
    if (kind == document::ObjectKind::Text) {
        o.text = "Type here";
        o.fontFamily = defaultTextFont_.toStdString();
        o.metadata["fontSizePt"] = std::to_string(defaultTextSizePt_);
        o.metadata["fontBold"] = defaultTextBold_ ? "1" : "0";
        o.metadata["fontItalic"] = defaultTextItalic_ ? "1" : "0";
        o.metadata["fontUnderline"] = defaultTextUnderline_ ? "1" : "0";
        o.metadata["textUppercase"] = defaultTextUpper_ ? "1" : "0";
        o.metadata["textAlign"] = defaultTextAlign_.toStdString();
        o.fill = defaultTextColor_;
    }
    std::string newId = o.id;
    doc_.pages[currentPageIndex_].objects.push_back(std::move(o));
    pushDocMutation("Insert Object", before);
    refreshCanvas();
    selectObjectById(QString::fromStdString(newId));
    if (kind == document::ObjectKind::Text && scene_) {
        scene_->beginInlineTextEdit(QString::fromStdString(newId));
    }
}

void MainWindow::insertImageFromDisk(int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    QString path = QFileDialog::getOpenFileName(this, "Insert Image", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg)");
    if (path.isEmpty()) return;
    insertImagePath(path, xUm, yUm, wUm, hUm);
}

void MainWindow::insertImagePath(const QString& path, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    QByteArray raw = f.readAll();
    QImage img;
    img.loadFromData(raw);
    if (img.isNull()) {
        QMessageBox::warning(this, "Image Error", "Unsupported or corrupt image file.");
        return;
    }
    std::string bytes(raw.constData(), static_cast<size_t>(raw.size()));
    std::string hash = core::sha256Hex(bytes);
    std::string ext = QFileInfo(path).suffix().toLower().toStdString();
    if (ext.empty()) ext = "png";
    std::string assetKey = "assets/" + hash.substr(0, 16) + "." + ext;

    auto before = DocumentLayoutSnapshot::capture(doc_);
    doc_.assets[assetKey] = bytes;
    document::DocObject o;
    o.id = "img-" + hash.substr(0, 8) + "-" + std::to_string(doc_.pages[currentPageIndex_].objects.size());
    o.kind = document::ObjectKind::Image;
    o.name = QFileInfo(path).fileName().toStdString();
    o.assetPath = assetKey;
    o.imagePixelW = img.width();
    o.imagePixelH = img.height();
    o.bounds = {xUm, yUm, wUm, hUm};
    o.zOrder = 15;
    std::string newId = o.id;
    doc_.pages[currentPageIndex_].objects.push_back(std::move(o));
    pushDocMutation("Insert Image", before);
    refreshCanvas();
    selectObjectById(QString::fromStdString(newId));
}

void MainWindow::duplicateSelectedObject() {
    auto* obj = findSelectedObject();
    if (!obj || currentPageIndex_ >= doc_.pages.size()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    document::DocObject copy = *obj;
    copy.id += "-copy-" + std::to_string(doc_.pages[currentPageIndex_].objects.size() + 1);
    copy.name += " Copy";
    copy.bounds.x += document::mmToUm(6.0);
    copy.bounds.y += document::mmToUm(6.0);
    copy.zOrder += 1;
    std::string newId = copy.id;
    doc_.pages[currentPageIndex_].objects.push_back(std::move(copy));
    pushDocMutation("Duplicate Object", before);
    refreshCanvas();
    selectObjectById(QString::fromStdString(newId));
}

void MainWindow::copySelected() {
    if (currentPageIndex_ >= doc_.pages.size() || !scene_) return;
    QStringList ids = scene_->selectedObjectIds();
    if (ids.isEmpty()) return;
    clipboardObjects_.clear();
    for (const auto& o : doc_.pages[currentPageIndex_].objects) {
        if (ids.contains(QString::fromStdString(o.id))) clipboardObjects_.push_back(o);
    }
    if (statusBar()) statusBar()->showMessage(QString("Copied %1 object(s)").arg(clipboardObjects_.size()), 2000);
}

void MainWindow::cutSelected() {
    copySelected();
    deleteSelectedObject();
}

void MainWindow::pasteClipboard() {
    if (currentPageIndex_ >= doc_.pages.size() || clipboardObjects_.empty()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    auto& objs = doc_.pages[currentPageIndex_].objects;
    std::string lastId;
    for (auto copy : clipboardObjects_) {
        copy.id += "-p" + std::to_string(objs.size() + 1);
        copy.bounds.x += document::mmToUm(6.0);
        copy.bounds.y += document::mmToUm(6.0);
        copy.zOrder += 1;
        copy.locked = false;
        lastId = copy.id;
        objs.push_back(std::move(copy));
    }
    doc_.invalidateApproval();
    pushDocMutation("Paste", before);
    refreshCanvas();
    if (!lastId.empty()) selectObjectById(QString::fromStdString(lastId));
}

void MainWindow::stepFontSize(int deltaPt) {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextSizePt_ = std::clamp(defaultTextSizePt_ + deltaPt, 6, 144);
            setFontSizeComboText(ctxFontSize_, defaultTextSizePt_);
        }
        return;
    }
    if (obj->kind == document::ObjectKind::CalendarGrid || obj->kind == document::ObjectKind::Legend) {
        double curPt = effectiveCalPartSizePt(*obj, activeCalSubPart_);
        setActiveCalPartSizePt(std::clamp(std::round(curPt) + deltaPt, 6.0, 96.0));
        return;
    }
    if (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText) return;
    double curPt = effectiveTextFontSizePt(*obj);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && sp.sizePt > 0.0) {
                curPt = sp.sizePt;
                break;
            }
        }
        double nextPt = std::clamp(std::round(curPt) + deltaPt, 6.0, 200.0);
        applyRichTextSpan(selOid, selStart, selLen, "", nextPt);
        if (!fromPropBox && scene_) {
            scene_->beginInlineTextEdit(selOid, selStart, selLen);
        } else if (fromPropBox && propText_) {
            QTextCursor c = propText_->textCursor();
            c.setPosition(selStart);
            c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(c);
        }
        return;
    }
    setActiveTextSizePt(std::clamp(std::round(curPt) + deltaPt, 6.0, 200.0));
}

void MainWindow::toggleTextBold() {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextBold_ = !defaultTextBold_;
            if (ctxBold_) ctxBold_->setChecked(defaultTextBold_);
        }
        return;
    }
    if (obj->kind == document::ObjectKind::CalendarGrid || obj->kind == document::ObjectKind::Legend) {
        if (activeCalSubPart_ == "subMonth" || activeCalSubPart_ == "thaban") return;
        std::string key = calPartPrefix(activeCalSubPart_) + "Bold";
        bool defBold = (activeCalSubPart_ != "legendBody");
        bool cur = (parseMetaStrSafe(*obj, key, defBold ? "1" : "0") == "1");
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata[key] = cur ? "0" : "1";
        doc_.invalidateApproval();
        pushDocMutation("Toggle Calendar Bold", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
        return;
    }
    if (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText) return;
    bool defBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name" &&
                    obj->metadata.find("fontBold") == obj->metadata.end());
    bool b = defBold || (parseMetaIntSafe(*obj, "fontBold", 0) != 0);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        bool curAtSel = b;
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && sp.bold >= 0) {
                curAtSel = (sp.bold != 0);
                break;
            }
        }
        applyRichTextSpan(selOid, selStart, selLen, "", 0.0, curAtSel ? 0 : 1, -1, -1);
        if (!fromPropBox && scene_) {
            scene_->beginInlineTextEdit(selOid, selStart, selLen);
        } else if (fromPropBox && propText_) {
            QTextCursor c = propText_->textCursor();
            c.setPosition(selStart);
            c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(c);
        }
        return;
    }
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["fontBold"] = b ? "0" : "1";
    auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
    if (!spans.empty()) {
        auto cleared = richtext::clearSpanProperty(spans, false, false, true, false, false);
        std::string ser = richtext::serializeSpans(cleared);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    }
    doc_.invalidateApproval();
    pushDocMutation("Toggle Bold", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextItalic() {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextItalic_ = !defaultTextItalic_;
            if (ctxItalic_) ctxItalic_->setChecked(defaultTextItalic_);
        }
        return;
    }
    if (obj->kind == document::ObjectKind::CalendarGrid || obj->kind == document::ObjectKind::Legend) {
        if (activeCalSubPart_ == "thaban" || activeCalSubPart_ == "holidayCell") return;
        std::string key = calPartPrefix(activeCalSubPart_) + "Italic";
        bool cur = (parseMetaStrSafe(*obj, key, "0") == "1");
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->metadata[key] = cur ? "0" : "1";
        doc_.invalidateApproval();
        pushDocMutation("Toggle Calendar Italic", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
        return;
    }
    if (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText) return;
    bool it = (parseMetaIntSafe(*obj, "fontItalic", 0) != 0);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        bool curAtSel = it;
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && sp.italic >= 0) {
                curAtSel = (sp.italic != 0);
                break;
            }
        }
        applyRichTextSpan(selOid, selStart, selLen, "", 0.0, -1, curAtSel ? 0 : 1, -1);
        if (!fromPropBox && scene_) {
            scene_->beginInlineTextEdit(selOid, selStart, selLen);
        } else if (fromPropBox && propText_) {
            QTextCursor c = propText_->textCursor();
            c.setPosition(selStart);
            c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(c);
        }
        return;
    }
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["fontItalic"] = it ? "0" : "1";
    auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
    if (!spans.empty()) {
        auto cleared = richtext::clearSpanProperty(spans, false, false, false, true, false);
        std::string ser = richtext::serializeSpans(cleared);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    }
    doc_.invalidateApproval();
    pushDocMutation("Toggle Italic", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextUnderline() {
    QString selOid; int selStart = 0, selLen = 0, totalLen = 0; bool fromPropBox = false;
    bool hasPartial = activeTextSubSelection(selOid, selStart, selLen, totalLen, fromPropBox) &&
                      selLen > 0 && selLen < totalLen;
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextUnderline_ = !defaultTextUnderline_;
            if (ctxUnderline_) ctxUnderline_->setChecked(defaultTextUnderline_);
        }
        return;
    }
    if (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText) return;
    bool cur = (parseMetaIntSafe(*obj, "fontUnderline", 0) != 0);
    if (hasPartial && selOid.toStdString() == obj->id) {
        auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
        bool curAtSel = cur;
        for (const auto& sp : spans) {
            if (selStart >= sp.start && selStart < sp.start + sp.len && sp.underline >= 0) {
                curAtSel = (sp.underline != 0);
                break;
            }
        }
        applyRichTextSpan(selOid, selStart, selLen, "", 0.0, -1, -1, curAtSel ? 0 : 1);
        if (!fromPropBox && scene_) {
            scene_->beginInlineTextEdit(selOid, selStart, selLen);
        } else if (fromPropBox && propText_) {
            QTextCursor c = propText_->textCursor();
            c.setPosition(selStart);
            c.setPosition(selStart + selLen, QTextCursor::KeepAnchor);
            propText_->setTextCursor(c);
        }
        return;
    }
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["fontUnderline"] = cur ? "0" : "1";
    auto spans = richtext::parseSpans(parseMetaStrSafe(*obj, "richRuns"));
    if (!spans.empty()) {
        auto cleared = richtext::clearSpanProperty(spans, false, false, false, false, true);
        std::string ser = richtext::serializeSpans(cleared);
        if (ser.empty()) obj->metadata.erase("richRuns");
        else obj->metadata["richRuns"] = std::move(ser);
    }
    doc_.invalidateApproval();
    pushDocMutation("Toggle Underline", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextStrike() {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    bool cur = (parseMetaIntSafe(*obj, "fontStrike", 0) != 0);
    applyTextMetaKey("fontStrike", cur ? "0" : "1", "Toggle Strikethrough");
}

void MainWindow::toggleTextUppercase() {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextUpper_ = !defaultTextUpper_;
            if (ctxUpper_) ctxUpper_->setChecked(defaultTextUpper_);
        }
        return;
    }
    if (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText) return;
    bool cur = (parseMetaIntSafe(*obj, "textUppercase", 0) != 0);
    applyTextMetaKey("textUppercase", cur ? "0" : "1", "Toggle Uppercase");
}

void MainWindow::setTextAlign(const QString& align) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj) {
        if (scene_ && scene_->activeTool() == canvas::CanvasTool::Text) {
            defaultTextAlign_ = align;
            if (ctxAlignL_) ctxAlignL_->setChecked(align == "left");
            if (ctxAlignC_) ctxAlignC_->setChecked(align == "center");
            if (ctxAlignR_) ctxAlignR_->setChecked(align == "right");
        }
        return;
    }
    if (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText) return;
    applyTextMetaKey("textAlign", align.toStdString(), "Text Alignment");
}

void MainWindow::setTextVAlign(const QString& vAlign) {
    applyTextMetaKey("textVAlign", vAlign.toStdString(), "Vertical Alignment");
}

void MainWindow::setSelectedOpacityPct(int pct) {
    auto* obj = findSelectedObject();
    if (!obj) return;
    int clamped = std::clamp(pct, 5, 100);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->opacity = clamped / 100.0;
    doc_.invalidateApproval();
    pushDocMutation("Change Opacity", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::stepLayerOrder(int delta) {
    auto* obj = findSelectedObject();
    if (!obj) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->zOrder += delta;
    doc_.invalidateApproval();
    pushDocMutation(delta > 0 ? "Bring Forward" : "Send Backward", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleSelectedLock() {
    auto* obj = findSelectedObject();
    if (!obj) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->locked = !obj->locked;
    doc_.invalidateApproval();
    pushDocMutation("Toggle Lock", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleSelectedVisibility() {
    auto* obj = findSelectedObject();
    if (!obj) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->visible = !obj->visible;
    doc_.invalidateApproval();
    pushDocMutation("Toggle Visibility", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleRulers() {
    showRulers_ = !showRulers_;
    if (hRuler_) hRuler_->setVisible(showRulers_);
    if (vRuler_) vRuler_->setVisible(showRulers_);
    if (rulerCorner_) rulerCorner_->setVisible(showRulers_);
    if (emptyRulersChk_) { updatingProps_ = true; emptyRulersChk_->setChecked(showRulers_); updatingProps_ = false; }
}

void MainWindow::toggleGuides() {
    bool on = !(guideColumns_ > 0 || showCenterGuides_);
    guideColumns_ = on ? 3 : 0;
    showCenterGuides_ = on;
    if (gdCols_) gdCols_->setValue(guideColumns_);
    if (gdCenter_) gdCenter_->setChecked(showCenterGuides_);
    if (ctxGuideToggle_) ctxGuideToggle_->setChecked(on);
    if (emptyGuidesChk_) { updatingProps_ = true; emptyGuidesChk_->setChecked(on); updatingProps_ = false; }
    refreshCanvas();
}

void MainWindow::toggleGrid() {
    showGrid_ = !showGrid_;
    if (gdGridChk_) gdGridChk_->setChecked(showGrid_);
    if (ctxGridToggle_) ctxGridToggle_->setChecked(showGrid_);
    if (emptyGridChk_) { updatingProps_ = true; emptyGridChk_->setChecked(showGrid_); updatingProps_ = false; }
    refreshCanvas();
}

void MainWindow::toggleExtras() {
    bool anyOn = (showGrid_ || guideColumns_ > 0 || showCenterGuides_ || showSafe_ || showBleed_);
    bool next = !anyOn;
    showGrid_ = next;
    guideColumns_ = next ? 3 : 0;
    showCenterGuides_ = next;
    showSafe_ = next;
    showBleed_ = next;
    if (gdGridChk_) gdGridChk_->setChecked(showGrid_);
    if (gdCols_) gdCols_->setValue(guideColumns_);
    if (gdCenter_) gdCenter_->setChecked(showCenterGuides_);
    if (gdSafe_) gdSafe_->setChecked(showSafe_);
    if (gdBleed_) gdBleed_->setChecked(showBleed_);
    if (ctxGuideToggle_) ctxGuideToggle_->setChecked(next);
    if (ctxGridToggle_) ctxGridToggle_->setChecked(next);
    if (ctxBleedToggle_) ctxBleedToggle_->setChecked(next);
    refreshCanvas();
}

void MainWindow::togglePanels() {
    setPanelsHidden(!panelsHidden_);
}

void MainWindow::navigatePage(int delta) {
    if (doc_.pages.empty()) return;
    int next = std::clamp(static_cast<int>(currentPageIndex_) + delta, 0, static_cast<int>(doc_.pages.size()) - 1);
    if (next == static_cast<int>(currentPageIndex_)) return;
    currentPageIndex_ = static_cast<size_t>(next);
    if (pagesList_) {
        pagesList_->blockSignals(true);
        pagesList_->setCurrentRow(next);
        pagesList_->blockSignals(false);
    }
    refreshCanvas();
    syncPropertiesPanel("");
    updateStatusBar();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress && isActiveWindow() && !QApplication::activeModalWidget()) {
        auto* ke = static_cast<QKeyEvent*>(event);
        QWidget* fw = QApplication::focusWidget();
        bool widgetTextFocus = isTextEditingWidget(fw);
        bool inlineCanvasEdit = (scene_ && scene_->focusItem() != nullptr);

        bool ctrl = (ke->modifiers() & Qt::ControlModifier) != 0;
        bool shift = (ke->modifiers() & Qt::ShiftModifier) != 0;
        bool alt = (ke->modifiers() & Qt::AltModifier) != 0;

        // Typography shortcuts work everywhere EXCEPT regular QLineEdit/QPlainTextEdit/QSpinBox inputs
        if (!widgetTextFocus && ctrl && !alt) {
            if (shift && (ke->key() == Qt::Key_Greater || ke->key() == Qt::Key_Period)) {
                stepFontSize(2);
                return true;
            }
            if (shift && (ke->key() == Qt::Key_Less || ke->key() == Qt::Key_Comma)) {
                stepFontSize(-2);
                return true;
            }
            if (shift && ke->key() == Qt::Key_L) { setTextAlign("left"); return true; }
            if (shift && ke->key() == Qt::Key_C) { setTextAlign("center"); return true; }
            if (shift && ke->key() == Qt::Key_R) { setTextAlign("right"); return true; }
            if (shift && ke->key() == Qt::Key_J) { setTextAlign("justify"); return true; }
            if (shift && ke->key() == Qt::Key_K) { toggleTextUppercase(); return true; }
            if (shift && ke->key() == Qt::Key_H) { toggleTextSmallCaps(); return true; }
            if (ke->key() == Qt::Key_B && !shift) { toggleTextBold(); return true; }
            if (ke->key() == Qt::Key_I && !shift) { toggleTextItalic(); return true; }
            if (ke->key() == Qt::Key_U && !shift) { toggleTextUnderline(); return true; }
        }
        if (!widgetTextFocus && ctrl && alt && !shift) {
            if (ke->key() == Qt::Key_C) { copySelectedTextStyle(); return true; }
            if (ke->key() == Qt::Key_V) { pasteSelectedTextStyle(); return true; }
        }
        if (!widgetTextFocus && !ctrl && alt && !shift) {
            if (auto* obj = findSelectedObject();
                obj && (obj->kind == document::ObjectKind::Text || obj->kind == document::ObjectKind::VariableText)) {
                if (ke->key() == Qt::Key_Right || ke->key() == Qt::Key_Left) {
                    int cur = parseMetaIntSafe(*obj, "letterSpacing", 0);
                    int next = std::clamp(cur + (ke->key() == Qt::Key_Right ? 5 : -5), -25, 100);
                    applyTextMetaKey("letterSpacing", std::to_string(next), "Adjust Tracking");
                    return true;
                }
                if (ke->key() == Qt::Key_Down || ke->key() == Qt::Key_Up) {
                    int cur = parseMetaIntSafe(*obj, "lineHeightPct", 120);
                    int next = std::clamp(cur + (ke->key() == Qt::Key_Down ? 5 : -5), 80, 250);
                    applyTextMetaKey("lineHeightPct", std::to_string(next), "Adjust Leading");
                    return true;
                }
            }
        }

        bool editingText = widgetTextFocus || inlineCanvasEdit;

        // Allow Tab to toggle full-canvas mode when not editing text
        if (!editingText && ke->key() == Qt::Key_Tab && ke->modifiers() == Qt::NoModifier) {
            togglePanels();
            return true;
        }
        if (editingText) return QMainWindow::eventFilter(watched, event);

        if (ctrl && !alt) {
            if (ke->key() == Qt::Key_Z && !shift) { undoStack_.undo(); return true; }
            if ((ke->key() == Qt::Key_Z && shift) || (ke->key() == Qt::Key_Y && !shift)) { undoStack_.redo(); return true; }
            if (ke->key() == Qt::Key_C && !shift) { copySelected(); return true; }
            if (ke->key() == Qt::Key_X && !shift) { cutSelected(); return true; }
            if (ke->key() == Qt::Key_V && !shift) { pasteClipboard(); return true; }
            if (ke->key() == Qt::Key_A && !shift) { if (scene_) scene_->selectAllObjects(); return true; }
            if (ke->key() == Qt::Key_D && !shift) { duplicateSelectedObject(); return true; }
            if (ke->key() == Qt::Key_Slash) { openShortcutsDialog(); return true; }
        }
        if (!ctrl && !alt) {
            if (ke->key() == Qt::Key_Question) { openShortcutsDialog(); return true; }
            if (ke->key() == Qt::Key_PageUp) { navigatePage(-1); return true; }
            if (ke->key() == Qt::Key_PageDown) { navigatePage(1); return true; }
            // Photoshop single-key opacity shortcuts 1..9 (10%..90%), 0 (100%)
            if (ke->key() >= Qt::Key_1 && ke->key() <= Qt::Key_9 && findSelectedObject()) {
                setSelectedOpacityPct((ke->key() - Qt::Key_0) * 10);
                return true;
            }
            if (ke->key() == Qt::Key_0 && findSelectedObject()) {
                setSelectedOpacityPct(100);
                return true;
            }
            // Route single-key tool shortcuts regardless of whether focus is on Layers or Canvas
            if (fw != view_) {
                switch (ke->key()) {
                    case Qt::Key_V: selectTool(canvas::CanvasTool::Select); return true;
                    case Qt::Key_T: selectTool(canvas::CanvasTool::Text); return true;
                    case Qt::Key_U:
                    case Qt::Key_R: selectTool(canvas::CanvasTool::Rect); return true;
                    case Qt::Key_E: selectTool(canvas::CanvasTool::Ellipse); return true;
                    case Qt::Key_I: selectTool(canvas::CanvasTool::Image); return true;
                    case Qt::Key_C: selectTool(canvas::CanvasTool::Crop); return true;
                    case Qt::Key_G: selectTool(canvas::CanvasTool::CalendarGrid); return true;
                    case Qt::Key_H: selectTool(canvas::CanvasTool::Hand); return true;
                    case Qt::Key_Z: selectTool(canvas::CanvasTool::Zoom); return true;
                    case Qt::Key_Delete:
                    case Qt::Key_Backspace: deleteSelectedObject(); return true;
                    case Qt::Key_Escape:
                        if (scene_) scene_->clearSelectionAndModes();
                        selectTool(canvas::CanvasTool::Select);
                        syncPropertiesPanel("");
                        return true;
                    default: break;
                }
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::selectTool(canvas::CanvasTool tool) {
    if (scene_) {
        scene_->setActiveTool(tool);
        if (tool != canvas::CanvasTool::Select && tool != canvas::CanvasTool::Crop) {
            scene_->exitCropMode();
        }
    }
    if (view_) {
        if (tool == canvas::CanvasTool::Hand) {
            view_->setDragMode(QGraphicsView::ScrollHandDrag);
            view_->setCursor(Qt::OpenHandCursor);
        } else if (tool == canvas::CanvasTool::Select) {
            view_->setDragMode(QGraphicsView::RubberBandDrag);
            view_->setCursor(Qt::ArrowCursor);
        } else if (tool == canvas::CanvasTool::Text) {
            view_->setDragMode(QGraphicsView::NoDrag);
            view_->setCursor(Qt::IBeamCursor);
        } else if (tool == canvas::CanvasTool::Zoom) {
            view_->setDragMode(QGraphicsView::NoDrag);
            view_->setCursor(Qt::CrossCursor);
        } else {
            view_->setDragMode(QGraphicsView::NoDrag);
            view_->setCursor(Qt::CrossCursor);
        }
    }
    auto it = toolActions_.find(static_cast<int>(tool));
    if (it != toolActions_.end() && it.value()) {
        it.value()->setChecked(true);
    }
    auto* sel = findSelectedObject();
    int cnt = (scene_ && sel) ? static_cast<int>(scene_->selectedObjectIds().size()) : 0;
    syncContextBar(sel, cnt);
}

void MainWindow::replaceImageById(const QString& id) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    QString path = QFileDialog::getOpenFileName(
        this, "Select Image", "",
        "Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg);;All Files (*)");
    if (path.isEmpty()) return;
    replaceImageSlotFromPath(id, path);
}

void MainWindow::replaceImageSlotFromPath(const QString& objectId, const QString& path) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    document::DocObject* target = nullptr;
    for (auto& o : doc_.pages[currentPageIndex_].objects) {
        if (QString::fromStdString(o.id) == objectId && o.kind == document::ObjectKind::Image) {
            target = &o;
            break;
        }
    }
    if (!target) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    QByteArray raw = f.readAll();
    QImage img;
    img.loadFromData(raw);
    if (img.isNull()) {
        QMessageBox::warning(this, "Image Error", "Unsupported or corrupt image file.");
        return;
    }
    std::string bytes(raw.constData(), static_cast<size_t>(raw.size()));
    std::string hash = core::sha256Hex(bytes);
    std::string ext = QFileInfo(path).suffix().toLower().toStdString();
    if (ext.empty()) ext = "png";
    std::string assetKey = "assets/" + hash.substr(0, 16) + "." + ext;

    auto before = DocumentLayoutSnapshot::capture(doc_);
    doc_.assets[assetKey] = std::move(bytes);
    target->assetPath = assetKey;
    target->imagePixelW = img.width();
    target->imagePixelH = img.height();
    doc_.invalidateApproval();
    pushDocMutation("Replace Slot Image", before);
    refreshCanvas();
    syncPropertiesPanel(objectId);
    if (statusBar()) {
        statusBar()->showMessage(
            QString("Replaced photo in '%1' with %2 (%3×%4 px)")
                .arg(QString::fromStdString(target->name.empty() ? target->id : target->name))
                .arg(QFileInfo(path).fileName())
                .arg(img.width())
                .arg(img.height()),
            4500);
    }
}

void MainWindow::deleteSelectedObject() {
    if (currentPageIndex_ >= doc_.pages.size() || !scene_) return;
    QStringList ids = scene_->selectedObjectIds();
    if (ids.isEmpty()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    auto& objs = doc_.pages[currentPageIndex_].objects;
    objs.erase(std::remove_if(objs.begin(), objs.end(),
                              [&](const document::DocObject& o) {
                                  return !o.locked && ids.contains(QString::fromStdString(o.id));
                              }),
               objs.end());
    scene_->clearSelectionAndModes();
    doc_.invalidateApproval();
    pushDocMutation(ids.size() > 1 ? "Delete Selection" : "Delete Object", before);
    refreshCanvas();
    syncPropertiesPanel("");
}

void MainWindow::alignSelected(int mode) {
    if (!scene_ || currentPageIndex_ >= doc_.pages.size()) return;
    QStringList ids = scene_->selectedObjectIds();
    if (ids.isEmpty()) return;

    auto& pageObjs = doc_.pages[currentPageIndex_].objects;
    std::vector<document::DocObject*> targets;
    for (auto& o : pageObjs) {
        if (ids.contains(QString::fromStdString(o.id)) && !o.locked) targets.push_back(&o);
    }
    if (targets.empty()) return;

    const auto& boxes = doc_.pages[currentPageIndex_].boxes;
    int64_t refLeft = boxes.safeUm;
    int64_t refRight = boxes.trimBox.w - boxes.safeUm;
    int64_t refTop = boxes.safeUm;
    int64_t refBottom = boxes.trimBox.h - boxes.safeUm;

    if (targets.size() >= 2) {
        refLeft = targets[0]->bounds.x;
        refRight = targets[0]->bounds.x + targets[0]->bounds.w;
        refTop = targets[0]->bounds.y;
        refBottom = targets[0]->bounds.y + targets[0]->bounds.h;
        for (const auto* t : targets) {
            refLeft = std::min(refLeft, t->bounds.x);
            refRight = std::max(refRight, t->bounds.x + t->bounds.w);
            refTop = std::min(refTop, t->bounds.y);
            refBottom = std::max(refBottom, t->bounds.y + t->bounds.h);
        }
    }
    int64_t refMidX = (refLeft + refRight) / 2;
    int64_t refMidY = (refTop + refBottom) / 2;

    auto before = DocumentLayoutSnapshot::capture(doc_);
    for (auto* obj : targets) {
        switch (mode) {
            case 0: obj->bounds.x = refLeft; break;
            case 1: obj->bounds.x = refMidX - obj->bounds.w / 2; break;
            case 2: obj->bounds.x = refRight - obj->bounds.w; break;
            case 3: obj->bounds.y = refTop; break;
            case 4: obj->bounds.y = refMidY - obj->bounds.h / 2; break;
            case 5: obj->bounds.y = refBottom - obj->bounds.h; break;
            default: break;
        }
    }
    doc_.invalidateApproval();
    pushDocMutation(targets.size() > 1 ? "Align Selection" : "Align Object", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(targets.front()->id));
}

void MainWindow::distributeSelected(bool horizontal) {
    if (!scene_ || currentPageIndex_ >= doc_.pages.size()) return;
    QStringList ids = scene_->selectedObjectIds();
    if (ids.size() < 3) return;

    auto& pageObjs = doc_.pages[currentPageIndex_].objects;
    std::vector<document::DocObject*> targets;
    for (auto& o : pageObjs) {
        if (ids.contains(QString::fromStdString(o.id)) && !o.locked) targets.push_back(&o);
    }
    if (targets.size() < 3) return;

    std::sort(targets.begin(), targets.end(), [&](const document::DocObject* a, const document::DocObject* b) {
        return horizontal ? (a->bounds.x < b->bounds.x) : (a->bounds.y < b->bounds.y);
    });

    int64_t start = horizontal ? targets.front()->bounds.x : targets.front()->bounds.y;
    int64_t end = horizontal ? (targets.back()->bounds.x + targets.back()->bounds.w)
                             : (targets.back()->bounds.y + targets.back()->bounds.h);
    int64_t totalSize = 0;
    for (const auto* t : targets) totalSize += horizontal ? t->bounds.w : t->bounds.h;
    int64_t gap = (end - start - totalSize) / static_cast<int64_t>(targets.size() - 1);

    auto before = DocumentLayoutSnapshot::capture(doc_);
    int64_t cursor = start;
    for (auto* t : targets) {
        if (horizontal) {
            t->bounds.x = cursor;
            cursor += t->bounds.w + gap;
        } else {
            t->bounds.y = cursor;
            cursor += t->bounds.h + gap;
        }
    }
    doc_.invalidateApproval();
    pushDocMutation(horizontal ? "Distribute Horizontally" : "Distribute Vertically", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(targets.front()->id));
}

void MainWindow::reorderSelected(bool toFront) {
    auto* obj = findSelectedObject();
    if (!obj || currentPageIndex_ >= doc_.pages.size()) return;
    auto& objs = doc_.pages[currentPageIndex_].objects;
    int minZ = objs.front().zOrder;
    int maxZ = objs.front().zOrder;
    for (const auto& o : objs) {
        minZ = std::min(minZ, o.zOrder);
        maxZ = std::max(maxZ, o.zOrder);
    }
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->zOrder = toFront ? (maxZ + 1) : (minZ - 1);
    doc_.invalidateApproval();
    pushDocMutation(toFront ? "Bring to Front" : "Send to Back", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::openNewProjectDialog() {
    NewProjectDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    doc_ = document::TemplateFactory::createDocumentWithConfig(
        dlg.selectedTemplateId().toStdString(),
        dlg.projectTitle().toStdString(),
        dlg.startYear(),
        dlg.startMonth(),
        dlg.pageConfig(),
        dlg.companyName().toStdString(),
        dlg.contactLine().toStdString()
    );
    calendar::WeekRules rules;
    rules.firstWeekday = dlg.weekStart();
    numeralScript_ = dlg.numeralScript();
    calendar_ = calendar::CalendarService::generate(
        {dlg.startYear(), dlg.startMonth(), dlg.monthCount()}, rules);
    calendar::CalendarService::attachDatasets(calendar_, holidays_, "", doc_.holidayDatasetHash,
                                              thaban_, "", doc_.thabanDatasetHash);
    currentPageIndex_ = 0;
    undoStack_.clear();
    if (scene_) scene_->clearCaches();
    refreshPagesList();
    refreshCanvas();
    syncPropertiesPanel("");
    view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
    updateStatusBar();
}

void MainWindow::openDatasetManager(datasets::DatasetKind kind) {
    DatasetManagerDialog dlg(kind, calYear_ ? calYear_->value() : 2027, &db_, this);
    if (dlg.exec() != QDialog::Accepted || !dlg.hasApprovedData()) return;
    if (kind == datasets::DatasetKind::Holiday) {
        holidays_ = dlg.report().holidays;
        doc_.holidayCsv = dlg.report().rawCsv;
        doc_.holidayDatasetHash = dlg.report().sha256;
    } else {
        thaban_ = dlg.report().thaban;
        doc_.thabanCsv = dlg.report().rawCsv;
        doc_.thabanDatasetHash = dlg.report().sha256;
    }
    calendar::CalendarService::attachDatasets(calendar_, holidays_, "", doc_.holidayDatasetHash,
                                              thaban_, "", doc_.thabanDatasetHash);
    refreshCanvas();
    updateStatusBar();
}

void MainWindow::openPrintProofDialog() {
    export_engine::SvgExportOptions opts;
    opts.numeralScript = numeralScript_;
    opts.thabanScript = thabanScript_;
    opts.primaryDict = dict_;
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    opts.showIsoWeeks = showIsoWeeks_;
    opts.showAdjacentDates = showAdjacentDates_;
    opts.bilingualWeekdays = bilingualWeekdays_;
    opts.secondaryWeekdayLocale = secondaryWeekdayLocale_;
    PrintProofDialog dlg(&doc_, &calendar_, currentPageIndex_, opts, this);
    dlg.exec();
}

void MainWindow::openPrintStudio() {
    export_engine::SvgExportOptions opts;
    opts.numeralScript = numeralScript_;
    opts.thabanScript = thabanScript_;
    opts.primaryDict = dict_;
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    opts.showIsoWeeks = showIsoWeeks_;
    opts.showAdjacentDates = showAdjacentDates_;
    opts.bilingualWeekdays = bilingualWeekdays_;
    opts.secondaryWeekdayLocale = secondaryWeekdayLocale_;
    PrintStudioDialog dlg(&doc_, &calendar_, currentPageIndex_, opts, this);
    dlg.exec();
    updateStatusBar();
}

void MainWindow::openBatchDialog() {
    BatchDialog dlg(&doc_, &calendar_, this);
    dlg.exec();
}

void MainWindow::openLanguageDialog() {
    LanguageDialog dlg(&dict_, numeralScript_, this);
    if (dlg.exec() == QDialog::Accepted) refreshCanvas();
}

void MainWindow::openShortcutsDialog() {
    ShortcutsDialog dlg(this);
    dlg.exec();
}

bool MainWindow::saveOcal(const QString& path) {
    QString target = path;
    if (target.isEmpty()) {
        target = QFileDialog::getSaveFileName(this, "Save Omega Calendar Project",
                                              QString::fromStdString(doc_.documentId) + ".ocal",
                                              "Omega Calendar (*.ocal)");
    }
    if (target.isEmpty()) return false;
    std::string err;
    if (!document::OcalArchive::save(target.toStdString(), doc_, err)) {
        QMessageBox::warning(this, "Save Failed", QString::fromStdString(err));
        return false;
    }
    currentFilePath_ = target;
    statusBar()->showMessage("Saved: " + target, 5000);
    return true;
}

bool MainWindow::loadOcal(const QString& path) {
    QString target = path;
    if (target.isEmpty()) {
        target = QFileDialog::getOpenFileName(this, "Open Omega Calendar Project", "", "Omega Calendar (*.ocal)");
    }
    if (target.isEmpty()) return false;
    document::Document loaded;
    std::string err;
    if (!document::OcalArchive::load(target.toStdString(), loaded, err)) {
        QMessageBox::warning(this, "Open Failed", QString::fromStdString(err));
        return false;
    }
    doc_ = std::move(loaded);
    currentFilePath_ = target;
    currentPageIndex_ = 0;
    undoStack_.clear();
    if (scene_) scene_->clearCaches();
    int yr = calYear_ ? calYear_->value() : 2027;
    if (!doc_.holidayCsv.empty()) {
        auto hRep = datasets::DatasetService::previewImport(
            doc_.holidayCsv, {}, datasets::DatasetKind::Holiday, yr, "embedded_holidays.csv");
        if (!hRep.hasErrors()) {
            holidays_ = hRep.holidays;
            doc_.holidayDatasetHash = hRep.sha256;
        }
    }
    if (!doc_.thabanCsv.empty()) {
        auto tRep = datasets::DatasetService::previewImport(
            doc_.thabanCsv, {}, datasets::DatasetKind::Thaban, yr, "embedded_thaban.csv");
        if (!tRep.hasErrors()) {
            thaban_ = tRep.thaban;
            doc_.thabanDatasetHash = tRep.sha256;
        }
    }
    calendar::CalendarService::attachDatasets(calendar_, holidays_, "", doc_.holidayDatasetHash,
                                              thaban_, "", doc_.thabanDatasetHash);
    refreshPagesList();
    refreshCanvas();
    syncPropertiesPanel("");
    view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
    updateStatusBar();
    return true;
}

void MainWindow::exportCurrentSvg(const QString& path) {
    std::string err;
    export_engine::SvgExportOptions opts;
    opts.numeralScript = numeralScript_;
    opts.thabanScript = thabanScript_;
    opts.primaryDict = dict_;
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    opts.showIsoWeeks = showIsoWeeks_;
    opts.showAdjacentDates = showAdjacentDates_;
    opts.bilingualWeekdays = bilingualWeekdays_;
    opts.secondaryWeekdayLocale = secondaryWeekdayLocale_;
    export_engine::SvgExporter::exportPageToFile(path.toStdString(), doc_, currentPageIndex_, calendar_, opts, err);
}

void MainWindow::toggleDarkTheme() {
    darkTheme_ = !darkTheme_;
    setStyleSheet(darkTheme_ ? darkThemeQss() : lightThemeQss());
    if (scene_) scene_->setBackgroundBrush(darkTheme_ ? QColor("#181818") : QColor("#cbd5e1"));
}

void MainWindow::updateStatusBar() {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    const auto& p = doc_.pages[currentPageIndex_];
    int zoomPct = view_ ? static_cast<int>(std::round(view_->transform().m11() * 100.0)) : 100;
    if (ctxZoomLbl_) ctxZoomLbl_->setText(QString("%1%").arg(zoomPct));
    QString proofBadge = softProofCmyk_
                             ? (fograLut_.isLoaded() ? "  •  [FOGRA39L Soft Proof]" : "  •  [CMYK Soft Proof]")
                             : "";
    statusBar()->showMessage(
        QString("%1  •  Page %2/%3 (%4)  •  %5 × %6 mm  •  Zoom %7%%8  •  V Select  T Text  C Crop  Tab Panels  ? Shortcuts")
            .arg(QString::fromStdString(doc_.title))
            .arg(currentPageIndex_ + 1)
            .arg(doc_.pages.size())
            .arg(QString::fromStdString(p.name))
            .arg(document::umToMm(p.boxes.trimBox.w), 0, 'f', 0)
            .arg(document::umToMm(p.boxes.trimBox.h), 0, 'f', 0)
            .arg(zoomPct)
            .arg(proofBadge)
    );
}

void MainWindow::loadBundledManipur2027Datasets() {
    QStringList roots = {
        QApplication::applicationDirPath() + "/resources/datasets",
        QApplication::applicationDirPath() + "/../resources/datasets",
        QStringLiteral("resources/datasets")
    };
    auto readFirst = [&](const QString& filename) -> QByteArray {
        for (const auto& r : roots) {
            QFile f(r + "/" + filename);
            if (f.exists() && f.open(QIODevice::ReadOnly)) return f.readAll();
        }
        return {};
    };

    QByteArray holBytes = readFirst("manipur_holiday_list_2027.csv");
    if (!holBytes.isEmpty()) {
        std::string s(holBytes.constData(), static_cast<size_t>(holBytes.size()));
        auto rep = datasets::DatasetService::previewImport(s, {}, datasets::DatasetKind::Holiday, 2027, "manipur_holiday_list_2027.csv");
        if (!rep.hasErrors()) {
            holidays_ = rep.holidays;
            doc_.holidayCsv = rep.rawCsv;
            doc_.holidayDatasetHash = rep.sha256;
        }
    }

    QByteArray thBytes = readFirst("manipur_thaban_list_2027.csv");
    if (!thBytes.isEmpty()) {
        std::string s(thBytes.constData(), static_cast<size_t>(thBytes.size()));
        auto rep = datasets::DatasetService::previewImport(s, {}, datasets::DatasetKind::Thaban, 2027, "manipur_thaban_list_2027.csv");
        if (!rep.hasErrors()) {
            thaban_ = rep.thaban;
            doc_.thabanCsv = rep.rawCsv;
            doc_.thabanDatasetHash = rep.sha256;
        }
    }

    calendar::CalendarService::attachDatasets(calendar_, holidays_, "manipur-hol-2027", doc_.holidayDatasetHash,
                                              thaban_, "manipur-thaban-2027", doc_.thabanDatasetHash);
}

void MainWindow::insertModule(const QString& moduleId) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    auto& page = doc_.pages[currentPageIndex_];
    double wMm = document::umToMm(page.boxes.trimBox.w);
    double hMm = document::umToMm(page.boxes.trimBox.h);
    double safeMm = document::umToMm(page.boxes.safeUm);
    double innerW = wMm - 2 * safeMm;
    std::string suffix = "-" + std::to_string(page.objects.size() + 1) + "-" + std::to_string(doc_.revision);

    auto before = DocumentLayoutSnapshot::capture(doc_);
    document::Color accent{document::ColorSpace::RGB, 0, 0, 0, 0, "", 30, 58, 138, 1.0};
    document::Color white{document::ColorSpace::RGB, 0, 0, 0, 0, "", 255, 255, 255, 1.0};
    document::Color slate{document::ColorSpace::RGB, 0, 0, 0, 0, "", 71, 85, 105, 1.0};

    if (moduleId == "header") {
        document::DocObject band;
        band.id = "mod-hdr-band" + suffix; band.kind = document::ObjectKind::Rect;
        band.name = "Header Band"; band.bounds = {0, 0, page.boxes.trimBox.w, document::mmToUm(24.0)};
        band.fill = accent; band.zOrder = 2;
        page.objects.push_back(band);
        document::DocObject txt;
        txt.id = "mod-hdr-txt" + suffix; txt.kind = document::ObjectKind::VariableText;
        txt.variableKey = "company_name"; txt.name = "Header Title"; txt.text = "Organization / Brand Header";
        txt.bounds = {document::mmToUm(safeMm + 2), document::mmToUm(7.0), document::mmToUm(innerW - 4), document::mmToUm(10.0)};
        txt.fill = white; txt.zOrder = 12;
        page.objects.push_back(txt);
    } else if (moduleId == "footer") {
        document::DocObject band;
        band.id = "mod-ftr-band" + suffix; band.kind = document::ObjectKind::Rect;
        band.name = "Footer Strip"; band.bounds = {0, document::mmToUm(hMm - 14.0), page.boxes.trimBox.w, document::mmToUm(14.0)};
        band.fill = accent; band.zOrder = 2;
        page.objects.push_back(band);
        document::DocObject txt;
        txt.id = "mod-ftr-txt" + suffix; txt.kind = document::ObjectKind::VariableText;
        txt.variableKey = "contact_line"; txt.name = "Footer Contact"; txt.text = "Address • Phone • Website";
        txt.bounds = {document::mmToUm(safeMm), document::mmToUm(hMm - 10.5), document::mmToUm(innerW), document::mmToUm(7.0)};
        txt.fill = white; txt.zOrder = 12;
        page.objects.push_back(txt);
    } else if (moduleId == "calendar-month") {
        document::DocObject g;
        g.id = "mod-cal" + suffix; g.kind = document::ObjectKind::CalendarGrid;
        g.name = "Calendar Month Module"; g.bounds = {document::mmToUm(safeMm), document::mmToUm(hMm * 0.45), document::mmToUm(innerW), document::mmToUm(hMm * 0.36)};
        g.fill = accent; g.zOrder = 10;
        page.objects.push_back(g);
    } else if (moduleId == "hero-image") {
        document::DocObject img;
        img.id = "mod-hero" + suffix; img.kind = document::ObjectKind::Image;
        img.name = "Hero Image Slot"; img.bounds = {document::mmToUm(safeMm), document::mmToUm(28.0), document::mmToUm(innerW), document::mmToUm(hMm * 0.30)};
        img.metadata["gradientMask"] = "top-to-bottom";
        img.metadata["gradientStrength"] = "40";
        img.zOrder = 5;
        page.objects.push_back(img);
    } else if (moduleId == "photo-collage") {
        double gap = 3.0;
        double cw = (innerW - 2 * gap) / 3.0;
        double ch = hMm * 0.18;
        for (int i = 0; i < 3; ++i) {
            document::DocObject img;
            img.id = "mod-collage-" + std::to_string(i) + suffix; img.kind = document::ObjectKind::Image;
            img.name = "Collage Slot " + std::to_string(i + 1);
            img.bounds = {document::mmToUm(safeMm + i * (cw + gap)), document::mmToUm(30.0), document::mmToUm(cw), document::mmToUm(ch)};
            img.zOrder = 5;
            page.objects.push_back(img);
        }
    } else if (moduleId == "holiday-legend") {
        document::DocObject leg;
        leg.id = "mod-legend" + suffix; leg.kind = document::ObjectKind::Legend;
        leg.name = "Holiday Legend Module";
        leg.bounds = {document::mmToUm(safeMm), document::mmToUm(hMm * 0.80), document::mmToUm(innerW * 0.65), document::mmToUm(34.0)};
        leg.zOrder = 8;
        page.objects.push_back(leg);
    } else if (moduleId == "branding-block") {
        document::DocObject logo;
        logo.id = "mod-logo" + suffix; logo.kind = document::ObjectKind::Image;
        logo.name = "Logo Slot"; logo.bounds = {document::mmToUm(safeMm), document::mmToUm(32.0), document::mmToUm(36.0), document::mmToUm(28.0)};
        logo.zOrder = 8;
        page.objects.push_back(logo);
        document::DocObject name;
        name.id = "mod-brand-name" + suffix; name.kind = document::ObjectKind::VariableText;
        name.variableKey = "company_name"; name.name = "Company Name"; name.text = "Omega Offset Printers";
        name.bounds = {document::mmToUm(safeMm + 40.0), document::mmToUm(34.0), document::mmToUm(innerW - 40.0), document::mmToUm(10.0)};
        name.fill = accent; name.zOrder = 10;
        page.objects.push_back(name);
        document::DocObject contact;
        contact.id = "mod-brand-contact" + suffix; contact.kind = document::ObjectKind::VariableText;
        contact.variableKey = "contact_line"; contact.name = "Contact Details"; contact.text = "Paona Bazar, Imphal • Call: 0000-000000";
        contact.bounds = {document::mmToUm(safeMm + 40.0), document::mmToUm(46.0), document::mmToUm(innerW - 40.0), document::mmToUm(7.0)};
        contact.fill = slate; contact.zOrder = 10;
        page.objects.push_back(contact);
    } else if (moduleId == "dept-strip") {
        document::DocObject bar;
        bar.id = "mod-dept" + suffix; bar.kind = document::ObjectKind::Rect;
        bar.name = "Department / Services Strip";
        bar.bounds = {document::mmToUm(safeMm), document::mmToUm(hMm * 0.28), document::mmToUm(innerW), document::mmToUm(20.0)};
        bar.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 241, 245, 249, 1.0};
        bar.stroke = accent; bar.strokeWidthUm = document::mmToUm(0.35); bar.zOrder = 4;
        page.objects.push_back(bar);
    } else if (moduleId == "notes-box") {
        document::DocObject box;
        box.id = "mod-notes" + suffix; box.kind = document::ObjectKind::Rect;
        box.name = "Notes Box";
        box.bounds = {document::mmToUm(safeMm), document::mmToUm(hMm * 0.72), document::mmToUm(innerW), document::mmToUm(46.0)};
        box.fill = white; box.stroke = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 203, 213, 225, 1.0};
        box.strokeWidthUm = document::mmToUm(0.3); box.zOrder = 4;
        page.objects.push_back(box);
        document::DocObject lbl;
        lbl.id = "mod-notes-lbl" + suffix; lbl.kind = document::ObjectKind::Text;
        lbl.name = "Notes Header"; lbl.text = "NOTES & REMINDERS";
        lbl.bounds = {document::mmToUm(safeMm + 3), document::mmToUm(hMm * 0.72 + 2), document::mmToUm(innerW - 6), document::mmToUm(6.0)};
        lbl.fill = accent; lbl.zOrder = 10;
        page.objects.push_back(lbl);
    }

    pushDocMutation("Insert Module: " + moduleId, before);
    refreshCanvas();
}

void MainWindow::fitPage() {
    if (view_ && scene_ && !scene_->sceneRect().isEmpty()) {
        view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        updateStatusBar();
    }
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    fitPage();
    QTimer::singleShot(0, this, &MainWindow::fitPage);
}

void MainWindow::loadFogra39Lut() {
    QStringList candidates = {
        QApplication::applicationDirPath() + "/resources/color/coated.bin",
        QApplication::applicationDirPath() + "/../resources/color/coated.bin",
        QStringLiteral("resources/color/coated.bin")
    };
    for (const auto& path : candidates) {
        if (QFile::exists(path) && fograLut_.loadFromFile(path.toStdString())) {
            return;
        }
    }
}

void MainWindow::openCalendarTab() {
    if (rightDock_) { rightDock_->show(); rightDock_->raise(); }
    if (rightTabs_) rightTabs_->setCurrentIndex(1);
}

void MainWindow::setSoftProofEnabled(bool enabled) {
    softProofCmyk_ = enabled;
    if (softProofAct_) {
        softProofAct_->blockSignals(true);
        softProofAct_->setChecked(enabled);
        softProofAct_->blockSignals(false);
    }
    refreshCanvas();
    updateStatusBar();
}

void MainWindow::toggleSoftProofCmyk() {
    setSoftProofEnabled(!softProofCmyk_);
}

void MainWindow::convertSelectedTextScript(const QString& mode) {
    if (scene_) scene_->commitActiveInlineTextEdit();
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) {
        return;
    }
    std::string nextText = obj->text;
    std::string autoFont;
    if (mode == "mayek") {
        nextText = localization::bengaliToMayek(obj->text).text;
        autoFont = "Noto Sans Meetei Mayek";
    } else if (mode == "bengali") {
        nextText = localization::mayekToBengali(obj->text).text;
        autoFont = "Noto Sans Bengali";
    } else if (mode == "latin") {
        nextText = localization::latinToMayek(obj->text);
        autoFont = "Noto Sans Meetei Mayek";
    } else if (mode == "swap") {
        auto det = localization::detectScript(obj->text);
        nextText = localization::swapScripts(obj->text).text;
        if (det == localization::ScriptKind::Bengali) autoFont = "Noto Sans Meetei Mayek";
        else if (det == localization::ScriptKind::MeiteiMayek) autoFont = "Noto Sans Bengali";
    }
    if (nextText == obj->text) return;

    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->text = nextText;
    if (!autoFont.empty()) {
        QString cur = QString::fromStdString(obj->fontFamily);
        if (cur.isEmpty() || (autoFont == "Noto Sans Meetei Mayek" && !cur.contains("Meetei", Qt::CaseInsensitive)) ||
            (autoFont == "Noto Sans Bengali" && !cur.contains("Bengali", Qt::CaseInsensitive))) {
            obj->fontFamily = autoFont;
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Convert Script (" + mode + ")", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::convertAllPageTextScripts() {
    if (scene_) scene_->commitActiveInlineTextEdit();
    if (currentPageIndex_ >= doc_.pages.size()) return;
    auto& page = doc_.pages[currentPageIndex_];
    auto before = DocumentLayoutSnapshot::capture(doc_);
    int changed = 0;
    for (auto& obj : page.objects) {
        if (obj.locked) continue;
        if (obj.kind != document::ObjectKind::Text && obj.kind != document::ObjectKind::VariableText) continue;
        auto det = localization::detectScript(obj.text);
        if (det != localization::ScriptKind::Bengali &&
            det != localization::ScriptKind::MeiteiMayek &&
            det != localization::ScriptKind::Mixed) continue;
        std::string nextText = localization::swapScripts(obj.text).text;
        if (nextText != obj.text) {
            obj.text = nextText;
            if (det == localization::ScriptKind::Bengali) obj.fontFamily = "Noto Sans Meetei Mayek";
            else if (det == localization::ScriptKind::MeiteiMayek) obj.fontFamily = "Noto Sans Bengali";
            ++changed;
        }
    }
    if (changed > 0) {
        doc_.invalidateApproval();
        pushDocMutation("Swap Page Scripts", before);
        refreshCanvas();
        syncPropertiesPanel(scene_ ? scene_->selectedObjectId() : "");
    }
}

void MainWindow::refreshPrintThemePreview() {
    if (!themePalette_ || !themeContrastLbl_) return;
    int idx = themePalette_->currentIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= currentThemePalettes_.size()) return;
    const auto& pal = currentThemePalettes_[static_cast<size_t>(idx)];
    const color::CmykColor cols[6] = {pal.heading, pal.subheading, pal.bodyText, pal.accent, pal.background, pal.secondaryBg};
    const char* roleNames[6] = {"Heading", "Subheading", "Body Text", "Accent", "Background", "Secondary Bg"};
    for (size_t i = 0; i < 6; ++i) {
        auto* chip = themeSwatchChips_[i];
        if (!chip) continue;
        auto rgb = fograLut_.cmykToRgb(cols[i]);
        QString hex = QString::fromStdString(color::rgbToHex(rgb));
        chip->setStyleSheet(QString("background: %1; border: 1px solid #475569; border-radius: 3px;").arg(hex));
        chip->setToolTip(QString("%1: %2  (C%3 M%4 Y%5 K%6 • TAC %7%)")
                             .arg(roleNames[i]).arg(hex)
                             .arg(cols[i].c).arg(cols[i].m).arg(cols[i].y).arg(cols[i].k)
                             .arg(color::totalInkCoverage(cols[i])));
    }
    auto headRgb = fograLut_.cmykToRgb(pal.heading);
    double wRatio = color::wcagContrast(headRgb, {255, 255, 255});
    double dRatio = color::wcagContrast(headRgb, {15, 23, 42});
    double best = std::max(wRatio, dRatio);
    int tac = color::totalInkCoverage(pal.heading);
    if (best >= 4.5 && tac <= 300) {
        themeContrastLbl_->setText(QString("Contrast %1:1 ✓ Print Ready (TAC %2%)").arg(best, 0, 'f', 1).arg(tac));
        themeContrastLbl_->setStyleSheet("color: #34d399; font-size: 11px;");
    } else if (best >= 3.0) {
        themeContrastLbl_->setText(QString("Contrast %1:1 • Good (TAC %2%)").arg(best, 0, 'f', 1).arg(tac));
        themeContrastLbl_->setStyleSheet("color: #60a5fa; font-size: 11px;");
    } else {
        themeContrastLbl_->setText(QString("Contrast %1:1 ⚠ Low Contrast").arg(best, 0, 'f', 1));
        themeContrastLbl_->setStyleSheet("color: #f59e0b; font-size: 11px;");
    }
}

void MainWindow::applyPrintTheme(const color::PrintPalette& pal, bool allPages) {
    if (doc_.pages.empty()) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);

    auto makeDocColor = [&](const color::CmykColor& ink) {
        auto rgb = fograLut_.cmykToRgb(ink);
        document::Color c;
        c.space = document::ColorSpace::RGB;
        c.c = ink.c / 100.0;
        c.m = ink.m / 100.0;
        c.y = ink.y / 100.0;
        c.k = ink.k / 100.0;
        c.r = rgb.r;
        c.g = rgb.g;
        c.b = rgb.b;
        c.tint = 1.0;
        return c;
    };
    auto toHex = [&](const color::CmykColor& ink) {
        return color::rgbToHex(fograLut_.cmykToRgb(ink));
    };

    auto headRgb = fograLut_.cmykToRgb(pal.heading);
    double wRatio = color::wcagContrast(headRgb, {255, 255, 255});
    double dRatio = color::wcagContrast(headRgb, {15, 23, 42});
    std::string headerTextHex = (wRatio >= dRatio) ? "#FFFFFF" : "#0F172A";
    std::string headHex = toHex(pal.heading);
    std::string bodyHex = toHex(pal.bodyText);
    std::string accentHex = toHex(pal.accent);
    std::string subBgHex = toHex(pal.secondaryBg);

    size_t startIdx = allPages ? 0 : currentPageIndex_;
    size_t endIdx = allPages ? doc_.pages.size() : std::min(currentPageIndex_ + 1, doc_.pages.size());

    for (size_t pi = startIdx; pi < endIdx; ++pi) {
        auto& page = doc_.pages[pi];
        for (auto& obj : page.objects) {
            if (obj.kind == document::ObjectKind::CalendarGrid) {
                obj.fill = makeDocColor(pal.heading);
                obj.metadata["accentColor"] = headHex;
                obj.metadata["calMonthColor"] = headerTextHex;
                obj.metadata["calSubMonthColor"] = headerTextHex;
                obj.metadata["weekdayBg"] = subBgHex;
                obj.metadata["sunHeaderBg"] = accentHex;
                obj.metadata["calWeekdayColor"] = bodyHex;
                obj.metadata["calDateColor"] = bodyHex;
                obj.metadata["calSunColor"] = accentHex;
                obj.metadata["calDateSunColor"] = accentHex;
                obj.metadata["calHolidayColor"] = accentHex;
            } else if (obj.kind == document::ObjectKind::Legend) {
                obj.fill = makeDocColor(pal.heading);
                obj.metadata["accentColor"] = headHex;
                auto lsIt = obj.metadata.find("legendStyle");
                std::string ls = (lsIt != obj.metadata.end()) ? lsIt->second : "";
                bool hasDarkHeader = (ls == "advisory" || ls == "multicolumn" || ls == "table");
                obj.metadata["legTitleColor"] = hasDarkHeader ? headerTextHex : headHex;
                obj.metadata["legBodyColor"] = bodyHex;
            } else if (obj.kind == document::ObjectKind::Rect) {
                std::string nameLower = obj.name;
                std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (nameLower.find("header") != std::string::npos ||
                    nameLower.find("band") != std::string::npos ||
                    nameLower.find("accent") != std::string::npos ||
                    nameLower.find("footer") != std::string::npos) {
                    obj.fill = makeDocColor(pal.heading);
                }
            } else if (obj.kind == document::ObjectKind::Text || obj.kind == document::ObjectKind::VariableText) {
                std::string nameLower = obj.name;
                std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                bool hasCustomStyle = !parseMetaStrSafe(obj, "richRuns").empty() ||
                                      !parseMetaStrSafe(obj, "textBgColor").empty();
                if (!hasCustomStyle &&
                    (nameLower.find("company") != std::string::npos || nameLower.find("title") != std::string::npos)) {
                    obj.fill = makeDocColor((wRatio >= dRatio) ? color::CmykColor{0, 0, 0, 0} : color::CmykColor{0, 0, 0, 95});
                }
            }
        }
    }

    doc_.invalidateApproval();
    pushDocMutation(allPages ? "Apply Theme to All Pages" : "Apply CMYK Theme", before);
    refreshPagesList();
    refreshCanvas();
    syncPropertiesPanel(scene_ ? scene_->selectedObjectId() : "");
}

void MainWindow::applyPrintThemeByIndex(int idx, bool allPages) {
    if (themePalette_ && idx >= 0 && idx < themePalette_->count()) {
        themePalette_->setCurrentIndex(idx);
    }
    if (idx >= 0 && static_cast<size_t>(idx) < currentThemePalettes_.size()) {
        applyPrintTheme(currentThemePalettes_[static_cast<size_t>(idx)], allPages);
    }
}

void MainWindow::exportCurrentPrintThemeAse() {
    if (!themePalette_) return;
    int idx = themePalette_->currentIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= currentThemePalettes_.size()) return;
    const auto& pal = currentThemePalettes_[static_cast<size_t>(idx)];
    QString suggested = QString::fromStdString(pal.name).toLower().replace(' ', '-') + ".ase";
    QString path = QFileDialog::getSaveFileName(this, "Export Adobe Swatch Exchange (.ASE)", suggested,
                                                "Adobe Swatch Exchange (*.ase)");
    if (path.isEmpty()) return;
    std::string bytes = color::exportPaletteAse(pal);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, "Export Failed", "Could not write file:\n" + path);
        return;
    }
    f.write(bytes.data(), static_cast<qint64>(bytes.size()));
    f.close();
    statusBar()->showMessage("Exported CMYK palette: " + path, 4000);
}

void MainWindow::applyImageAspectCrop(double ratioW, double ratioH) {
    auto* obj = findSelectedObject();
    if (!obj || obj->kind != document::ObjectKind::Image) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    if (ratioW <= 0.0 || ratioH <= 0.0) {
        obj->metadata["cropLeft"] = "0";
        obj->metadata["cropTop"] = "0";
        obj->metadata["cropRight"] = "0";
        obj->metadata["cropBottom"] = "0";
    } else {
        int iw = obj->imagePixelW;
        int ih = obj->imagePixelH;
        if (iw <= 0 || ih <= 0) {
            auto ait = doc_.assets.find(obj->assetPath);
            if (ait != doc_.assets.end() && !ait->second.empty()) {
                QImage probe;
                probe.loadFromData(reinterpret_cast<const uchar*>(ait->second.data()),
                                   static_cast<int>(ait->second.size()));
                iw = probe.width();
                ih = probe.height();
            }
        }
        if (iw <= 0 || ih <= 0) {
            iw = std::max(1, static_cast<int>(document::umToMm(obj->bounds.w) * 10));
            ih = std::max(1, static_cast<int>(document::umToMm(obj->bounds.h) * 10));
        }
        double curAspect = static_cast<double>(iw) / static_cast<double>(ih);
        double targetAspect = ratioW / ratioH;
        int cL = 0, cR = 0, cT = 0, cB = 0;
        if (curAspect > targetAspect) {
            double keepFrac = targetAspect / curAspect;
            int side = std::clamp(static_cast<int>(std::lround((1.0 - keepFrac) * 50.0)), 0, 45);
            cL = cR = side;
        } else if (curAspect < targetAspect) {
            double keepFrac = curAspect / targetAspect;
            int edge = std::clamp(static_cast<int>(std::lround((1.0 - keepFrac) * 50.0)), 0, 45);
            cT = cB = edge;
        }
        obj->metadata["cropLeft"] = std::to_string(cL);
        obj->metadata["cropTop"] = std::to_string(cT);
        obj->metadata["cropRight"] = std::to_string(cR);
        obj->metadata["cropBottom"] = std::to_string(cB);
    }
    doc_.invalidateApproval();
    pushDocMutation("Aspect Crop", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::resetImageAdjustments() {
    auto* obj = findSelectedObject();
    if (!obj || obj->kind != document::ObjectKind::Image) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["photoPreset"] = "original";
    obj->metadata["brightness"] = "0";
    obj->metadata["contrast"] = "0";
    obj->metadata["saturation"] = "0";
    obj->metadata["straightenDeg"] = "0";
    obj->metadata["grayscale"] = "0";
    obj->metadata["flipH"] = "0";
    obj->metadata["flipV"] = "0";
    doc_.invalidateApproval();
    pushDocMutation("Reset Photo Adjustments", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

} // namespace omega::ui
