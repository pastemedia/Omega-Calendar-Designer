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

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsView>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

namespace omega::ui {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Omega Calendar Studio — Wall & Desk Calendar Designer");
    setStyleSheet(darkThemeQss());

    std::string dbErr;
    db_.open(":memory:", dbErr);

    // Initialize with rich Wall Monthly A3 Classic 2027 template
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
    auto* cview = new canvas::CanvasView(scene_, this);
    view_ = cview;
    view_->setDragMode(QGraphicsView::RubberBandDrag);

    // Mount live mm rulers around CanvasView
    auto* centerWrap = new QWidget(this);
    auto* grid = new QGridLayout(centerWrap);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(0);
    auto* corner = new QLabel("mm", centerWrap);
    corner->setAlignment(Qt::AlignCenter);
    corner->setFixedSize(24, 22);
    corner->setStyleSheet("background-color: #151820; color: #64748b; font-size: 9px; border-right: 1px solid #2c3240; border-bottom: 1px solid #2c3240;");
    hRuler_ = new canvas::RulerWidget(canvas::RulerWidget::Orientation::Horizontal, view_, centerWrap);
    vRuler_ = new canvas::RulerWidget(canvas::RulerWidget::Orientation::Vertical, view_, centerWrap);
    grid->addWidget(corner, 0, 0);
    grid->addWidget(hRuler_, 0, 1);
    grid->addWidget(vRuler_, 1, 0);
    grid->addWidget(view_, 1, 1);
    setCentralWidget(centerWrap);

    connect(cview, &canvas::CanvasView::viewportTransformed, this, [this]() {
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
        if (scene_) scene_->refreshOverlayForViewport();
    });
    connect(cview, &canvas::CanvasView::imageFileDropped, this, [this](const QString& path, int64_t x, int64_t y) {
        insertImagePath(path, x, y, document::mmToUm(100), document::mmToUm(75));
    });
    connect(cview, &canvas::CanvasView::imageFileDroppedOnObject, this,
            [this](const QString& objectId, const QString& path) {
                replaceImageSlotFromPath(objectId, path);
            });
    connect(cview, &canvas::CanvasView::nudgeRequested, this, [this](int dxMm, int dyMm) {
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
        updateStatusBar();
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
                ->setIcon(QIcon(renderPageThumbnail(doc_, currentPageIndex_, 78, 62)));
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
                if (currentPageIndex_ < doc_.pages.size()) {
                    for (const auto& o : doc_.pages[currentPageIndex_].objects) {
                        if (QString::fromStdString(o.id) == id && o.kind == document::ObjectKind::Image) {
                            isImage = true;
                            break;
                        }
                    }
                }
                if (isImage) {
                    menu.addAction("Replace Image…", this, [this, id]() { replaceImageById(id); });
                    menu.addSeparator();
                }
                menu.addAction("Duplicate (Ctrl+D)", this, &MainWindow::duplicateSelectedObject);
                menu.addAction("Bring to Front", this, [this, id]() {
                    if (currentPageIndex_ >= doc_.pages.size()) return;
                    auto before = DocumentLayoutSnapshot::capture(doc_);
                    int maxZ = 0;
                    for (const auto& o : doc_.pages[currentPageIndex_].objects) maxZ = std::max(maxZ, o.zOrder);
                    for (auto& o : doc_.pages[currentPageIndex_].objects) {
                        if (QString::fromStdString(o.id) == id) { o.zOrder = maxZ + 1; break; }
                    }
                    pushDocMutation("Bring to Front", before);
                    refreshCanvas();
                });
                menu.addAction("Send to Back", this, [this, id]() {
                    if (currentPageIndex_ >= doc_.pages.size()) return;
                    auto before = DocumentLayoutSnapshot::capture(doc_);
                    int minZ = 0;
                    for (const auto& o : doc_.pages[currentPageIndex_].objects) minZ = std::min(minZ, o.zOrder);
                    for (auto& o : doc_.pages[currentPageIndex_].objects) {
                        if (QString::fromStdString(o.id) == id) { o.zOrder = minZ - 1; break; }
                    }
                    pushDocMutation("Send to Back", before);
                    refreshCanvas();
                });
                menu.addSeparator();
                menu.addAction("Lock / Unlock", this, [this, id]() {
                    if (currentPageIndex_ >= doc_.pages.size()) return;
                    auto before = DocumentLayoutSnapshot::capture(doc_);
                    for (auto& o : doc_.pages[currentPageIndex_].objects) {
                        if (QString::fromStdString(o.id) == id) { o.locked = !o.locked; break; }
                    }
                    pushDocMutation("Toggle Lock", before);
                    refreshCanvas();
                });
                menu.addAction("Change Fill Color…", this, [this]() {
                    auto* obj = findSelectedObject();
                    if (!obj) return;
                    QColor chosen = QColorDialog::getColor(
                        QColor(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(obj->fill))),
                        this, "Select Fill Color");
                    if (!chosen.isValid()) return;
                    auto before = DocumentLayoutSnapshot::capture(doc_);
                    obj->fill.space = document::ColorSpace::RGB;
                    obj->fill.r = static_cast<uint8_t>(chosen.red());
                    obj->fill.g = static_cast<uint8_t>(chosen.green());
                    obj->fill.b = static_cast<uint8_t>(chosen.blue());
                    pushDocMutation("Change Fill Color", before);
                    refreshCanvas();
                });
                menu.addSeparator();
                menu.addAction("Delete", this, &MainWindow::deleteSelectedObject);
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
    setupToolbar();
    setupDocks();
    refreshPagesList();
    refreshCanvas();
    view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
    updateStatusBar();
}

void MainWindow::setupMenus() {
    auto* fileMenu = menuBar()->addMenu("&File");
    fileMenu->addAction("New Calendar Project...", QKeySequence::New, this, &MainWindow::openNewProjectDialog);
    fileMenu->addAction("Open .ocal Project...", QKeySequence::Open, this, [this]() { loadOcal(); });
    fileMenu->addAction("Save .ocal", QKeySequence::Save, this, [this]() { saveOcal(currentFilePath_); });
    fileMenu->addAction("Save .ocal As...", QKeySequence::SaveAs, this, [this]() { saveOcal(""); });
    fileMenu->addSeparator();
    fileMenu->addAction("Print Proof & Preview...", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), this, &MainWindow::openPrintProofDialog);
    fileMenu->addAction("Print Studio / Export PDF...", QKeySequence(Qt::CTRL | Qt::Key_P), this, &MainWindow::openPrintStudio);
    fileMenu->addSeparator();
    fileMenu->addAction("Exit", QKeySequence::Quit, this, &QWidget::close);

    auto* editMenu = menuBar()->addMenu("&Edit");
    auto* undoAct = undoStack_.createUndoAction(this, "&Undo");
    undoAct->setShortcut(QKeySequence::Undo);
    auto* redoAct = undoStack_.createRedoAction(this, "&Redo");
    redoAct->setShortcut(QKeySequence::Redo);
    editMenu->addAction(undoAct);
    editMenu->addAction(redoAct);
    editMenu->addSeparator();
    editMenu->addAction("Delete Selected Object", QKeySequence::Delete, this, &MainWindow::deleteSelectedObject);

    auto* insertMenu = menuBar()->addMenu("&Insert");
    insertMenu->addAction("Rectangle", this, [this]() {
        insertObject(document::ObjectKind::Rect, document::mmToUm(20), document::mmToUm(30), document::mmToUm(80), document::mmToUm(40));
    });
    insertMenu->addAction("Ellipse", this, [this]() {
        insertObject(document::ObjectKind::Ellipse, document::mmToUm(30), document::mmToUm(30), document::mmToUm(50), document::mmToUm(50));
    });
    insertMenu->addAction("Text Box", this, [this]() {
        insertObject(document::ObjectKind::Text, document::mmToUm(20), document::mmToUm(20), document::mmToUm(90), document::mmToUm(14));
    });
    insertMenu->addAction("Image...", this, [this]() {
        insertImageFromDisk(document::mmToUm(20), document::mmToUm(40), document::mmToUm(120), document::mmToUm(80));
    });
    insertMenu->addAction("Holiday Legend", this, [this]() {
        insertObject(document::ObjectKind::Legend, document::mmToUm(10), document::mmToUm(320), document::mmToUm(120), document::mmToUm(40));
    });

    auto* dataMenu = menuBar()->addMenu("&Data");
    dataMenu->addAction("Holiday CSV Manager...", this, [this]() { openDatasetManager(datasets::DatasetKind::Holiday); });
    dataMenu->addAction("Manipuri Thaban CSV Manager...", this, [this]() { openDatasetManager(datasets::DatasetKind::Thaban); });
    dataMenu->addAction("Language & Numerals Manager...", this, &MainWindow::openLanguageDialog);
    dataMenu->addAction("Bulk Client Branding...", this, &MainWindow::openBatchDialog);

    auto* viewMenu = menuBar()->addMenu("&View");
    viewMenu->addAction("Zoom In", QKeySequence::ZoomIn, this, [this]() { view_->scale(1.2, 1.2); });
    viewMenu->addAction("Zoom Out", QKeySequence::ZoomOut, this, [this]() { view_->scale(1.0 / 1.2, 1.0 / 1.2); });
    viewMenu->addAction("Fit Page", this, &MainWindow::fitPage);
    viewMenu->addSeparator();
    auto* bleedAct = viewMenu->addAction("Show Bleed Box"); bleedAct->setCheckable(true); bleedAct->setChecked(true);
    connect(bleedAct, &QAction::toggled, this, [this](bool v) { showBleed_ = v; refreshCanvas(); });
    auto* safeAct = viewMenu->addAction("Show Safe Zone"); safeAct->setCheckable(true); safeAct->setChecked(true);
    connect(safeAct, &QAction::toggled, this, [this](bool v) { showSafe_ = v; refreshCanvas(); });
    auto* gridAct = viewMenu->addAction("Show 10mm Snap Grid"); gridAct->setCheckable(true); gridAct->setChecked(false);
    connect(gridAct, &QAction::toggled, this, [this](bool v) { showGrid_ = v; refreshCanvas(); });
    viewMenu->addSeparator();
    viewMenu->addAction("Toggle Dark / Light Theme", this, &MainWindow::toggleDarkTheme);

    auto* prodMenu = menuBar()->addMenu("&Production");
    prodMenu->addAction("Print Proof & Preview...", this, &MainWindow::openPrintProofDialog);
    prodMenu->addAction("Print Studio & Prepress...", this, &MainWindow::openPrintStudio);
    prodMenu->addAction("Quick Preflight Audit", this, [this]() {
        auto rep = preflight::PreflightService::check(doc_, calendar_);
        QMessageBox::information(this, "Preflight Audit",
            QString("Blocking errors: %1\nWarnings: %2").arg(rep.errorCount()).arg(rep.warningCount()));
    });
}

void MainWindow::setupToolbar() {
    QColor ic = darkTheme_ ? QColor("#e2e8f0") : QColor("#1e293b");
    auto* tools = addToolBar("Tools");
    tools->setMovable(false);
    tools->setOrientation(Qt::Vertical);
    tools->setIconSize(QSize(22, 22));
    tools->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    addToolBar(Qt::LeftToolBarArea, tools);

    auto* grp = new QActionGroup(this);
    grp->setExclusive(true);

    auto addTool = [&](const char* iconName, const char* label, const char* tip, canvas::CanvasTool tool, bool checked = false) {
        auto* a = tools->addAction(makeIcon(iconName, ic, 22), label);
        a->setToolTip(tip);
        a->setCheckable(true);
        a->setChecked(checked);
        grp->addAction(a);
        toolActions_.insert(static_cast<int>(tool), a);
        connect(a, &QAction::triggered, this, [this, tool]() {
            selectTool(tool);
        });
    };

    addTool("select",  "Select",  "Select, move, marquee multi-select, resize/rotate (V)", canvas::CanvasTool::Select, true);
    addTool("rect",    "Rect",    "Drag to draw a rectangle (R)", canvas::CanvasTool::Rect);
    addTool("ellipse", "Ellipse", "Drag to draw an ellipse / badge (E)", canvas::CanvasTool::Ellipse);
    addTool("text",    "Text",    "Drag to create a text box — double-click to edit (T)", canvas::CanvasTool::Text);
    addTool("image",   "Image",   "Drag to place an image — double-click to crop/pan (I)", canvas::CanvasTool::Image);
    addTool("grid",    "Grid",    "Drag to insert a semantic Calendar Grid (G)", canvas::CanvasTool::CalendarGrid);
    addTool("hand",    "Hand",    "Pan canvas — or Space+drag / middle-click (H)", canvas::CanvasTool::Hand);

    // Top quick-action bar
    auto* topBar = addToolBar("Quick Actions");
    topBar->setMovable(false);
    topBar->setIconSize(QSize(18, 18));
    topBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    auto addTop = [&](const char* iconName, const char* text, const char* tip, auto slot) {
        auto* a = topBar->addAction(makeIcon(iconName, ic, 18), text, this, slot);
        a->setToolTip(tip);
        return a;
    };
    auto addTopIcon = [&](const char* iconName, const char* tip, auto slot) {
        auto* a = topBar->addAction(makeIcon(iconName, ic, 18), "", this, slot);
        a->setToolTip(tip);
        return a;
    };

    addTop("new",      "New",      "New calendar project (Ctrl+N)", &MainWindow::openNewProjectDialog);
    addTop("open",     "Open",     "Open .ocal project", [this]() { loadOcal(); });
    addTop("save",     "Save",     "Save .ocal project", [this]() { saveOcal(currentFilePath_); });
    topBar->addSeparator();
    addTop("holidays", "Holidays", "Import Holidays CSV", [this]() { openDatasetManager(datasets::DatasetKind::Holiday); });
    addTop("thaban",   "Thaban",   "Import Manipuri Thaban Lunar CSV", [this]() { openDatasetManager(datasets::DatasetKind::Thaban); });
    addTop("batch",    "Batch",    "Bulk Client Branding PDF export", &MainWindow::openBatchDialog);
    topBar->addSeparator();
    addTop("proof",    "Proof",    "Live Print Proof & 2-Up Spread Preview (Ctrl+Shift+P)", &MainWindow::openPrintProofDialog);
    addTop("print",    "Print Studio", "Preflight, CMYK Prepress PDF & Imposition (Ctrl+P)", &MainWindow::openPrintStudio);
    topBar->addSeparator();
    addTopIcon("zoom_out", "Zoom Out", [this]() { view_->scale(1.0 / 1.2, 1.0 / 1.2); if (hRuler_) hRuler_->update(); if (vRuler_) vRuler_->update(); updateStatusBar(); });
    addTopIcon("fit",      "Fit Page", [this]() { fitPage(); updateStatusBar(); });
    addTopIcon("zoom_in",  "Zoom In",  [this]() { view_->scale(1.2, 1.2); if (hRuler_) hRuler_->update(); if (vRuler_) vRuler_->update(); updateStatusBar(); });
    topBar->addSeparator();
    addTopIcon("align_l",  "Align Left",            [this]() { alignSelected(0); });
    addTopIcon("center_h", "Center Horizontally",   [this]() { alignSelected(1); });
    addTopIcon("align_r",  "Align Right",           [this]() { alignSelected(2); });
    addTopIcon("align_t",  "Align Top",             [this]() { alignSelected(3); });
    addTopIcon("center_v", "Center Vertically",     [this]() { alignSelected(4); });
    addTopIcon("align_b",  "Align Bottom",          [this]() { alignSelected(5); });
    addTopIcon("dist_h",   "Distribute Horizontally (3+ selected)", [this]() { distributeSelected(true); });
    addTopIcon("dist_v",   "Distribute Vertically (3+ selected)",   [this]() { distributeSelected(false); });
    topBar->addSeparator();
    addTopIcon("front",    "Bring to Front", [this]() { reorderSelected(true); });
    addTopIcon("back",     "Send to Back",   [this]() { reorderSelected(false); });
}

void MainWindow::setupDocks() {
    // Right tabbed dock: Properties / Layers / Calendar / Swatches
    auto* rightDock = new QDockWidget("Inspector", this);
    rightDock->setMinimumWidth(400);
    auto* tabs = new QTabWidget(rightDock);
    tabs->setUsesScrollButtons(false);

    // Tab 1: Properties
    auto* propsWidget = new QWidget(tabs);
    propsWidget->setObjectName("dockBody");
    auto* pForm = new QFormLayout(propsWidget);
    selLabel_ = new QLabel("Nothing selected", propsWidget);
    propX_ = new QDoubleSpinBox(propsWidget); propX_->setRange(-500, 2000); propX_->setSuffix(" mm");
    propY_ = new QDoubleSpinBox(propsWidget); propY_->setRange(-500, 2000); propY_->setSuffix(" mm");
    propW_ = new QDoubleSpinBox(propsWidget); propW_->setRange(1, 2000); propW_->setSuffix(" mm");
    propH_ = new QDoubleSpinBox(propsWidget); propH_->setRange(1, 2000); propH_->setSuffix(" mm");
    propText_ = new QLineEdit(propsWidget);
    propOpacity_ = new QDoubleSpinBox(propsWidget); propOpacity_->setRange(0.05, 1.0); propOpacity_->setSingleStep(0.05); propOpacity_->setValue(1.0);
    propLock_ = new QCheckBox("Lock object", propsWidget);

    auto* fillBtn = new QPushButton("Change Fill Color…", propsWidget);
    fillBtn->setObjectName("secondaryBtn");
    connect(fillBtn, &QPushButton::clicked, this, [this]() {
        auto* obj = findSelectedObject();
        if (!obj) return;
        QColor chosen = QColorDialog::getColor(
            QColor(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(obj->fill))),
            this, "Select Fill Color");
        if (!chosen.isValid()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->fill.space = document::ColorSpace::RGB;
        obj->fill.r = static_cast<uint8_t>(chosen.red());
        obj->fill.g = static_cast<uint8_t>(chosen.green());
        obj->fill.b = static_cast<uint8_t>(chosen.blue());
        pushDocMutation("Change Fill Color", before);
        refreshCanvas();
    });

    auto* delBtn = new QPushButton("Delete Selected", propsWidget);
    delBtn->setObjectName("dangerBtn");
    connect(delBtn, &QPushButton::clicked, this, &MainWindow::deleteSelectedObject);

    pForm->addRow("Selected:", selLabel_);
    pForm->addRow("X:", propX_);
    pForm->addRow("Y:", propY_);
    pForm->addRow("Width:", propW_);
    pForm->addRow("Height:", propH_);
    pForm->addRow("Text:", propText_);
    propFont_ = new QComboBox(propsWidget);
    propFont_->addItems({
        "Noto Sans", "Noto Sans Meetei Mayek", "Noto Sans Bengali",
        "Noto Sans Devanagari", "DejaVu Sans", "Liberation Serif"
    });
    propBold_ = new QCheckBox("Bold", propsWidget);
    propItalic_ = new QCheckBox("Italic", propsWidget);
    auto* biRow = new QHBoxLayout();
    biRow->addWidget(propBold_); biRow->addWidget(propItalic_);
    propAlign_ = new QComboBox(propsWidget);
    propAlign_->addItem("Left", "left");
    propAlign_->addItem("Center", "center");
    propAlign_->addItem("Right", "right");
    propTracking_ = new QSpinBox(propsWidget);
    propTracking_->setRange(-10, 40);
    propTracking_->setSuffix("%");
    propFontSize_ = new QSpinBox(propsWidget);
    propFontSize_->setRange(0, 144);
    propFontSize_->setSpecialValueText("Auto");
    propFontSize_->setSuffix(" pt");
    propRotation_ = new QDoubleSpinBox(propsWidget);
    propRotation_->setRange(-180.0, 180.0);
    propRotation_->setSingleStep(5.0);
    propRotation_->setDecimals(1);
    propRotation_->setSuffix("°");
    auto* atRow = new QHBoxLayout();
    atRow->addWidget(propAlign_, 1); atRow->addWidget(propTracking_);
    auto* srRow = new QHBoxLayout();
    srRow->addWidget(propFontSize_, 1); srRow->addWidget(propRotation_, 1);
    propTextOutline_ = new QCheckBox("White Outline", propsWidget);
    propTextShadow_ = new QCheckBox("Drop Shadow", propsWidget);
    auto* fxRow = new QHBoxLayout();
    fxRow->addWidget(propTextOutline_); fxRow->addWidget(propTextShadow_);
    propShapeVariant_ = new QComboBox(propsWidget);
    propShapeVariant_->addItem("Rectangle (Default)", "");
    propShapeVariant_->addItem("Wave Bottom", "wave-bottom");
    propShapeVariant_->addItem("Wave Top", "wave-top");
    propShapeVariant_->addItem("Ribbon Left", "ribbon-left");
    propShapeVariant_->addItem("Ribbon Right", "ribbon-right");
    propShapeVariant_->addItem("Diagonal Top-Left", "diagonal-tl");
    propShapeVariant_->addItem("Diagonal Bottom-Right", "diagonal-br");
    pForm->addRow("Font:", propFont_);
    pForm->addRow("Size / Rotate:", srRow);
    pForm->addRow("Style:", biRow);
    pForm->addRow("Align / Track:", atRow);
    pForm->addRow("Text Effects:", fxRow);
    pForm->addRow("Shape Style:", propShapeVariant_);
    pForm->addRow("Opacity:", propOpacity_);
    pForm->addRow("", propLock_);
    pForm->addRow("", fillBtn);
    pForm->addRow("", delBtn);

    // Image Editing section (non-destructive metadata)
    propClipShape_ = new QComboBox(propsWidget);
    propClipShape_->addItem("Rectangle", "rect");
    propClipShape_->addItem("Circle / Oval", "circle");
    propClipShape_->addItem("Rounded", "rounded");
    propClipShape_->addItem("Slant Right", "slant-right");
    propClipShape_->addItem("Slant Left", "slant-left");
    propClipShape_->addItem("Chevron", "chevron");
    propClipShape_->addItem("Arch", "arch");
    imgGradMode_ = new QComboBox(propsWidget);
    imgGradMode_->addItem("None", "none");
    imgGradMode_->addItem("Fade Top → Bottom", "top-to-bottom");
    imgGradMode_->addItem("Fade Bottom → Top", "bottom-to-top");
    imgGradMode_->addItem("Fade Left → Right", "left-to-right");
    imgGradMode_->addItem("Fade Right → Left", "right-to-left");
    imgGradMode_->addItem("Radial Vignette", "radial-vignette");
    imgGradStrength_ = new QSpinBox(propsWidget); imgGradStrength_->setRange(0, 100); imgGradStrength_->setValue(80); imgGradStrength_->setSuffix("%");
    imgCropL_ = new QSpinBox(propsWidget); imgCropL_->setRange(0, 45); imgCropL_->setSuffix("%");
    imgCropT_ = new QSpinBox(propsWidget); imgCropT_->setRange(0, 45); imgCropT_->setSuffix("%");
    imgCropR_ = new QSpinBox(propsWidget); imgCropR_->setRange(0, 45); imgCropR_->setSuffix("%");
    imgCropB_ = new QSpinBox(propsWidget); imgCropB_->setRange(0, 45); imgCropB_->setSuffix("%");
    imgBright_ = new QSpinBox(propsWidget); imgBright_->setRange(-100, 100);
    imgContrast_ = new QSpinBox(propsWidget); imgContrast_->setRange(-100, 100);
    imgGray_ = new QCheckBox("Grayscale (B&W)", propsWidget);

    auto* cropRow = new QHBoxLayout();
    cropRow->addWidget(imgCropL_); cropRow->addWidget(imgCropT_);
    cropRow->addWidget(imgCropR_); cropRow->addWidget(imgCropB_);
    auto* bcRow = new QHBoxLayout();
    bcRow->addWidget(imgBright_); bcRow->addWidget(imgContrast_);

    pForm->addRow("Clip Mask:", propClipShape_);
    pForm->addRow("Gradient Fade:", imgGradMode_);
    pForm->addRow("Fade Strength:", imgGradStrength_);
    pForm->addRow("Crop L/T/R/B:", cropRow);
    pForm->addRow("Bright / Cont:", bcRow);
    pForm->addRow("", imgGray_);

    auto applyProp = [this]() {
        if (updatingProps_) return;
        auto* obj = findSelectedObject();
        if (!obj) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        obj->bounds.x = document::mmToUm(propX_->value());
        obj->bounds.y = document::mmToUm(propY_->value());
        obj->bounds.w = document::mmToUm(propW_->value());
        obj->bounds.h = document::mmToUm(propH_->value());
        obj->text = propText_->text().toStdString();
        obj->fontFamily = propFont_->currentText().toStdString();
        obj->metadata["fontSizePt"] = std::to_string(propFontSize_->value());
        obj->metadata["rotationDeg"] = std::to_string(propRotation_->value());
        obj->metadata["fontBold"] = propBold_->isChecked() ? "1" : "0";
        obj->metadata["fontItalic"] = propItalic_->isChecked() ? "1" : "0";
        obj->metadata["textAlign"] = propAlign_->currentData().toString().toStdString();
        obj->metadata["letterSpacing"] = std::to_string(propTracking_->value());
        if (propShapeVariant_) {
            obj->metadata["shapeVariant"] = propShapeVariant_->currentData().toString().toStdString();
        }
        if (propClipShape_) {
            obj->metadata["clipShape"] = propClipShape_->currentData().toString().toStdString();
        }
        if (propTextOutline_) {
            if (propTextOutline_->isChecked()) {
                if (obj->metadata["textStrokeColor"].empty()) obj->metadata["textStrokeColor"] = "#FFFFFF";
                double sw = 0.0;
                try { if (!obj->metadata["textStrokeWidthMm"].empty()) sw = std::stod(obj->metadata["textStrokeWidthMm"]); } catch (...) {}
                if (sw <= 0.05) obj->metadata["textStrokeWidthMm"] = "0.7";
            } else {
                obj->metadata.erase("textStrokeColor");
                obj->metadata.erase("textStrokeWidthMm");
            }
        }
        if (propTextShadow_) {
            if (propTextShadow_->isChecked()) {
                if (obj->metadata["textShadowColor"].empty()) obj->metadata["textShadowColor"] = "#0F172A";
                double so = 0.0;
                try { if (!obj->metadata["textShadowOffsetMm"].empty()) so = std::stod(obj->metadata["textShadowOffsetMm"]); } catch (...) {}
                if (so <= 0.05) obj->metadata["textShadowOffsetMm"] = "0.8";
            } else {
                obj->metadata.erase("textShadowColor");
                obj->metadata.erase("textShadowOffsetMm");
            }
        }
        obj->opacity = propOpacity_->value();
        obj->locked = propLock_->isChecked();
        obj->metadata["gradientMask"] = imgGradMode_->currentData().toString().toStdString();
        obj->metadata["gradientStrength"] = std::to_string(imgGradStrength_->value());
        obj->metadata["cropLeft"] = std::to_string(imgCropL_->value());
        obj->metadata["cropTop"] = std::to_string(imgCropT_->value());
        obj->metadata["cropRight"] = std::to_string(imgCropR_->value());
        obj->metadata["cropBottom"] = std::to_string(imgCropB_->value());
        obj->metadata["brightness"] = std::to_string(imgBright_->value());
        obj->metadata["contrast"] = std::to_string(imgContrast_->value());
        obj->metadata["grayscale"] = imgGray_->isChecked() ? "1" : "0";
        pushDocMutation("Edit Properties", before);
        refreshCanvas();
    };
    connect(propX_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propY_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propW_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propH_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propText_, &QLineEdit::editingFinished, this, applyProp);
    connect(propFont_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propFontSize_, &QSpinBox::editingFinished, this, applyProp);
    connect(propRotation_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propBold_, &QCheckBox::toggled, this, applyProp);
    connect(propItalic_, &QCheckBox::toggled, this, applyProp);
    connect(propAlign_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propTracking_, &QSpinBox::editingFinished, this, applyProp);
    connect(propShapeVariant_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propClipShape_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(propTextOutline_, &QCheckBox::toggled, this, applyProp);
    connect(propTextShadow_, &QCheckBox::toggled, this, applyProp);
    connect(propOpacity_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propLock_, &QCheckBox::toggled, this, applyProp);
    connect(imgGradMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, applyProp);
    connect(imgGradStrength_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgCropL_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgCropT_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgCropR_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgCropB_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgBright_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgContrast_, &QSpinBox::editingFinished, this, applyProp);
    connect(imgGray_, &QCheckBox::toggled, this, applyProp);

    tabs->addTab(propsWidget, "Props");

    // Tab 2: Interactive Layers
    auto* layersWidget = new QWidget(tabs);
    layersWidget->setObjectName("dockBody");
    auto* lLay = new QVBoxLayout(layersWidget);
    auto* lBar = new QHBoxLayout();
    auto* lVisBtn = new QPushButton("Hide/Show", layersWidget);
    lVisBtn->setObjectName("secondaryBtn");
    auto* lLockBtn = new QPushButton("Lock", layersWidget);
    lLockBtn->setObjectName("secondaryBtn");
    auto* lUpBtn = new QPushButton("Up", layersWidget);
    lUpBtn->setObjectName("secondaryBtn");
    auto* lDownBtn = new QPushButton("Down", layersWidget);
    lDownBtn->setObjectName("secondaryBtn");
    lBar->addWidget(lVisBtn);
    lBar->addWidget(lLockBtn);
    lBar->addWidget(lUpBtn);
    lBar->addWidget(lDownBtn);
    lLay->addLayout(lBar);

    layersList_ = new QListWidget(layersWidget);
    lLay->addWidget(layersList_, 1);

    auto selectedLayerId = [this]() -> QString {
        auto* it = layersList_ ? layersList_->currentItem() : nullptr;
        return it ? it->data(Qt::UserRole).toString() : QString();
    };
    connect(layersList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || !scene_) return;
        QString oid = item->data(Qt::UserRole).toString();
        scene_->selectObjectById(oid);
    });
    connect(lVisBtn, &QPushButton::clicked, this, [this, selectedLayerId]() {
        QString id = selectedLayerId();
        if (id.isEmpty() || currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (QString::fromStdString(o.id) == id) { o.visible = !o.visible; break; }
        }
        doc_.invalidateApproval();
        pushDocMutation("Toggle Visibility", before);
        refreshCanvas();
    });
    connect(lLockBtn, &QPushButton::clicked, this, [this, selectedLayerId]() {
        QString id = selectedLayerId();
        if (id.isEmpty() || currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (QString::fromStdString(o.id) == id) { o.locked = !o.locked; break; }
        }
        doc_.invalidateApproval();
        pushDocMutation("Toggle Lock", before);
        refreshCanvas();
    });
    connect(lUpBtn, &QPushButton::clicked, this, [this, selectedLayerId]() {
        QString id = selectedLayerId();
        if (id.isEmpty() || currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (QString::fromStdString(o.id) == id) { o.zOrder += 1; break; }
        }
        doc_.invalidateApproval();
        pushDocMutation("Move Layer Up", before);
        refreshCanvas();
    });
    connect(lDownBtn, &QPushButton::clicked, this, [this, selectedLayerId]() {
        QString id = selectedLayerId();
        if (id.isEmpty() || currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (QString::fromStdString(o.id) == id) { o.zOrder -= 1; break; }
        }
        doc_.invalidateApproval();
        pushDocMutation("Move Layer Down", before);
        refreshCanvas();
    });
    tabs->addTab(layersWidget, "Layers");

    // Tab 3: Calendar Inspector
    auto* calWidget = new QWidget(tabs);
    calWidget->setObjectName("dockBody");
    auto* cForm = new QFormLayout(calWidget);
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
    calBilingualDow_ = new QCheckBox("Bilingual weekday headers", calWidget);
    calBilingualDow_->setChecked(true);
    calIso_ = new QCheckBox("Show ISO week numbers", calWidget);
    calShowHol_ = new QCheckBox("Show holidays", calWidget); calShowHol_->setChecked(true);
    calShowThaban_ = new QCheckBox("Show Thaban lunar labels", calWidget); calShowThaban_->setChecked(true);
    auto* regenBtn = new QPushButton("Regenerate Calendar", calWidget);
    connect(regenBtn, &QPushButton::clicked, this, &MainWindow::regenerateCalendarFromInspector);

    cForm->addRow("Year:", calYear_);
    cForm->addRow("Start Month:", calStartMonth_);
    cForm->addRow("Months:", calCount_);
    cForm->addRow("Week Start:", calWeekStart_);
    cForm->addRow("Numerals:", calNumeral_);
    cForm->addRow("Thaban Script:", calThabanScript_);
    cForm->addRow("", calFixed6_);
    cForm->addRow("", calCompact5_);
    cForm->addRow("", calBilingualDow_);
    cForm->addRow("", calIso_);
    cForm->addRow("", calShowHol_);
    cForm->addRow("", calShowThaban_);
    cForm->addRow("", regenBtn);
    tabs->addTab(calWidget, "Calendar");

    // Tab 4: CMYK Swatches
    auto* swWidget = new QWidget(tabs);
    swWidget->setObjectName("dockBody");
    auto* sLay = new QVBoxLayout(swWidget);
    sLay->addWidget(new QLabel("Offset Print Swatches (apply to selected):", swWidget));
    struct Swatch { const char* name; uint8_t r, g, b; };
    static constexpr Swatch kSwatches[] = {
        {"Omega Navy (C100 M80 K30)", 30, 58, 138},
        {"Process Crimson", 192, 0, 0},
        {"Emerald Press", 4, 120, 87},
        {"Royal Indigo", 67, 56, 202},
        {"Rich Black", 15, 23, 42},
        {"Warm Amber", 217, 119, 6},
        {"Slate Gray", 100, 116, 139},
        {"Paper White", 255, 255, 255}
    };
    for (const auto& sw : kSwatches) {
        auto* btn = new QPushButton(sw.name, swWidget);
        btn->setStyleSheet(QString("background-color: rgb(%1,%2,%3); color: %4; text-align: left; padding: 5px 8px;")
                               .arg(sw.r).arg(sw.g).arg(sw.b)
                               .arg((sw.r + sw.g + sw.b > 420) ? "#0f172a" : "#ffffff"));
        connect(btn, &QPushButton::clicked, this, [this, sw]() {
            auto* obj = findSelectedObject();
            if (!obj) return;
            auto before = DocumentLayoutSnapshot::capture(doc_);
            obj->fill.space = document::ColorSpace::RGB;
            obj->fill.r = sw.r; obj->fill.g = sw.g; obj->fill.b = sw.b;
            pushDocMutation("Apply Swatch", before);
            refreshCanvas();
        });
        sLay->addWidget(btn);
    }
    sLay->addStretch(1);
    tabs->addTab(swWidget, "Swatches");

    // Tab 5: Modules (one-click calendar building blocks)
    auto* modWidget = new QWidget(tabs);
    modWidget->setObjectName("dockBody");
    auto* mLay = new QVBoxLayout(modWidget);
    mLay->addWidget(new QLabel("Click to insert module onto current page:", modWidget));
    struct ModDef { const char* id; const char* label; };
    static constexpr ModDef kModules[] = {
        {"header", "+ Header Band & Title"},
        {"footer", "+ Footer Contact Bar"},
        {"calendar-month", "+ Calendar Month Grid"},
        {"hero-image", "+ Hero Image (with Fade Ready)"},
        {"photo-collage", "+ Photo Collage (3 Slots)"},
        {"holiday-legend", "+ Holiday Legend Box"},
        {"branding-block", "+ Company Branding Block"},
        {"dept-strip", "+ Department / Services Strip"},
        {"notes-box", "+ Ruled Notes / Planner Box"}
    };
    for (const auto& md : kModules) {
        auto* btn = new QPushButton(md.label, modWidget);
        btn->setObjectName("secondaryBtn");
        btn->setStyleSheet("text-align: left; padding: 7px 10px;");
        QString id = md.id;
        connect(btn, &QPushButton::clicked, this, [this, id]() { insertModule(id); });
        mLay->addWidget(btn);
    }
    mLay->addStretch(1);
    tabs->addTab(modWidget, "Modules");

    // Tab 6: Grid & Layout Guides
    auto* gdWidget = new QWidget(tabs);
    gdWidget->setObjectName("dockBody");
    auto* gForm = new QFormLayout(gdWidget);
    auto* gdGridChk = new QCheckBox("Show mm Snap Grid", gdWidget); gdGridChk->setChecked(showGrid_);
    auto* gdStep = new QDoubleSpinBox(gdWidget); gdStep->setRange(2.0, 100.0); gdStep->setValue(gridStepMm_); gdStep->setSuffix(" mm");
    auto* gdCols = new QSpinBox(gdWidget); gdCols->setRange(0, 12); gdCols->setValue(guideColumns_);
    auto* gdRows = new QSpinBox(gdWidget); gdRows->setRange(0, 12); gdRows->setValue(guideRows_);
    auto* gdGutter = new QDoubleSpinBox(gdWidget); gdGutter->setRange(0.0, 30.0); gdGutter->setValue(guideGutterMm_); gdGutter->setSuffix(" mm");
    auto* gdCenter = new QCheckBox("Show Center Crosshair Guides", gdWidget); gdCenter->setChecked(showCenterGuides_);
    auto* gdSafe = new QCheckBox("Show Safe Margin Box", gdWidget); gdSafe->setChecked(showSafe_);
    auto* gdBleed = new QCheckBox("Show Bleed Box", gdWidget); gdBleed->setChecked(showBleed_);

    auto applyGuides = [this, gdGridChk, gdStep, gdCols, gdRows, gdGutter, gdCenter, gdSafe, gdBleed]() {
        showGrid_ = gdGridChk->isChecked();
        gridStepMm_ = gdStep->value();
        guideColumns_ = gdCols->value();
        guideRows_ = gdRows->value();
        guideGutterMm_ = gdGutter->value();
        showCenterGuides_ = gdCenter->isChecked();
        showSafe_ = gdSafe->isChecked();
        showBleed_ = gdBleed->isChecked();
        refreshCanvas();
    };
    connect(gdGridChk, &QCheckBox::toggled, this, applyGuides);
    connect(gdStep, &QDoubleSpinBox::editingFinished, this, applyGuides);
    connect(gdCols, QOverload<int>::of(&QSpinBox::valueChanged), this, applyGuides);
    connect(gdRows, QOverload<int>::of(&QSpinBox::valueChanged), this, applyGuides);
    connect(gdGutter, &QDoubleSpinBox::editingFinished, this, applyGuides);
    connect(gdCenter, &QCheckBox::toggled, this, applyGuides);
    connect(gdSafe, &QCheckBox::toggled, this, applyGuides);
    connect(gdBleed, &QCheckBox::toggled, this, applyGuides);

    gForm->addRow("", gdGridChk);
    gForm->addRow("Grid Step:", gdStep);
    gForm->addRow("Columns:", gdCols);
    gForm->addRow("Rows:", gdRows);
    gForm->addRow("Gutter:", gdGutter);
    gForm->addRow("", gdCenter);
    gForm->addRow("", gdSafe);
    gForm->addRow("", gdBleed);
    tabs->addTab(gdWidget, "Guides");

    tabs->setIconSize(QSize(15, 15));
    const char* tabIcons[6] = {"tab_props", "tab_layers", "tab_cal", "tab_swatches", "tab_modules", "tab_guides"};
    QColor tic = darkTheme_ ? QColor("#cbd5e1") : QColor("#334155");
    for (int i = 0; i < tabs->count() && i < 6; ++i) {
        tabs->setTabIcon(i, makeIcon(tabIcons[i], tic, 16));
    }
    rightDock->setWidget(tabs);
    addDockWidget(Qt::RightDockWidgetArea, rightDock);

    // Bottom Page Navigator (Live Thumbnail Filmstrip)
    auto* pagesDock = new QDockWidget("Pages", this);
    auto* pContainer = new QWidget(pagesDock);
    auto* pLay = new QHBoxLayout(pContainer);
    pLay->setContentsMargins(6, 4, 6, 4);
    pagesList_ = new QListWidget(pContainer);
    pagesList_->setViewMode(QListView::IconMode);
    pagesList_->setFlow(QListView::LeftToRight);
    pagesList_->setWrapping(false);
    pagesList_->setMovement(QListView::Static);
    pagesList_->setResizeMode(QListView::Adjust);
    pagesList_->setIconSize(QSize(78, 62));
    pagesList_->setGridSize(QSize(98, 90));
    pagesList_->setSpacing(4);
    pagesList_->setFixedHeight(102);
    connect(pagesList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && static_cast<size_t>(row) < doc_.pages.size()) {
            currentPageIndex_ = static_cast<size_t>(row);
            refreshCanvas();
            refreshLayersList();
            updateStatusBar();
        }
    });
    pLay->addWidget(pagesList_, 1);

    auto* dupBtn = new QPushButton("Duplicate", pContainer);
    dupBtn->setIcon(makeIcon("duplicate", QColor("#e2e8f0"), 16));
    dupBtn->setObjectName("secondaryBtn");
    connect(dupBtn, &QPushButton::clicked, this, [this]() {
        if (currentPageIndex_ >= doc_.pages.size()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        auto copy = doc_.pages[currentPageIndex_];
        copy.id += "-copy";
        copy.name += " Copy";
        doc_.pages.insert(doc_.pages.begin() + static_cast<ptrdiff_t>(currentPageIndex_ + 1), copy);
        pushDocMutation("Duplicate Page", before);
        refreshPagesList();
    });
    pLay->addWidget(dupBtn);
    pagesDock->setWidget(pContainer);
    addDockWidget(Qt::BottomDockWidgetArea, pagesDock);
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
            ->setIcon(QIcon(renderPageThumbnail(doc_, currentPageIndex_, 78, 62)));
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
            pagesList_->item(i)->setIcon(QIcon(renderPageThumbnail(doc_, static_cast<size_t>(i), 78, 62)));
        }
        return;
    }
    pagesList_->blockSignals(true);
    pagesList_->clear();
    for (size_t i = 0; i < doc_.pages.size(); ++i) {
        const auto& p = doc_.pages[i];
        QString label = QString::fromStdString(p.name);
        if (label.size() > 13) label = label.left(12) + "…";
        auto* item = new QListWidgetItem(
            QIcon(renderPageThumbnail(doc_, i, 78, 62)), label);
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
    layersList_->setIconSize(QSize(16, 16));
    layersList_->blockSignals(true);
    layersList_->clear();
    std::vector<const document::DocObject*> sorted;
    for (const auto& o : doc_.pages[currentPageIndex_].objects) {
        if (o.kind == document::ObjectKind::DateCell) continue;
        sorted.push_back(&o);
    }
    std::sort(sorted.begin(), sorted.end(), [](const document::DocObject* a, const document::DocObject* b) {
        return a->zOrder > b->zOrder; // Top layer first like Photoshop
    });
    for (const auto* o : sorted) {
        QString label = QString::fromStdString(o->name.empty() ? o->id : o->name);
        if (!o->visible) label += "  [Hidden]";
        if (o->locked) label += "  [Locked]";
        auto* item = new QListWidgetItem(layerKindIcon(o->kind), label);
        item->setData(Qt::UserRole, QString::fromStdString(o->id));
        item->setToolTip(QString("%1 (z=%2)").arg(QString::fromStdString(document::toString(o->kind))).arg(o->zOrder));
        if (!o->visible) item->setForeground(QColor("#64748b"));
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

void MainWindow::syncPropertiesPanel(const QString& /*objectId*/) {
    updatingProps_ = true;
    auto* obj = findSelectedObject();
    if (!obj) {
        selLabel_->setText("Nothing selected");
        propText_->clear();
        updatingProps_ = false;
        return;
    }
    auto metaInt = [&](const std::string& k, int def) {
        auto it = obj->metadata.find(k);
        if (it == obj->metadata.end() || it->second.empty()) return def;
        try { return std::stoi(it->second); } catch (...) { return def; }
    };
    auto metaDouble = [&](const std::string& k, double def) {
        auto it = obj->metadata.find(k);
        if (it == obj->metadata.end() || it->second.empty()) return def;
        try { return std::stod(it->second); } catch (...) { return def; }
    };
    QStringList selIds = scene_ ? scene_->selectedObjectIds() : QStringList{};
    if (selIds.size() > 1) {
        selLabel_->setText(QString("%1 objects selected").arg(selIds.size()));
    } else {
        selLabel_->setText(QString::fromStdString(obj->name.empty() ? obj->id : obj->name));
    }
    propX_->setValue(document::umToMm(obj->bounds.x));
    propY_->setValue(document::umToMm(obj->bounds.y));
    propW_->setValue(document::umToMm(obj->bounds.w));
    propH_->setValue(document::umToMm(obj->bounds.h));
    propText_->setText(QString::fromStdString(obj->text));
    if (propFont_) {
        int fi = propFont_->findText(QString::fromStdString(obj->fontFamily));
        propFont_->setCurrentIndex(fi >= 0 ? fi : 0);
        if (propFontSize_) propFontSize_->setValue(metaInt("fontSizePt", 0));
        if (propRotation_) propRotation_->setValue(metaDouble("rotationDeg", 0.0));
        propBold_->setChecked(metaInt("fontBold", 0) != 0);
        propItalic_->setChecked(metaInt("fontItalic", 0) != 0);
        std::string al = "left";
        if (auto it = obj->metadata.find("textAlign"); it != obj->metadata.end()) al = it->second;
        int ai = propAlign_->findData(QString::fromStdString(al));
        propAlign_->setCurrentIndex(ai >= 0 ? ai : 0);
        propTracking_->setValue(metaInt("letterSpacing", 0));
        if (propShapeVariant_) {
            std::string sv;
            if (auto it = obj->metadata.find("shapeVariant"); it != obj->metadata.end()) sv = it->second;
            int si = propShapeVariant_->findData(QString::fromStdString(sv));
            propShapeVariant_->setCurrentIndex(si >= 0 ? si : 0);
        }
        if (propClipShape_) {
            std::string cs = "rect";
            if (auto it = obj->metadata.find("clipShape"); it != obj->metadata.end() && !it->second.empty()) cs = it->second;
            int ci = propClipShape_->findData(QString::fromStdString(cs));
            propClipShape_->setCurrentIndex(ci >= 0 ? ci : 0);
        }
        if (propTextOutline_) {
            propTextOutline_->setChecked(metaDouble("textStrokeWidthMm", 0.0) > 0.05);
        }
        if (propTextShadow_) {
            propTextShadow_->setChecked(metaDouble("textShadowOffsetMm", 0.0) > 0.05);
        }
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
    propOpacity_->setValue(obj->opacity);
    propLock_->setChecked(obj->locked);
    if (imgGradMode_) {
        std::string gm = "none";
        if (auto it = obj->metadata.find("gradientMask"); it != obj->metadata.end()) gm = it->second;
        int idx = imgGradMode_->findData(QString::fromStdString(gm));
        imgGradMode_->setCurrentIndex(idx >= 0 ? idx : 0);
        imgGradStrength_->setValue(metaInt("gradientStrength", 80));
        imgCropL_->setValue(metaInt("cropLeft", 0));
        imgCropT_->setValue(metaInt("cropTop", 0));
        imgCropR_->setValue(metaInt("cropRight", 0));
        imgCropB_->setValue(metaInt("cropBottom", 0));
        imgBright_->setValue(metaInt("brightness", 0));
        imgContrast_->setValue(metaInt("contrast", 0));
        imgGray_->setChecked(metaInt("grayscale", 0) != 0);
    }
    updatingProps_ = false;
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
        [this]() { refreshPagesList(); refreshCanvas(); updateStatusBar(); }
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
        o.text = "Double-click or edit in Properties";
        o.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
    }
    doc_.pages[currentPageIndex_].objects.push_back(std::move(o));
    pushDocMutation("Insert Object", before);
    refreshCanvas();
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
    doc_.pages[currentPageIndex_].objects.push_back(std::move(o));
    pushDocMutation("Insert Image", before);
    refreshCanvas();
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
    scene_->selectObjectById(QString::fromStdString(newId));
    refreshCanvas();
    syncPropertiesPanel(QString::fromStdString(newId));
}

void MainWindow::selectTool(canvas::CanvasTool tool) {
    if (scene_) {
        scene_->setActiveTool(tool);
        if (tool != canvas::CanvasTool::Select) scene_->exitCropMode();
    }
    if (view_) {
        view_->setDragMode(tool == canvas::CanvasTool::Hand
                               ? QGraphicsView::ScrollHandDrag
                               : (tool == canvas::CanvasTool::Select
                                      ? QGraphicsView::RubberBandDrag
                                      : QGraphicsView::NoDrag));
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
            QString("Replaced photo in slot '%1' with %2 (%3×%4 px)")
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
}

void MainWindow::updateStatusBar() {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    const auto& p = doc_.pages[currentPageIndex_];
    int zoomPct = view_ ? static_cast<int>(std::round(view_->transform().m11() * 100.0)) : 100;
    statusBar()->showMessage(
        QString("%1  •  Page %2/%3 (%4)  •  Trim: %5 × %6 mm  •  Bleed: %7 mm  •  Zoom: %8%  •  Holidays: %9  •  Thaban: %10")
            .arg(QString::fromStdString(doc_.title))
            .arg(currentPageIndex_ + 1)
            .arg(doc_.pages.size())
            .arg(QString::fromStdString(p.name))
            .arg(document::umToMm(p.boxes.trimBox.w), 0, 'f', 1)
            .arg(document::umToMm(p.boxes.trimBox.h), 0, 'f', 1)
            .arg(document::umToMm(p.boxes.bleedUm), 0, 'f', 1)
            .arg(zoomPct)
            .arg(holidays_.size())
            .arg(thaban_.size())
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
