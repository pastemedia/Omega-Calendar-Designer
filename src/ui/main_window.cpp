#include "ui/main_window.hpp"

#include "canvas/canvas_view.hpp"
#include "canvas/rulers.hpp"
#include "core/sha256.hpp"
#include "document/ocal_archive.hpp"
#include "document/template_factory.hpp"
#include "export/svg_exporter.hpp"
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
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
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
#include <QScrollArea>
#include <QShowEvent>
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
    return {
        "Noto Sans", "Noto Sans Meetei Mayek", "Noto Sans Bengali",
        "Noto Sans Devanagari", "DejaVu Sans", "Liberation Serif"
    };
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

    std::string dbErr;
    db_.open(":memory:", dbErr);

    doc_ = document::TemplateFactory::createDocument(
        "wall-monthly-a3-classic", "2027 Manipur Wall Calendar", 2027, 1, 12
    );
    calendar_ = calendar::CalendarService::generate({2027, 1, 12}, {});
    loadBundledManipur2027Datasets();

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
    typeMenu->addSeparator();
    typeMenu->addAction("Align Left", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), this, [this]() { setTextAlign("left"); });
    typeMenu->addAction("Align Center", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this, [this]() { setTextAlign("center"); });
    typeMenu->addAction("Align Right", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), this, [this]() { setTextAlign("right"); });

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

    // Index 1: Text / VariableText Selected
    {
        QHBoxLayout* l = nullptr;
        auto* p1 = makeCtxPage(l);
        ctxFont_ = new QComboBox(p1);
        ctxFont_->addItems(fontChoices());
        ctxFont_->setFixedWidth(135);
        ctxFont_->setToolTip("Font Family");
        connect(ctxFont_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (updatingProps_ || idx < 0) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->fontFamily = ctxFont_->currentText().toStdString();
            pushDocMutation("Change Font", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });

        auto* decBtn = new QToolButton(p1);
        decBtn->setObjectName("ctxToggle");
        decBtn->setText("A-");
        decBtn->setToolTip("Decrease Font Size (Ctrl+Shift+<)");
        connect(decBtn, &QToolButton::clicked, this, [this]() { stepFontSize(-2); });

        ctxFontSize_ = new QSpinBox(p1);
        ctxFontSize_->setRange(0, 144);
        ctxFontSize_->setSpecialValueText("Auto");
        ctxFontSize_->setSuffix(" pt");
        ctxFontSize_->setFixedWidth(74);
        ctxFontSize_->setKeyboardTracking(false);
        ctxFontSize_->setToolTip("Font Size in pt (0 = Auto-fit to box)");
        connect(ctxFontSize_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
            if (updatingProps_) return;
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->metadata["fontSizePt"] = std::to_string(val);
            pushDocMutation("Font Size", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });

        auto* incBtn = new QToolButton(p1);
        incBtn->setObjectName("ctxToggle");
        incBtn->setText("A+");
        incBtn->setToolTip("Increase Font Size (Ctrl+Shift+>)");
        connect(incBtn, &QToolButton::clicked, this, [this]() { stepFontSize(2); });

        ctxBold_ = new QToolButton(p1);
        ctxBold_->setObjectName("ctxToggle");
        ctxBold_->setIcon(makeIcon("bold", ic, 15));
        ctxBold_->setCheckable(true);
        ctxBold_->setToolTip("Bold (Ctrl+B)");
        connect(ctxBold_, &QToolButton::clicked, this, &MainWindow::toggleTextBold);

        ctxItalic_ = new QToolButton(p1);
        ctxItalic_->setObjectName("ctxToggle");
        ctxItalic_->setIcon(makeIcon("italic", ic, 15));
        ctxItalic_->setCheckable(true);
        ctxItalic_->setToolTip("Italic (Ctrl+I)");
        connect(ctxItalic_, &QToolButton::clicked, this, &MainWindow::toggleTextItalic);

        ctxAlignL_ = new QToolButton(p1);
        ctxAlignL_->setObjectName("ctxToggle");
        ctxAlignL_->setIcon(makeIcon("text_l", ic, 15));
        ctxAlignL_->setCheckable(true);
        ctxAlignL_->setToolTip("Align Left (Ctrl+Shift+L)");
        connect(ctxAlignL_, &QToolButton::clicked, this, [this]() { setTextAlign("left"); });

        ctxAlignC_ = new QToolButton(p1);
        ctxAlignC_->setObjectName("ctxToggle");
        ctxAlignC_->setIcon(makeIcon("text_c", ic, 15));
        ctxAlignC_->setCheckable(true);
        ctxAlignC_->setToolTip("Align Center (Ctrl+Shift+C)");
        connect(ctxAlignC_, &QToolButton::clicked, this, [this]() { setTextAlign("center"); });

        ctxAlignR_ = new QToolButton(p1);
        ctxAlignR_->setObjectName("ctxToggle");
        ctxAlignR_->setIcon(makeIcon("text_r", ic, 15));
        ctxAlignR_->setCheckable(true);
        ctxAlignR_->setToolTip("Align Right (Ctrl+Shift+R)");
        connect(ctxAlignR_, &QToolButton::clicked, this, [this]() { setTextAlign("right"); });

        ctxTextColor_ = new QPushButton(p1);
        ctxTextColor_->setObjectName("swatchChip");
        ctxTextColor_->setFixedSize(24, 22);
        ctxTextColor_->setToolTip("Text Color");
        connect(ctxTextColor_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);

        ctxOutline_ = new QToolButton(p1);
        ctxOutline_->setObjectName("ctxToggle");
        ctxOutline_->setText("Outline");
        ctxOutline_->setCheckable(true);
        ctxOutline_->setToolTip("Toggle white text outline");
        connect(ctxOutline_, &QToolButton::clicked, this, [this](bool v) {
            if (updatingProps_) return;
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
            pushDocMutation("Toggle Text Outline", before);
            refreshCanvas();
            syncPropertiesPanel(QString::fromStdString(obj->id));
        });

        ctxShadow_ = new QToolButton(p1);
        ctxShadow_->setObjectName("ctxToggle");
        ctxShadow_->setText("Shadow");
        ctxShadow_->setCheckable(true);
        ctxShadow_->setToolTip("Toggle drop shadow");
        connect(ctxShadow_, &QToolButton::clicked, this, [this](bool v) {
            if (updatingProps_) return;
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
        l->addWidget(ctxAlignL_);
        l->addWidget(ctxAlignC_);
        l->addWidget(ctxAlignR_);
        l->addWidget(ctxTextColor_);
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
        ctxCalColor_ = new QPushButton(p4);
        ctxCalColor_->setObjectName("swatchChip");
        ctxCalColor_->setFixedSize(26, 22);
        ctxCalColor_->setToolTip("Accent Color");
        connect(ctxCalColor_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);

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

        auto* holBtn = new QToolButton(p4);
        holBtn->setText("Holidays CSV");
        holBtn->setObjectName("ctxToggle");
        connect(holBtn, &QToolButton::clicked, this, [this]() { openDatasetManager(datasets::DatasetKind::Holiday); });
        auto* thBtn = new QToolButton(p4);
        thBtn->setText("Thaban CSV");
        thBtn->setObjectName("ctxToggle");
        connect(thBtn, &QToolButton::clicked, this, [this]() { openDatasetManager(datasets::DatasetKind::Thaban); });

        l->addWidget(new QLabel("Accent:", p4));
        l->addWidget(ctxCalColor_);
        l->addWidget(ctxCalHol_);
        l->addWidget(ctxCalThaban_);
        l->addWidget(ctxCalBiling_);
        l->addSpacing(6);
        l->addWidget(holBtn);
        l->addWidget(thBtn);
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
    auto* shBtn = new QPushButton("Keyboard Shortcuts (F1 / ?)", emptyPropsCard_);
    shBtn->setObjectName("secondaryBtn");
    connect(shBtn, &QPushButton::clicked, this, &MainWindow::openShortcutsDialog);
    epLay->addWidget(tplBtn);
    epLay->addWidget(shBtn);
    pLay->addWidget(emptyPropsCard_);

    // Shared applyProp helper for instant controls
    auto applyProp = [this]() {
        if (updatingProps_) return;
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
            obj->text = propText_->text().toStdString();
            obj->fontFamily = propFont_->currentText().toStdString();
            obj->metadata["fontSizePt"] = std::to_string(propFontSize_->value());
            obj->metadata["fontBold"] = propBold_->isChecked() ? "1" : "0";
            obj->metadata["fontItalic"] = propItalic_->isChecked() ? "1" : "0";
            obj->metadata["textAlign"] = propAlign_->currentData().toString().toStdString();
            obj->metadata["letterSpacing"] = std::to_string(propTracking_->value());
            if (propTextOutline_->isChecked()) {
                if (obj->metadata["textStrokeColor"].empty()) obj->metadata["textStrokeColor"] = "#FFFFFF";
                if (parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.0) <= 0.05) obj->metadata["textStrokeWidthMm"] = "0.7";
            } else {
                obj->metadata.erase("textStrokeColor");
                obj->metadata.erase("textStrokeWidthMm");
            }
            if (propTextShadow_->isChecked()) {
                if (obj->metadata["textShadowColor"].empty()) obj->metadata["textShadowColor"] = "#0F172A";
                if (parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.0) <= 0.05) obj->metadata["textShadowOffsetMm"] = "0.8";
            } else {
                obj->metadata.erase("textShadowColor");
                obj->metadata.erase("textShadowOffsetMm");
            }
        } else if (obj->kind == document::ObjectKind::Rect) {
            obj->metadata["shapeVariant"] = propShapeVariant_->currentData().toString().toStdString();
            obj->metadata["cornerRadiusMm"] = std::to_string(propCornerRadius_->value());
        } else if (obj->kind == document::ObjectKind::Image) {
            obj->metadata["clipShape"] = propClipShape_->currentData().toString().toStdString();
            obj->metadata["gradientMask"] = imgGradMode_->currentData().toString().toStdString();
            obj->metadata["cropLeft"] = std::to_string(imgCropL_->value());
            obj->metadata["cropTop"] = std::to_string(imgCropT_->value());
            obj->metadata["cropRight"] = std::to_string(imgCropR_->value());
            obj->metadata["cropBottom"] = std::to_string(imgCropB_->value());
            obj->metadata["grayscale"] = imgGray_->isChecked() ? "1" : "0";
        }
        pushDocMutation("Edit Properties", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    };

    // Card 1: Text & Typography
    textPropsCard_ = new QGroupBox("TYPOGRAPHY", propsBody);
    auto* tForm = new QFormLayout(textPropsCard_);
    tForm->setContentsMargins(6, 8, 6, 6);
    tForm->setSpacing(5);
    propText_ = new QLineEdit(textPropsCard_);
    propText_->setPlaceholderText("Enter text...");
    propFont_ = new QComboBox(textPropsCard_);
    propFont_->addItems(fontChoices());

    auto* szRow = new QHBoxLayout();
    szRow->setSpacing(3);
    auto* tDec = new QToolButton(textPropsCard_);
    tDec->setObjectName("ctxToggle"); tDec->setText("A-");
    connect(tDec, &QToolButton::clicked, this, [this]() { stepFontSize(-2); });
    propFontSize_ = new QSpinBox(textPropsCard_);
    propFontSize_->setRange(0, 144);
    propFontSize_->setSpecialValueText("Auto");
    propFontSize_->setSuffix(" pt");
    propFontSize_->setKeyboardTracking(false);
    auto* tInc = new QToolButton(textPropsCard_);
    tInc->setObjectName("ctxToggle"); tInc->setText("A+");
    connect(tInc, &QToolButton::clicked, this, [this]() { stepFontSize(2); });
    szRow->addWidget(tDec);
    szRow->addWidget(propFontSize_, 1);
    szRow->addWidget(tInc);

    propBold_ = new QCheckBox("Bold", textPropsCard_);
    propItalic_ = new QCheckBox("Italic", textPropsCard_);
    auto* biRow = new QHBoxLayout();
    biRow->addWidget(propBold_); biRow->addWidget(propItalic_);

    propAlign_ = new QComboBox(textPropsCard_);
    propAlign_->addItem("Left", "left");
    propAlign_->addItem("Center", "center");
    propAlign_->addItem("Right", "right");
    propTracking_ = new QSpinBox(textPropsCard_);
    propTracking_->setRange(-10, 40);
    propTracking_->setSuffix("%");
    propTracking_->setKeyboardTracking(false);
    auto* atRow = new QHBoxLayout();
    atRow->addWidget(propAlign_, 1); atRow->addWidget(propTracking_);

    propTextOutline_ = new QCheckBox("White Outline", textPropsCard_);
    propTextShadow_ = new QCheckBox("Drop Shadow", textPropsCard_);
    auto* fxRow = new QHBoxLayout();
    fxRow->addWidget(propTextOutline_); fxRow->addWidget(propTextShadow_);

    propTextColorBtn_ = new QPushButton("Color…", textPropsCard_);
    propTextColorBtn_->setObjectName("secondaryBtn");
    connect(propTextColorBtn_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);

    tForm->addRow("Text:", propText_);
    tForm->addRow("Font:", propFont_);
    tForm->addRow("Size:", szRow);
    tForm->addRow("Style:", biRow);
    tForm->addRow("Align:", atRow);
    tForm->addRow("Effects:", fxRow);
    tForm->addRow("Color:", propTextColorBtn_);
    tForm->addRow("", makeSwatchGrid(textPropsCard_));
    pLay->addWidget(textPropsCard_);

    // Card 2: Image
    imagePropsCard_ = new QGroupBox("IMAGE & MASK", propsBody);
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

    imgGray_ = new QCheckBox("Black && White (Grayscale)", imagePropsCard_);

    imgCropL_ = new QSpinBox(imagePropsCard_); imgCropL_->setRange(0, 45); imgCropL_->setKeyboardTracking(false); imgCropL_->setToolTip("Crop Left %");
    imgCropT_ = new QSpinBox(imagePropsCard_); imgCropT_->setRange(0, 45); imgCropT_->setKeyboardTracking(false); imgCropT_->setToolTip("Crop Top %");
    imgCropR_ = new QSpinBox(imagePropsCard_); imgCropR_->setRange(0, 45); imgCropR_->setKeyboardTracking(false); imgCropR_->setToolTip("Crop Right %");
    imgCropB_ = new QSpinBox(imagePropsCard_); imgCropB_->setRange(0, 45); imgCropB_->setKeyboardTracking(false); imgCropB_->setToolTip("Crop Bottom %");
    auto* cropRow = new QHBoxLayout();
    cropRow->setSpacing(3);
    cropRow->addWidget(imgCropL_); cropRow->addWidget(imgCropT_);
    cropRow->addWidget(imgCropR_); cropRow->addWidget(imgCropB_);

    iForm->addRow("Mask:", propClipShape_);
    iForm->addRow("Fade:", imgGradMode_);
    iForm->addRow("Strength:", gsRow);
    iForm->addRow("Bright:", brRow);
    iForm->addRow("Contrast:", ctRow);
    iForm->addRow("", imgGray_);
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

    // Card 4: Calendar / Legend Object
    calObjPropsCard_ = new QGroupBox("CALENDAR / LEGEND", propsBody);
    auto* coLay = new QVBoxLayout(calObjPropsCard_);
    coLay->setContentsMargins(6, 8, 6, 6);
    coLay->setSpacing(5);
    propCalColorBtn_ = new QPushButton("Accent Color…", calObjPropsCard_);
    propCalColorBtn_->setObjectName("secondaryBtn");
    connect(propCalColorBtn_, &QPushButton::clicked, this, &MainWindow::pickColorForSelected);
    auto* openCalTab = new QPushButton("Open Calendar Settings →", calObjPropsCard_);
    openCalTab->setObjectName("secondaryBtn");
    connect(openCalTab, &QPushButton::clicked, this, [this]() { if (rightTabs_) rightTabs_->setCurrentIndex(1); });
    coLay->addWidget(propCalColorBtn_);
    coLay->addLayout(makeSwatchGrid(calObjPropsCard_));
    coLay->addWidget(openCalTab);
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

    // Connect all live property controls
    connect(propX_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propY_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propW_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propH_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propRotation_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propLock_, &QCheckBox::toggled, this, applyProp);
    connect(propText_, &QLineEdit::editingFinished, this, applyProp);
    connect(propFont_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propFontSize_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(propBold_, &QCheckBox::toggled, this, applyProp);
    connect(propItalic_, &QCheckBox::toggled, this, applyProp);
    connect(propAlign_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propTracking_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(propTextOutline_, &QCheckBox::toggled, this, applyProp);
    connect(propTextShadow_, &QCheckBox::toggled, this, applyProp);
    connect(propShapeVariant_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propCornerRadius_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, applyProp);
    connect(propClipShape_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(imgGradMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(imgCropL_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgCropT_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgCropR_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgCropB_, QOverload<int>::of(&QSpinBox::valueChanged), this, applyProp);
    connect(imgGray_, &QCheckBox::toggled, this, applyProp);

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
    auto* regenBtn = new QPushButton("Regenerate Calendar Dates", calWidget);
    connect(regenBtn, &QPushButton::clicked, this, &MainWindow::regenerateCalendarFromInspector);

    // Display options update canvas LIVE
    connect(calShowHol_, &QCheckBox::toggled, this, [this](bool v) { showHolidays_ = v; refreshCanvas(); });
    connect(calShowThaban_, &QCheckBox::toggled, this, [this](bool v) { showThaban_ = v; refreshCanvas(); });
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
    cForm->addRow("", regenBtn);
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

    auto* gdBox = new QGroupBox("GUIDES & GRID", insBody);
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

void MainWindow::applyFillColorToSelected(const document::Color& c) {
    auto* obj = findSelectedObject();
    if (!obj) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->fill = c;
    doc_.invalidateApproval();
    pushDocMutation("Change Color", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::pickColorForSelected() {
    auto* obj = findSelectedObject();
    if (!obj) return;
    QColor cur(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(obj->fill)));
    QColor chosen = QColorDialog::getColor(cur, this, "Choose Color");
    if (!chosen.isValid()) return;
    document::Color nc{document::ColorSpace::RGB, 0, 0, 0, 0, "",
                       static_cast<uint8_t>(chosen.red()),
                       static_cast<uint8_t>(chosen.green()),
                       static_cast<uint8_t>(chosen.blue()), 1.0};
    applyFillColorToSelected(nc);
}

void MainWindow::syncContextBar(const document::DocObject* obj, int selCount) {
    if (!ctxOptionsStack_) return;
    if (!obj || selCount == 0) {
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
            int fi = ctxFont_->findText(QString::fromStdString(obj->fontFamily));
            ctxFont_->setCurrentIndex(fi >= 0 ? fi : 0);
            ctxFontSize_->setValue(parseMetaIntSafe(*obj, "fontSizePt", 0));
            ctxBold_->setChecked(parseMetaIntSafe(*obj, "fontBold", 0) != 0);
            ctxItalic_->setChecked(parseMetaIntSafe(*obj, "fontItalic", 0) != 0);
            std::string al = parseMetaStrSafe(*obj, "textAlign", "left");
            ctxAlignL_->setChecked(al == "left");
            ctxAlignC_->setChecked(al == "center");
            ctxAlignR_->setChecked(al == "right");
            syncSwatchButton(ctxTextColor_, obj->fill);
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
        propText_->setText(QString::fromStdString(obj->text));
        int fi = propFont_->findText(QString::fromStdString(obj->fontFamily));
        propFont_->setCurrentIndex(fi >= 0 ? fi : 0);
        propFontSize_->setValue(parseMetaIntSafe(*obj, "fontSizePt", 0));
        propBold_->setChecked(parseMetaIntSafe(*obj, "fontBold", 0) != 0);
        propItalic_->setChecked(parseMetaIntSafe(*obj, "fontItalic", 0) != 0);
        int ai = propAlign_->findData(QString::fromStdString(parseMetaStrSafe(*obj, "textAlign", "left")));
        propAlign_->setCurrentIndex(ai >= 0 ? ai : 0);
        propTracking_->setValue(parseMetaIntSafe(*obj, "letterSpacing", 0));
        propTextOutline_->setChecked(parseMetaDoubleSafe(*obj, "textStrokeWidthMm", 0.0) > 0.05);
        propTextShadow_->setChecked(parseMetaDoubleSafe(*obj, "textShadowOffsetMm", 0.0) > 0.05);
        syncSwatchButton(propTextColorBtn_, obj->fill);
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
        syncSwatchButton(propCalColorBtn_, obj->fill);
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
    opts.bilingualWeekdays = bilingualWeekdays_;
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
    undoStack_.setUndoLimit(100);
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
        o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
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
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    int curPt = parseMetaIntSafe(*obj, "fontSizePt", 0);
    if (curPt <= 0) {
        // Estimate current auto-fit size in pt so first +/- feels completely natural
        double hMm = document::umToMm(obj->bounds.h);
        curPt = std::clamp(static_cast<int>(std::round(hMm * 0.56 * (72.0 / 25.4))), 8, 120);
    }
    int nextPt = std::clamp(curPt + deltaPt, 6, 144);
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["fontSizePt"] = std::to_string(nextPt);
    doc_.invalidateApproval();
    pushDocMutation("Font Size", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextBold() {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    bool b = (parseMetaIntSafe(*obj, "fontBold", 0) != 0);
    obj->metadata["fontBold"] = b ? "0" : "1";
    doc_.invalidateApproval();
    pushDocMutation("Toggle Bold", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::toggleTextItalic() {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    bool it = (parseMetaIntSafe(*obj, "fontItalic", 0) != 0);
    obj->metadata["fontItalic"] = it ? "0" : "1";
    doc_.invalidateApproval();
    pushDocMutation("Toggle Italic", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
}

void MainWindow::setTextAlign(const QString& align) {
    auto* obj = findSelectedObject();
    if (!obj || (obj->kind != document::ObjectKind::Text && obj->kind != document::ObjectKind::VariableText)) return;
    auto before = DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["textAlign"] = align.toStdString();
    doc_.invalidateApproval();
    pushDocMutation("Text Alignment", before);
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(obj->id));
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
        bool editingText = isTextEditingWidget(fw) || (scene_ && scene_->focusItem() != nullptr);

        // Allow Tab to toggle full-canvas mode when not editing text
        if (!editingText && ke->key() == Qt::Key_Tab && ke->modifiers() == Qt::NoModifier) {
            togglePanels();
            return true;
        }
        if (editingText) return QMainWindow::eventFilter(watched, event);

        bool ctrl = (ke->modifiers() & Qt::ControlModifier) != 0;
        bool shift = (ke->modifiers() & Qt::ShiftModifier) != 0;
        bool alt = (ke->modifiers() & Qt::AltModifier) != 0;

        if (ctrl && !alt) {
            if (ke->key() == Qt::Key_Z && !shift) { undoStack_.undo(); return true; }
            if ((ke->key() == Qt::Key_Z && shift) || (ke->key() == Qt::Key_Y && !shift)) { undoStack_.redo(); return true; }
            if (ke->key() == Qt::Key_C && !shift) { copySelected(); return true; }
            if (ke->key() == Qt::Key_X && !shift) { cutSelected(); return true; }
            if (ke->key() == Qt::Key_V && !shift) { pasteClipboard(); return true; }
            if (ke->key() == Qt::Key_A && !shift) { if (scene_) scene_->selectAllObjects(); return true; }
            if (ke->key() == Qt::Key_D && !shift) { duplicateSelectedObject(); return true; }
            if (ke->key() == Qt::Key_B && !shift) { toggleTextBold(); return true; }
            if (ke->key() == Qt::Key_I && !shift) { toggleTextItalic(); return true; }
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
    statusBar()->showMessage(
        QString("%1  •  Page %2/%3 (%4)  •  %5 × %6 mm  •  Zoom %7%  •  V Select  T Text  C Crop  Tab Panels  ? Shortcuts")
            .arg(QString::fromStdString(doc_.title))
            .arg(currentPageIndex_ + 1)
            .arg(doc_.pages.size())
            .arg(QString::fromStdString(p.name))
            .arg(document::umToMm(p.boxes.trimBox.w), 0, 'f', 0)
            .arg(document::umToMm(p.boxes.trimBox.h), 0, 'f', 0)
            .arg(zoomPct)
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

} // namespace omega::ui
