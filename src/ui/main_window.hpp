#pragma once

#include "calendar/civil_date.hpp"
#include "canvas/calendar_scene.hpp"
#include "datasets/dataset_service.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"
#include "ui/commands.hpp"

#include <QMainWindow>
#include <QMap>
#include <QUndoStack>
#include <vector>

class QAction;
class QCheckBox;
class QComboBox;
class QDockWidget;
class QDoubleSpinBox;
class QEvent;
class QGraphicsView;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QToolBar;
class QToolButton;

namespace omega::ui {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    void openNewProjectDialog();
    void openPrintProofDialog();
    void openPrintStudio();
    void openDatasetManager(datasets::DatasetKind kind);
    void openBatchDialog();
    void openLanguageDialog();
    void openShortcutsDialog();
    bool saveOcal(const QString& path = "");
    bool loadOcal(const QString& path = "");
    void exportCurrentSvg(const QString& path);
    void toggleDarkTheme();
    void fitPage();

    // Public helpers for automated offscreen screenshot & verification tests
    const document::Document& document() const { return doc_; }
    const calendar::CalendarModel& calendar() const { return calendar_; }
    size_t currentPageIndex() const { return currentPageIndex_; }
    void selectObjectById(const QString& id);
    void setPanelsHidden(bool hidden);

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setupMenus();
    void setupToolRail();
    void setupOptionsBar();
    void setupDocks();
    void refreshCanvas();
    void refreshPagesList();
    void refreshLayersList();
    void syncPropertiesPanel(const QString& objectId);
    void syncContextBar(const document::DocObject* obj, int selCount);
    void syncSwatchButton(QPushButton* btn, const document::Color& c);
    void applyFillColorToSelected(const document::Color& c);
    void pickColorForSelected();
    void regenerateCalendarFromInspector();
    void loadBundledManipur2027Datasets();
    void pushDocMutation(const QString& label, DocumentLayoutSnapshot beforeState);
    void insertObject(document::ObjectKind kind, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm);
    void insertImageFromDisk(int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm);
    void insertImagePath(const QString& path, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm);
    void replaceImageById(const QString& id);
    void replaceImageSlotFromPath(const QString& objectId, const QString& path);
    void selectTool(canvas::CanvasTool tool);
    void duplicateSelectedObject();
    void deleteSelectedObject();
    void copySelected();
    void cutSelected();
    void pasteClipboard();
    void stepFontSize(int deltaPt);
    void toggleTextBold();
    void toggleTextItalic();
    void setTextAlign(const QString& align);
    void setSelectedOpacityPct(int pct);
    void stepLayerOrder(int delta);
    void toggleSelectedLock();
    void toggleSelectedVisibility();
    void toggleRulers();
    void toggleGuides();
    void toggleGrid();
    void toggleExtras();
    void togglePanels();
    void navigatePage(int delta);
    void alignSelected(int mode);
    void distributeSelected(bool horizontal);
    void reorderSelected(bool toFront);
    void insertModule(const QString& moduleId);
    void updateStatusBar();

    document::DocObject* findSelectedObject();

    document::Document doc_;
    calendar::CalendarModel calendar_;
    std::vector<calendar::HolidayEntry> holidays_;
    std::vector<calendar::LunarEntry> thaban_;
    std::vector<document::DocObject> clipboardObjects_;
    datasets::DatasetService db_;
    localization::Dictionary dict_;
    localization::NumeralScript numeralScript_ = localization::NumeralScript::Latin;
    localization::LocaleId thabanScript_ = localization::LocaleId::MniMtei;

    size_t currentPageIndex_ = 0;
    QString currentFilePath_;
    bool darkTheme_ = true;
    bool updatingProps_ = false;
    bool sliderDragging_ = false;
    bool panelsHidden_ = false;
    bool showRulers_ = true;
    DocumentLayoutSnapshot sliderBeforeSnap_;

    QUndoStack undoStack_;
    canvas::CalendarScene* scene_ = nullptr;
    QGraphicsView* view_ = nullptr;
    QWidget* hRuler_ = nullptr;
    QWidget* vRuler_ = nullptr;
    QLabel* rulerCorner_ = nullptr;
    QToolBar* toolsBar_ = nullptr;
    QToolBar* optionsBar_ = nullptr;
    QDockWidget* rightDock_ = nullptr;
    QDockWidget* pagesDock_ = nullptr;
    QTabWidget* rightTabs_ = nullptr;

    // Clean Photoshop-style default canvas view
    bool showBleed_ = true;
    bool showSafe_ = true;
    bool showBinding_ = true;
    bool showGrid_ = false;
    double gridStepMm_ = 10.0;
    int guideColumns_ = 0;
    int guideRows_ = 0;
    double guideGutterMm_ = 4.0;
    bool showCenterGuides_ = false;
    bool showHolidays_ = true;
    bool showThaban_ = true;
    bool showIsoWeeks_ = false;
    bool bilingualWeekdays_ = true;
    bool compactFiveRowWrap_ = false;
    localization::LocaleId secondaryWeekdayLocale_ = localization::LocaleId::MniBeng;

    // Left tool rail
    QMap<int, QAction*> toolActions_;
    QPushButton* toolColorSwatch_ = nullptr;

    // Top contextual options bar
    QStackedWidget* ctxOptionsStack_ = nullptr;
    QToolButton* ctxGuideToggle_ = nullptr;
    QToolButton* ctxGridToggle_ = nullptr;
    QToolButton* ctxBleedToggle_ = nullptr;
    QLabel* ctxZoomLbl_ = nullptr;
    // Context 1: Text
    QComboBox* ctxFont_ = nullptr;
    QSpinBox* ctxFontSize_ = nullptr;
    QToolButton* ctxBold_ = nullptr;
    QToolButton* ctxItalic_ = nullptr;
    QToolButton* ctxAlignL_ = nullptr;
    QToolButton* ctxAlignC_ = nullptr;
    QToolButton* ctxAlignR_ = nullptr;
    QPushButton* ctxTextColor_ = nullptr;
    QToolButton* ctxOutline_ = nullptr;
    QToolButton* ctxShadow_ = nullptr;
    // Context 2: Image
    QToolButton* ctxCropBtn_ = nullptr;
    QComboBox* ctxClipShape_ = nullptr;
    QComboBox* ctxGradMode_ = nullptr;
    QSpinBox* ctxImgOpacity_ = nullptr;
    // Context 3: Shape
    QPushButton* ctxShapeColor_ = nullptr;
    QComboBox* ctxShapeVariant_ = nullptr;
    QSpinBox* ctxShapeOpacity_ = nullptr;
    QToolButton* ctxShapeLock_ = nullptr;
    // Context 4: Calendar / Legend
    QPushButton* ctxCalColor_ = nullptr;
    QCheckBox* ctxCalHol_ = nullptr;
    QCheckBox* ctxCalThaban_ = nullptr;
    QCheckBox* ctxCalBiling_ = nullptr;

    // Right dock — contextual Properties cards
    QListWidget* pagesList_ = nullptr;
    QListWidget* layersList_ = nullptr;
    QLabel* selLabel_ = nullptr;
    QLabel* selIconLabel_ = nullptr;
    QPushButton* selDupBtn_ = nullptr;
    QPushButton* selDelBtn_ = nullptr;
    QGroupBox* emptyPropsCard_ = nullptr;
    QLabel* emptyPageInfo_ = nullptr;
    QCheckBox* emptyRulersChk_ = nullptr;
    QCheckBox* emptyGuidesChk_ = nullptr;
    QCheckBox* emptyGridChk_ = nullptr;
    QCheckBox* emptyBleedChk_ = nullptr;
    QGroupBox* textPropsCard_ = nullptr;
    QGroupBox* imagePropsCard_ = nullptr;
    QGroupBox* shapePropsCard_ = nullptr;
    QGroupBox* calObjPropsCard_ = nullptr;
    QGroupBox* transformCard_ = nullptr;

    // Transform controls
    QDoubleSpinBox* propX_ = nullptr;
    QDoubleSpinBox* propY_ = nullptr;
    QDoubleSpinBox* propW_ = nullptr;
    QDoubleSpinBox* propH_ = nullptr;
    QDoubleSpinBox* propRotation_ = nullptr;
    QCheckBox* propLock_ = nullptr;
    QSlider* propOpacitySlider_ = nullptr;
    QLabel* propOpacityLbl_ = nullptr;

    // Text card controls
    QLineEdit* propText_ = nullptr;
    QComboBox* propFont_ = nullptr;
    QSpinBox* propFontSize_ = nullptr;
    QCheckBox* propBold_ = nullptr;
    QCheckBox* propItalic_ = nullptr;
    QComboBox* propAlign_ = nullptr;
    QSpinBox* propTracking_ = nullptr;
    QCheckBox* propTextOutline_ = nullptr;
    QCheckBox* propTextShadow_ = nullptr;
    QPushButton* propTextColorBtn_ = nullptr;

    // Shape card controls
    QPushButton* propShapeColorBtn_ = nullptr;
    QLabel* propShapeVariantLbl_ = nullptr;
    QComboBox* propShapeVariant_ = nullptr;
    QLabel* propCornerRadLbl_ = nullptr;
    QDoubleSpinBox* propCornerRadius_ = nullptr;

    // Calendar obj card controls
    QPushButton* propCalColorBtn_ = nullptr;

    // Image card controls
    QComboBox* propClipShape_ = nullptr;
    QComboBox* imgGradMode_ = nullptr;
    QSlider* imgGradStrengthSlider_ = nullptr;
    QLabel* imgGradStrengthLbl_ = nullptr;
    QSpinBox* imgCropL_ = nullptr;
    QSpinBox* imgCropT_ = nullptr;
    QSpinBox* imgCropR_ = nullptr;
    QSpinBox* imgCropB_ = nullptr;
    QSlider* imgBrightSlider_ = nullptr;
    QLabel* imgBrightLbl_ = nullptr;
    QSlider* imgContrastSlider_ = nullptr;
    QLabel* imgContrastLbl_ = nullptr;
    QCheckBox* imgGray_ = nullptr;

    // Always-visible Layers panel header opacity
    QSlider* layerOpacitySlider_ = nullptr;
    QLabel* layerOpacityLbl_ = nullptr;

    // Calendar tab controls
    QSpinBox* calYear_ = nullptr;
    QSpinBox* calStartMonth_ = nullptr;
    QSpinBox* calCount_ = nullptr;
    QComboBox* calWeekStart_ = nullptr;
    QComboBox* calNumeral_ = nullptr;
    QComboBox* calThabanScript_ = nullptr;
    QCheckBox* calFixed6_ = nullptr;
    QCheckBox* calCompact5_ = nullptr;
    QCheckBox* calBilingualDow_ = nullptr;
    QCheckBox* calIso_ = nullptr;
    QCheckBox* calShowHol_ = nullptr;
    QCheckBox* calShowThaban_ = nullptr;

    // Insert/Guides tab controls
    QCheckBox* gdGridChk_ = nullptr;
    QDoubleSpinBox* gdStep_ = nullptr;
    QSpinBox* gdCols_ = nullptr;
    QSpinBox* gdRows_ = nullptr;
    QDoubleSpinBox* gdGutter_ = nullptr;
    QCheckBox* gdCenter_ = nullptr;
    QCheckBox* gdSafe_ = nullptr;
    QCheckBox* gdBleed_ = nullptr;
};

} // namespace omega::ui
