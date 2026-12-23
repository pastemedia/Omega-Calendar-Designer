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
    });
    connect(cview, &canvas::CanvasView::imageFileDropped, this, [this](const QString& path, int64_t x, int64_t y) {
        insertImagePath(path, x, y, document::mmToUm(100), document::mmToUm(75));
    });
    connect(cview, &canvas::CanvasView::nudgeRequested, this, [this](int dxMm, int dyMm) {
        auto* obj = findSelectedObject();
        if (!obj || obj->locked) return;
        auto before = doc_;
        obj->bounds.x += document::mmToUm(dxMm);
        obj->bounds.y += document::mmToUm(dyMm);
        pushDocMutation("Nudge Object", before);
        refreshCanvas();
        syncPropertiesPanel(QString::fromStdString(obj->id));
    });
    connect(cview, &canvas::CanvasView::deleteRequested, this, &MainWindow::deleteSelectedObject);
    connect(cview, &canvas::CanvasView::duplicateRequested, this, &MainWindow::duplicateSelectedObject);

    connect(scene_, &canvas::CalendarScene::objectSelected, this, &MainWindow::syncPropertiesPanel);
    connect(scene_, &canvas::CalendarScene::objectMoved, this, [this](const QString& id, int64_t nx, int64_t ny) {
        if (currentPageIndex_ >= doc_.pages.size()) return;
        auto before = doc_;
        for (auto& o : doc_.pages[currentPageIndex_].objects) {
            if (QString::fromStdString(o.id) == id) {
                o.bounds.x = nx;
                o.bounds.y = ny;
                break;
            }
        }
        doc_.invalidateApproval();
        pushDocMutation("Move Object", before);
        syncPropertiesPanel(id);
    });
    connect(scene_, &canvas::CalendarScene::objectResized, this,
            [this](const QString& id, int64_t nx, int64_t ny, int64_t nw, int64_t nh) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto before = doc_;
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
    connect(scene_, &canvas::CalendarScene::objectTextEdited, this,
            [this](const QString& id, const QString& newText) {
                if (currentPageIndex_ >= doc_.pages.size()) return;
                auto before = doc_;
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
    connect(scene_, &canvas::CalendarScene::objectContextMenuRequested, this,
            [this](const QString& id, const QPoint& screenPos) {
                QMenu menu(this);
                menu.addAction("Duplicate (Ctrl+D)", this, &MainWindow::duplicateSelectedObject);
                menu.addAction("Bring to Front", this, [this, id]() {
                    if (currentPageIndex_ >= doc_.pages.size()) return;
                    auto before = doc_;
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
                    auto before = doc_;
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
                    auto before = doc_;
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
                    auto before = doc_;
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
    prodMenu->addAction("Print Studio & Prepress...", this, &MainWindow::openPrintStudio);
    prodMenu->addAction("Quick Preflight Audit", this, [this]() {
        auto rep = preflight::PreflightService::check(doc_, calendar_);
        QMessageBox::information(this, "Preflight Audit",
            QString("Blocking errors: %1\nWarnings: %2").arg(rep.errorCount()).arg(rep.warningCount()));
    });
}

void MainWindow::setupToolbar() {
    auto* tools = addToolBar("Tools");
    tools->setMovable(false);
    tools->setOrientation(Qt::Vertical);
    addToolBar(Qt::LeftToolBarArea, tools);

    auto* grp = new QActionGroup(this);
    grp->setExclusive(true);

    auto addTool = [&](const char* label, canvas::CanvasTool tool, bool checked = false) {
        auto* a = tools->addAction(label);
        a->setCheckable(true);
        a->setChecked(checked);
        grp->addAction(a);
        connect(a, &QAction::triggered, this, [this, tool]() {
            scene_->setActiveTool(tool);
            view_->setDragMode(tool == canvas::CanvasTool::Hand
                                   ? QGraphicsView::ScrollHandDrag
                                   : QGraphicsView::NoDrag);
        });
    };

    addTool("Select", canvas::CanvasTool::Select, true);
    addTool("Rect", canvas::CanvasTool::Rect);
    addTool("Ellipse", canvas::CanvasTool::Ellipse);
    addTool("Text", canvas::CanvasTool::Text);
    addTool("Image", canvas::CanvasTool::Image);
    addTool("Grid", canvas::CanvasTool::CalendarGrid);
    addTool("Hand", canvas::CanvasTool::Hand);

    // Top quick-action bar
    auto* topBar = addToolBar("Quick Actions");
    topBar->setMovable(false);
    topBar->addAction("New", this, &MainWindow::openNewProjectDialog);
    topBar->addAction("Open", this, [this]() { loadOcal(); });
    topBar->addAction("Save", this, [this]() { saveOcal(currentFilePath_); });
    topBar->addSeparator();
    topBar->addAction("Holidays CSV", this, [this]() { openDatasetManager(datasets::DatasetKind::Holiday); });
    topBar->addAction("Thaban CSV", this, [this]() { openDatasetManager(datasets::DatasetKind::Thaban); });
    topBar->addAction("Batch Clients", this, &MainWindow::openBatchDialog);
    topBar->addSeparator();
    topBar->addAction("Print Studio / PDF", this, &MainWindow::openPrintStudio);
    topBar->addAction("Fit", this, [this]() { view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio); });
}

void MainWindow::setupDocks() {
    // Right tabbed dock: Properties / Layers / Calendar / Swatches
    auto* rightDock = new QDockWidget("Inspector", this);
    rightDock->setMinimumWidth(360);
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
        auto before = doc_;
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
    pForm->addRow("Opacity:", propOpacity_);
    pForm->addRow("", propLock_);
    pForm->addRow("", fillBtn);
    pForm->addRow("", delBtn);

    auto applyProp = [this]() {
        if (updatingProps_) return;
        auto* obj = findSelectedObject();
        if (!obj) return;
        auto before = doc_;
        obj->bounds.x = document::mmToUm(propX_->value());
        obj->bounds.y = document::mmToUm(propY_->value());
        obj->bounds.w = document::mmToUm(propW_->value());
        obj->bounds.h = document::mmToUm(propH_->value());
        obj->text = propText_->text().toStdString();
        obj->opacity = propOpacity_->value();
        obj->locked = propLock_->isChecked();
        pushDocMutation("Edit Properties", before);
        refreshCanvas();
    };
    connect(propX_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propY_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propW_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propH_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propText_, &QLineEdit::editingFinished, this, applyProp);
    connect(propOpacity_, &QDoubleSpinBox::editingFinished, this, applyProp);
    connect(propLock_, &QCheckBox::toggled, this, applyProp);

    tabs->addTab(propsWidget, "Properties");

    // Tab 2: Layers
    auto* layersWidget = new QWidget(tabs);
    layersWidget->setObjectName("dockBody");
    auto* lLay = new QVBoxLayout(layersWidget);
    layersList_ = new QListWidget(layersWidget);
    lLay->addWidget(layersList_, 1);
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
            auto before = doc_;
            obj->fill.space = document::ColorSpace::RGB;
            obj->fill.r = sw.r; obj->fill.g = sw.g; obj->fill.b = sw.b;
            pushDocMutation("Apply Swatch", before);
            refreshCanvas();
        });
        sLay->addWidget(btn);
    }
    sLay->addStretch(1);
    tabs->addTab(swWidget, "Swatches");

    rightDock->setWidget(tabs);
    addDockWidget(Qt::RightDockWidgetArea, rightDock);

    // Bottom Page Navigator
    auto* pagesDock = new QDockWidget("Pages", this);
    auto* pContainer = new QWidget(pagesDock);
    auto* pLay = new QHBoxLayout(pContainer);
    pagesList_ = new QListWidget(pContainer);
    pagesList_->setFlow(QListView::LeftToRight);
    pagesList_->setMaximumHeight(64);
    connect(pagesList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && static_cast<size_t>(row) < doc_.pages.size()) {
            currentPageIndex_ = static_cast<size_t>(row);
            refreshCanvas();
            refreshLayersList();
            updateStatusBar();
        }
    });
    pLay->addWidget(pagesList_, 1);

    auto* dupBtn = new QPushButton("+ Duplicate", pContainer);
    dupBtn->setObjectName("secondaryBtn");
    connect(dupBtn, &QPushButton::clicked, this, [this]() {
        if (currentPageIndex_ >= doc_.pages.size()) return;
        auto before = doc_;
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
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    opts.showIsoWeeks = showIsoWeeks_;
    opts.numeralScript = numeralScript_;
    opts.thabanScript = thabanScript_;
    opts.primaryDict = dict_;
    scene_->renderPage(doc_, currentPageIndex_, month, opts);
    refreshLayersList();
}

void MainWindow::refreshPagesList() {
    if (!pagesList_) return;
    pagesList_->blockSignals(true);
    pagesList_->clear();
    for (const auto& p : doc_.pages) {
        pagesList_->addItem(QString::fromStdString(p.name));
    }
    if (currentPageIndex_ < doc_.pages.size()) {
        pagesList_->setCurrentRow(static_cast<int>(currentPageIndex_));
    }
    pagesList_->blockSignals(false);
}

void MainWindow::refreshLayersList() {
    if (!layersList_ || currentPageIndex_ >= doc_.pages.size()) return;
    layersList_->clear();
    for (const auto& o : doc_.pages[currentPageIndex_].objects) {
        if (o.kind == document::ObjectKind::DateCell) continue;
        QString label = QString("[%1] %2")
                            .arg(QString::fromStdString(document::toString(o.kind)))
                            .arg(QString::fromStdString(o.name.empty() ? o.id : o.name));
        layersList_->addItem(label);
    }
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
    selLabel_->setText(QString::fromStdString(obj->name.empty() ? obj->id : obj->name));
    propX_->setValue(document::umToMm(obj->bounds.x));
    propY_->setValue(document::umToMm(obj->bounds.y));
    propW_->setValue(document::umToMm(obj->bounds.w));
    propH_->setValue(document::umToMm(obj->bounds.h));
    propText_->setText(QString::fromStdString(obj->text));
    propOpacity_->setValue(obj->opacity);
    propLock_->setChecked(obj->locked);
    updatingProps_ = false;
}

void MainWindow::regenerateCalendarFromInspector() {
    auto before = doc_;
    calendar::WeekRules rules;
    rules.firstWeekday = calWeekStart_->currentIndex() == 1 ? calendar::WeekStart::Monday : calendar::WeekStart::Sunday;
    rules.fixedSixRows = calFixed6_->isChecked();
    rules.includeIsoWeeks = calIso_->isChecked();
    showIsoWeeks_ = rules.includeIsoWeeks;
    showHolidays_ = calShowHol_->isChecked();
    showThaban_ = calShowThaban_->isChecked();
    numeralScript_ = static_cast<localization::NumeralScript>(calNumeral_->currentIndex());
    if (calThabanScript_) {
        int ti = calThabanScript_->currentIndex();
        thabanScript_ = (ti == 0) ? localization::LocaleId::MniMtei
                                  : (ti == 1 ? localization::LocaleId::MniBeng : localization::LocaleId::En);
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

void MainWindow::pushDocMutation(const QString& label, document::Document beforeState) {
    undoStack_.push(new MutateDocumentCommand(
        label, &doc_, std::move(beforeState), doc_,
        [this]() { refreshPagesList(); refreshCanvas(); updateStatusBar(); }
    ));
}

void MainWindow::insertObject(document::ObjectKind kind, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm) {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    auto before = doc_;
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

    auto before = doc_;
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
    auto before = doc_;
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

void MainWindow::deleteSelectedObject() {
    if (currentPageIndex_ >= doc_.pages.size() || !scene_) return;
    std::string target = scene_->selectedObjectId().toStdString();
    if (target.empty()) return;
    auto before = doc_;
    auto& objs = doc_.pages[currentPageIndex_].objects;
    objs.erase(std::remove_if(objs.begin(), objs.end(),
                              [&](const document::DocObject& o) { return o.id == target; }),
               objs.end());
    pushDocMutation("Delete Object", before);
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

void MainWindow::openPrintStudio() {
    export_engine::SvgExportOptions opts;
    opts.numeralScript = numeralScript_;
    opts.thabanScript = thabanScript_;
    opts.primaryDict = dict_;
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    opts.showIsoWeeks = showIsoWeeks_;
    PrintStudioDialog dlg(&doc_, &calendar_, currentPageIndex_, opts, this);
    dlg.exec();
    updateStatusBar();
}

void MainWindow::openBatchDialog() {
    BatchDialog dlg(&doc_, this);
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
    opts.primaryDict = dict_;
    opts.showHolidays = showHolidays_;
    opts.showThaban = showThaban_;
    export_engine::SvgExporter::exportPageToFile(path.toStdString(), doc_, currentPageIndex_, calendar_, opts, err);
}

void MainWindow::toggleDarkTheme() {
    darkTheme_ = !darkTheme_;
    setStyleSheet(darkTheme_ ? darkThemeQss() : lightThemeQss());
}

void MainWindow::updateStatusBar() {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    const auto& p = doc_.pages[currentPageIndex_];
    statusBar()->showMessage(
        QString("%1  •  Page %2/%3 (%4)  •  Trim: %5 × %6 mm  •  Bleed: %7 mm  •  Holidays: %8  •  Thaban: %9")
            .arg(QString::fromStdString(doc_.title))
            .arg(currentPageIndex_ + 1)
            .arg(doc_.pages.size())
            .arg(QString::fromStdString(p.name))
            .arg(document::umToMm(p.boxes.trimBox.w), 0, 'f', 1)
            .arg(document::umToMm(p.boxes.trimBox.h), 0, 'f', 1)
            .arg(document::umToMm(p.boxes.bleedUm), 0, 'f', 1)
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

void MainWindow::fitPage() {
    if (view_ && scene_ && !scene_->sceneRect().isEmpty()) {
        view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
        if (hRuler_) hRuler_->update();
        if (vRuler_) vRuler_->update();
    }
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    fitPage();
    QTimer::singleShot(0, this, &MainWindow::fitPage);
}

} // namespace omega::ui
