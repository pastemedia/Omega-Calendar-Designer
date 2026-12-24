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
class QDoubleSpinBox;
class QGraphicsView;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;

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
    bool saveOcal(const QString& path = "");
    bool loadOcal(const QString& path = "");
    void exportCurrentSvg(const QString& path);
    void toggleDarkTheme();
    void fitPage();

    // Public helpers for automated offscreen screenshot & verification tests
    const document::Document& document() const { return doc_; }
    const calendar::CalendarModel& calendar() const { return calendar_; }
    size_t currentPageIndex() const { return currentPageIndex_; }

protected:
    void showEvent(QShowEvent* event) override;

private:
    void setupMenus();
    void setupToolbar();
    void setupDocks();
    void refreshCanvas();
    void refreshPagesList();
    void refreshLayersList();
    void syncPropertiesPanel(const QString& objectId);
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
    datasets::DatasetService db_;
    localization::Dictionary dict_;
    localization::NumeralScript numeralScript_ = localization::NumeralScript::Latin;
    localization::LocaleId thabanScript_ = localization::LocaleId::MniMtei;

    size_t currentPageIndex_ = 0;
    QString currentFilePath_;
    bool darkTheme_ = true;
    bool updatingProps_ = false;

    QUndoStack undoStack_;
    canvas::CalendarScene* scene_ = nullptr;
    QGraphicsView* view_ = nullptr;
    QWidget* hRuler_ = nullptr;
    QWidget* vRuler_ = nullptr;

    // View & guide toggles
    bool showBleed_ = true;
    bool showSafe_ = true;
    bool showBinding_ = true;
    bool showGrid_ = true;
    double gridStepMm_ = 10.0;
    int guideColumns_ = 3;
    int guideRows_ = 0;
    double guideGutterMm_ = 4.0;
    bool showCenterGuides_ = true;
    bool showHolidays_ = true;
    bool showThaban_ = true;
    bool showIsoWeeks_ = false;
    bool bilingualWeekdays_ = true;
    bool compactFiveRowWrap_ = false;
    localization::LocaleId secondaryWeekdayLocale_ = localization::LocaleId::MniBeng;

    // Dock widgets
    QListWidget* pagesList_ = nullptr;
    QListWidget* layersList_ = nullptr;
    QLabel* selLabel_ = nullptr;
    QDoubleSpinBox* propX_ = nullptr;
    QDoubleSpinBox* propY_ = nullptr;
    QDoubleSpinBox* propW_ = nullptr;
    QDoubleSpinBox* propH_ = nullptr;
    QLineEdit* propText_ = nullptr;
    QComboBox* propFont_ = nullptr;
    QSpinBox* propFontSize_ = nullptr;
    QDoubleSpinBox* propRotation_ = nullptr;
    QCheckBox* propBold_ = nullptr;
    QCheckBox* propItalic_ = nullptr;
    QComboBox* propAlign_ = nullptr;
    QSpinBox* propTracking_ = nullptr;
    QDoubleSpinBox* propOpacity_ = nullptr;
    QCheckBox* propLock_ = nullptr;
    QComboBox* propClipShape_ = nullptr;
    QComboBox* propShapeVariant_ = nullptr;
    QCheckBox* propTextOutline_ = nullptr;
    QCheckBox* propTextShadow_ = nullptr;
    QMap<int, QAction*> toolActions_;

    // Image editing controls
    QComboBox* imgGradMode_ = nullptr;
    QSpinBox* imgGradStrength_ = nullptr;
    QSpinBox* imgCropL_ = nullptr;
    QSpinBox* imgCropT_ = nullptr;
    QSpinBox* imgCropR_ = nullptr;
    QSpinBox* imgCropB_ = nullptr;
    QSpinBox* imgBright_ = nullptr;
    QSpinBox* imgContrast_ = nullptr;
    QCheckBox* imgGray_ = nullptr;

    // Calendar inspector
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
};

} // namespace omega::ui
