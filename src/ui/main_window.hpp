#pragma once

#include "calendar/civil_date.hpp"
#include "canvas/calendar_scene.hpp"
#include "canvas/canvas_view.hpp"
#include "core/cmyk_palettes.hpp"
#include "datasets/dataset_service.hpp"
#include "document/calendar_table_generator.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"
#include "ui/commands.hpp"

#include <QHash>
#include <QMainWindow>
#include <QMap>
#include <QPair>
#include <QPixmap>
#include <QUndoStack>
#include <cstdint>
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
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTimer;
class QToolBar;
class QToolButton;
class QTreeWidget;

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
    QString activeCalSubPart() const { return activeCalSubPart_; }
    canvas::CalendarScene* scene() const { return scene_; }
    QGraphicsView* canvasView() const { return view_; }
    bool isFograLutLoaded() const { return fograLut_.isLoaded(); }
    bool isSoftProofEnabled() const { return softProofCmyk_; }
    void setSoftProofEnabled(bool enabled);
    void openCalendarTab();
    void applyPrintThemeByIndex(int idx, bool allPages);
    void triggerScriptConvert(const QString& mode) { convertSelectedTextScript(mode); }
    void triggerImageAspectCrop(double rw, double rh) { applyImageAspectCrop(rw, rh); }
    void applyRichTextSpan(const QString& objectId, int selStart, int selLen,
                           const QString& colorHex, double sizePt, int bold = -1, int italic = -1, int underline = -1);
    void setSelectedObjectRotationDeg(double deg);
    void setSelectedCalSubPartPosRot(const QString& align, double offXMm, double offYMm, double rotDeg);
    void applyTextToAllPages();
    void applyCharacterPreset(const QString& presetId);
    void setTextWarp(const QString& warp, double bendPct);
    void setTextBaselineShiftPt(double pt);
    void setTextHVScale(int hPct, int vPct);
    void toggleTextSmallCaps();
    void toggleTextSuperSub(int mode);
    void copySelectedTextStyle();
    void pasteSelectedTextStyle();
    void openInsertCalendarTableDialog(int64_t xUm = -1, int64_t yUm = -1, int64_t wUm = -1, int64_t hUm = -1);
    void insertCalendarTableOnCurrentPage(const document::CalendarTableOptions& opts, bool replaceSameTable = false);
    void explodeSelectedLegacyObject();
    void groupSelectedObjects();
    void ungroupSelectedObjects();
    void selectTableSubset(const QString& mode);
    void openCalendarDataTab() { openCalendarTab(); }
    void setSelectedTextMode(const QString& mode);
    void setSelectedWritingMode(const QString& mode);
    void setTextPathMode(const QString& mode, int offsetPct);
    bool fitSelectedTextToFrame();
    void saveSelectionAsTextStyle(const QString& styleName = "");
    void applyTextStyleById(const QString& styleId);
    void redefineSelectedTextStyle();
    void detachSelectedTextStyle();
    void openPreflightAuditDialog();
    void convertAllThabanScript(localization::LocaleId targetScript);
    void applyCalendarDataTabToAllPages(const QString& actionLabel = "Update Calendar Data",
                                        bool overrideMonthGrid = false);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setupMenus();
    void setupGuidedTools();
    void setupCanvasTyping();
    void welcome();
    void guidedNew();
    void createProject(document::BlankDocumentOptions bo, calendar::WeekRules rules, int year, int month, bool photo);
    void rememberProject();
    void updateCaption();
    void editEvent(QString date = {});
    void applyDesign();
    void movePage(int delta);
    void adjustLayout(int requestedMonths=0);
    void openKeyboard();
    void setupStudioActions(QMenu* menu);
    void photoManager();
    void assetLibrary();
    void placeAsset(const QString& id, int64_t x, int64_t y);
    void replaceColours();
    void editCurve();
    void versions();
    void productionCheck();
    void businessTemplate();
    void brandKit();
    void gridPresets();
    void fillEmptyPhotos();
    void eventList();
    void designLibrary();
    void pageSelectionExport();
    void reviewCalendar();
    void languageSettings();
    void fixDatePositions();
    void updatePhotos();
    void changeBackground();
    void showSelectionTools();
    QAction* photosAction_=nullptr;
    QToolBar* floatingTools_=nullptr;
    bool protectDates_=false;
    void lockCalendar(bool lock);
    std::map<std::string,std::string> recurringEvents() const;
    void simpleExport();
    void jumpToIssue(QString location, QString code, bool fix);
    void restoreDates();
    void fitPageLabels(bool allPages);
    void saveCaption(document::DocObject& obj);
    void syncMasterText(const document::DocObject& obj);
    void setBeginner(bool beginner);
    void proposeSpacing();
    bool beginner_ = false;
    bool reflow_ = false;
    QToolBar* guideBar_ = nullptr;
    void setupToolRail();
    void setupOptionsBar();
    void setupDocks();
    void refreshCanvas();
    void refreshPagesList();
    void refreshLayersList();
    void syncPropertiesPanel(const QString& objectId);
    void syncContextBar(const document::DocObject* obj, int selCount);
    void syncSwatchButton(QPushButton* btn, const document::Color& c);
    bool activeTextSubSelection(QString& oidOut, int& selStartOut, int& selLenOut, int& totalLenOut, bool& fromPropBoxOut);
    void applyFillColorToSelected(const document::Color& c);
    void pickColorForSelected();
    void toggleShapeFill(bool hasFill);
    void toggleShapeStroke(bool hasStroke);
    void pickShapeStrokeColor();
    void setShapeStrokeWidthMm(double mm);
    void populateSelectMenu(QMenu* menu);
    void generateTablesAcrossAllPages();
    void refreshTableDataPreserveStyles();
    document::CalendarTableOptions currentTableTabOptions() const;
    void pickCalPartColor(bool secondary);
    void pickCalHeaderAccentColor();
    void setCalPartAlign(const QString& align);
    void resetCalSubPartPosRot();
    void applyCalTypographyToAllPages();
    void convertSelectedTextScript(const QString& mode);
    void convertAllPageTextScripts();
    void toggleSoftProofCmyk();
    void applyPrintTheme(const color::PrintPalette& pal, bool allPages);
    void exportCurrentPrintThemeAse();
    void refreshPrintThemePreview();
    void applyImageAspectCrop(double ratioW, double ratioH);
    void resetImageAdjustments();
    void loadFogra39Lut();
    void applyTextMetaKey(const std::string& key, const std::string& val, const QString& label);
    void setActiveTextSizePt(double pt);
    void setActiveFontFamily(const QString& fam);
    void setActiveCalPartSizePt(double pt);
    void populateCalPartCombo(QComboBox* cb, bool isLegend);
    void syncCalTypographyControls(const document::DocObject* obj);
    void regenerateCalendarFromInspector();
    void loadBundledManipur2027Datasets();
    void pushDocMutation(const QString& label, DocumentLayoutSnapshot beforeState);
    void insertObject(document::ObjectKind kind, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm, const QString& initial = {});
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
    void toggleTextUnderline();
    void toggleTextStrike();
    void toggleTextUppercase();
    void setTextAlign(const QString& align);
    void setTextVAlign(const QString& vAlign);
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
    std::vector<document::DocObject*> findSelectedObjects();

    document::Document doc_;
    calendar::CalendarModel calendar_;
    std::vector<calendar::HolidayEntry> holidays_;
    std::vector<calendar::LunarEntry> thaban_;
    std::vector<document::DocObject> clipboardObjects_;
    std::map<std::string,std::string> clipboardAssets_;
    datasets::DatasetService db_;
    localization::Dictionary dict_;
    localization::NumeralScript numeralScript_ = localization::NumeralScript::Latin;
    localization::LocaleId thabanScript_ = localization::LocaleId::MniMtei;

    size_t currentPageIndex_ = 0;
    QString currentFilePath_;
    QString recoveryPath_;
    std::string savedDigest_;
    void captureSettings();
    DocumentLayoutSnapshot captureCalendarState();
    void updateCalendar(const QString& label, bool overrideMonthGrid, bool contentOnly,
                        std::function<void()> prepare = {}, const std::string& eventDate = {});
    std::string projectDigest();
    bool confirmReplacement();
    void resetRecovery();
    bool darkTheme_ = true;
    bool updatingProps_ = false;
    bool sliderDragging_ = false;
    bool panelsHidden_ = false;
    bool showRulers_ = true;
    DocumentLayoutSnapshot sliderBeforeSnap_;

    // Defaults applied when creating new Text boxes (also editable when Type tool active with no selection)
    QString defaultTextFont_ = "Noto Sans";
    int defaultTextSizePt_ = 18;
    bool defaultTextBold_ = false;
    bool defaultTextItalic_ = false;
    bool defaultTextUnderline_ = false;
    bool defaultTextUpper_ = false;
    QString defaultTextAlign_ = "left";
    document::Color defaultTextColor_{document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};

    // Active sub-part when a CalendarGrid or Legend is selected
    QString activeCalSubPart_ = "monthTitle";
    void commitPropertyText();
    QTimer* propTextTimer_ = nullptr;

    QUndoStack undoStack_;
    canvas::CalendarScene* scene_ = nullptr;
    canvas::CanvasView* view_ = nullptr;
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
    bool showAdjacentDates_ = false;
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
    // Context 1: Text (or Type tool defaults)
    QComboBox* ctxFont_ = nullptr;
    QComboBox* ctxFontSize_ = nullptr;
    QToolButton* ctxBold_ = nullptr;
    QToolButton* ctxItalic_ = nullptr;
    QToolButton* ctxUnderline_ = nullptr;
    QToolButton* ctxUpper_ = nullptr;
    QToolButton* ctxAlignL_ = nullptr;
    QToolButton* ctxAlignC_ = nullptr;
    QToolButton* ctxAlignR_ = nullptr;
    QToolButton* ctxAlignJ_ = nullptr;
    QPushButton* ctxTextColor_ = nullptr;
    QDoubleSpinBox* ctxTextRot_ = nullptr;
    QComboBox* ctxWarp_ = nullptr;
    QToolButton* ctxOutline_ = nullptr;
    QToolButton* ctxShadow_ = nullptr;
    QLabel* ctxTextCountLbl_ = nullptr;
    QToolButton* ctxTextSelectBtn_ = nullptr;
    // Context 2: Image
    QToolButton* ctxCropBtn_ = nullptr;
    QComboBox* ctxClipShape_ = nullptr;
    QComboBox* ctxGradMode_ = nullptr;
    QSpinBox* ctxImgOpacity_ = nullptr;
    // Context 3: Shape
    QCheckBox* ctxShapeFillChk_ = nullptr;
    QPushButton* ctxShapeColor_ = nullptr;
    QCheckBox* ctxShapeStrokeChk_ = nullptr;
    QPushButton* ctxShapeStrokeColor_ = nullptr;
    QDoubleSpinBox* ctxShapeStrokeWidth_ = nullptr;
    QComboBox* ctxShapeVariant_ = nullptr;
    QSpinBox* ctxShapeOpacity_ = nullptr;
    QToolButton* ctxShapeLock_ = nullptr;
    QLabel* ctxShapeCountLbl_ = nullptr;
    QToolButton* ctxShapeSelectBtn_ = nullptr;
    // Context 4: Calendar / Legend (legacy)
    QComboBox* ctxCalPart_ = nullptr;
    QComboBox* ctxCalFont_ = nullptr;
    QComboBox* ctxCalFontSize_ = nullptr;
    QToolButton* ctxCalBold_ = nullptr;
    QToolButton* ctxCalItalic_ = nullptr;
    QPushButton* ctxCalPartColor_ = nullptr;
    QPushButton* ctxCalColor_ = nullptr;
    QCheckBox* ctxCalHol_ = nullptr;
    QCheckBox* ctxCalThaban_ = nullptr;
    QCheckBox* ctxCalBiling_ = nullptr;

    // Right dock — contextual Properties cards
    QListWidget* pagesList_ = nullptr;
    QComboBox* pageJump_ = nullptr;
    QToolButton* previousPage_ = nullptr;
    QToolButton* nextPage_ = nullptr;
    QTreeWidget* layersTree_ = nullptr;
    QLineEdit* layerFilterEdit_ = nullptr;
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
    QLabel* propTextContentLbl_ = nullptr;
    QPlainTextEdit* propText_ = nullptr;
    QComboBox* propFont_ = nullptr;
    QComboBox* propFontSize_ = nullptr;
    QSlider* propFontSizeSlider_ = nullptr;
    QToolButton* propBoldBtn_ = nullptr;
    QToolButton* propItalicBtn_ = nullptr;
    QToolButton* propUnderlineBtn_ = nullptr;
    QToolButton* propStrikeBtn_ = nullptr;
    QToolButton* propUpperBtn_ = nullptr;
    QToolButton* propSmallCapsBtn_ = nullptr;
    QToolButton* propSuperBtn_ = nullptr;
    QToolButton* propSubBtn_ = nullptr;
    QComboBox* propAlign_ = nullptr;
    QToolButton* propVAlignT_ = nullptr;
    QToolButton* propVAlignM_ = nullptr;
    QToolButton* propVAlignB_ = nullptr;
    QSpinBox* propTracking_ = nullptr;
    QSpinBox* propLineHeight_ = nullptr;
    QDoubleSpinBox* propBaseline_ = nullptr;
    QSpinBox* propHScale_ = nullptr;
    QSpinBox* propVScale_ = nullptr;
    QDoubleSpinBox* propTextPad_ = nullptr;
    QComboBox* propWarpMode_ = nullptr;
    QDoubleSpinBox* propWarpBend_ = nullptr;
    QCheckBox* propTextOutline_ = nullptr;
    QPushButton* propStrokeColorBtn_ = nullptr;
    QDoubleSpinBox* propStrokeWidth_ = nullptr;
    QCheckBox* propTextShadow_ = nullptr;
    QPushButton* propShadowColorBtn_ = nullptr;
    QDoubleSpinBox* propShadowOffset_ = nullptr;
    QCheckBox* propTextBg_ = nullptr;
    QPushButton* propTextBgColorBtn_ = nullptr;
    QPushButton* propTextColorBtn_ = nullptr;
    QComboBox* propTextStyleCombo_ = nullptr;
    QToolButton* propPointModeBtn_ = nullptr;
    QToolButton* propParaModeBtn_ = nullptr;
    QToolButton* propHorizBtn_ = nullptr;
    QToolButton* propVertBtn_ = nullptr;
    QComboBox* propTextPathMode_ = nullptr;
    QSpinBox* propTextPathOffset_ = nullptr;
    QCheckBox* propKOnlyBlack_ = nullptr;
    QDoubleSpinBox* propTxtX_ = nullptr;
    QDoubleSpinBox* propTxtY_ = nullptr;
    QDoubleSpinBox* propTxtRot_ = nullptr;
    void refreshTextStyleCombo(const document::DocObject* obj = nullptr);
    void expandPointTextBounds(document::DocObject& obj);
    bool hasCopiedTextStyle_ = false;
    std::string copiedFontFamily_;
    document::Color copiedTextFill_{document::ColorSpace::RGB, 0, 0, 0, 0, "", 15, 23, 42, 1.0};
    std::map<std::string, std::string> copiedTextMeta_;

    // Shape card controls
    QCheckBox* propShapeFillChk_ = nullptr;
    QPushButton* propShapeColorBtn_ = nullptr;
    QCheckBox* propShapeStrokeChk_ = nullptr;
    QPushButton* propShapeStrokeColorBtn_ = nullptr;
    QDoubleSpinBox* propShapeStrokeWidth_ = nullptr;
    QLabel* propShapeVariantLbl_ = nullptr;
    QComboBox* propShapeVariant_ = nullptr;
    QLabel* propCornerRadLbl_ = nullptr;
    QDoubleSpinBox* propCornerRadius_ = nullptr;

    // Calendar / Legend typography card controls (legacy)
    QComboBox* propCalPart_ = nullptr;
    QComboBox* propCalFont_ = nullptr;
    QComboBox* propCalFontSize_ = nullptr;
    QSlider* propCalFontSizeSlider_ = nullptr;
    QToolButton* propCalBoldBtn_ = nullptr;
    QToolButton* propCalItalicBtn_ = nullptr;
    QToolButton* propCalAlignL_ = nullptr;
    QToolButton* propCalAlignC_ = nullptr;
    QToolButton* propCalAlignR_ = nullptr;
    QDoubleSpinBox* propCalOffX_ = nullptr;
    QDoubleSpinBox* propCalOffY_ = nullptr;
    QDoubleSpinBox* propCalRot_ = nullptr;
    QPushButton* propCalPartColorBtn_ = nullptr;
    QLabel* propCalSunColorLbl_ = nullptr;
    QPushButton* propCalSunColorBtn_ = nullptr;
    QPushButton* propCalColorBtn_ = nullptr;

    // Image card controls
    QComboBox* propClipShape_ = nullptr;
    QComboBox* imgGradMode_ = nullptr;
    QSlider* imgGradStrengthSlider_ = nullptr;
    QLabel* imgGradStrengthLbl_ = nullptr;
    QComboBox* imgPreset_ = nullptr;
    QSlider* imgSatSlider_ = nullptr;
    QLabel* imgSatLbl_ = nullptr;
    QSlider* imgStraightenSlider_ = nullptr;
    QLabel* imgStraightenLbl_ = nullptr;
    QToolButton* imgFlipHBtn_ = nullptr;
    QToolButton* imgFlipVBtn_ = nullptr;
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

    // Calendar Data tab controls (live across all pages)
    void syncCalendarDataTabControls();
    QSpinBox* calYear_ = nullptr;
    QComboBox* calStartMonth_ = nullptr;
    QSpinBox* calCount_ = nullptr;
    QComboBox* calWeekStart_ = nullptr;
    QComboBox* calNumeral_ = nullptr;
    QComboBox* calThabanScript_ = nullptr;
    QToolButton* calThabanMteiBtn_ = nullptr;
    QToolButton* calThabanBengBtn_ = nullptr;
    QToolButton* calThabanEnBtn_ = nullptr;
    QCheckBox* calFixed6_ = nullptr;
    QCheckBox* calCompact5_ = nullptr;
    QCheckBox* calBilingualDow_ = nullptr;
    QCheckBox* calIso_ = nullptr;
    QCheckBox* calShowHol_ = nullptr;
    QCheckBox* calShowThaban_ = nullptr;
    QCheckBox* calShowAdjacent_ = nullptr;
    QComboBox* tblGridMode_ = nullptr;
    QComboBox* tblLayout_ = nullptr;
    QComboBox* tblDateSize_ = nullptr;
    QComboBox* tblThabanPos_ = nullptr;
    QComboBox* tblHolidayPos_ = nullptr;
    QCheckBox* tblChkMonthTitle_ = nullptr;
    QCheckBox* tblChkBilingMonth_ = nullptr;
    QCheckBox* tblChkWeekday_ = nullptr;
    QCheckBox* tblChkDateNum_ = nullptr;
    QCheckBox* tblChkCellBoxes_ = nullptr;
    QCheckBox* tblChkLegend_ = nullptr;
    QLabel* calHolCountLbl_ = nullptr;
    QLabel* calThabanCountLbl_ = nullptr;

    // Debounced & signature-cached page thumbnails
    QTimer* pageThumbTimer_ = nullptr;
    QHash<QString, QPair<uint64_t, QPixmap>> pageThumbCache_;

    // CMYK Soft-Proof & Canvas Print Swatches
    color::Fogra39Lut fograLut_;
    bool softProofCmyk_ = false;
    QAction* softProofAct_ = nullptr;
    QCheckBox* gdSoftProofChk_ = nullptr;
    QComboBox* themeGroup_ = nullptr;
    QComboBox* themePalette_ = nullptr;
    std::array<QLabel*, 6> themeSwatchChips_{};
    QLabel* themeContrastLbl_ = nullptr;
    std::vector<color::PrintPalette> currentThemePalettes_;

    // Canvas/Guides tab controls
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
