#pragma once

#include "batch/batch_service.hpp"
#include "calendar/civil_date.hpp"
#include "datasets/dataset_service.hpp"
#include "document/calendar_table_generator.hpp"
#include "document/document_model.hpp"
#include "document/template_factory.hpp"
#include "export/svg_exporter.hpp"
#include "localization/locale.hpp"

#include <QDialog>
#include <QString>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace omega::ui {

class NewProjectDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewProjectDialog(
        QWidget* parent = nullptr,
        size_t activeHolidayCount = 0,
        size_t activeThabanCount = 0
    );

    document::BlankDocumentOptions blankDocumentOptions() const;
    int startYear() const;
    int startMonth() const;
    calendar::WeekStart weekStart() const;
    bool fixedSixRows() const;
    bool compactFiveRowWrap() const;

    void setRecords(const std::vector<calendar::HolidayEntry>& h,const std::vector<calendar::LunarEntry>& t) {
        holidays_ = h;
        lunar_ = t;
        refreshDatasetStatus();
    }
    bool loadHolidayCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut = nullptr);
    bool loadThabanCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut = nullptr);
    bool hasCustomHolidayCsv() const { return hasCustomHolidays_; }
    const datasets::ImportReport& customHolidayReport() const { return customHolidayRep_; }
    bool hasCustomThabanCsv() const { return hasCustomThaban_; }
    const datasets::ImportReport& customThabanReport() const { return customThabanRep_; }

    // Compatibility getters
    QString selectedTemplateId() const;
    QString projectTitle() const;
    QString companyName() const;
    QString contactLine() const;
    int monthCount() const;
    document::PageConfig pageConfig() const;
    localization::NumeralScript numeralScript() const;

private:
    void browseHolidayCsv();
    void browseThabanCsv();
    void refreshDatasetStatus();

    std::vector<calendar::HolidayEntry> holidays_;
    std::vector<calendar::LunarEntry> lunar_;
    size_t activeHolCount_ = 0;
    size_t activeThabanCount_ = 0;
    bool hasCustomHolidays_ = false;
    bool hasCustomThaban_ = false;
    datasets::ImportReport customHolidayRep_;
    datasets::ImportReport customThabanRep_;

    QListWidget* presetList_ = nullptr;
    QDoubleSpinBox* widthMmSpin_ = nullptr;
    QDoubleSpinBox* heightMmSpin_ = nullptr;
    QDoubleSpinBox* bleedMmSpin_ = nullptr;
    QDoubleSpinBox* safeMmSpin_ = nullptr;
    QComboBox* orientCombo_ = nullptr;
    QLineEdit* titleEdit_ = nullptr;
    QComboBox* calPagesCombo_ = nullptr;
    QCheckBox* coverChk_ = nullptr;
    QCheckBox* backCoverChk_ = nullptr;
    QCheckBox* autoInsertChk_ = nullptr;
    QSpinBox* yearSpin_ = nullptr;
    QComboBox* startMonthSpin_ = nullptr;
    QComboBox* weekStartCombo_ = nullptr;
    QComboBox* numeralCombo_ = nullptr;
    QComboBox* thabanScriptCombo_ = nullptr;
    QComboBox* gridModeCombo_ = nullptr;
    QComboBox* thabanPosCombo_ = nullptr;
    QComboBox* holidayPosCombo_ = nullptr;
    QCheckBox* chkHolidays_ = nullptr;
    QCheckBox* chkThaban_ = nullptr;
    QCheckBox* chkLegend_ = nullptr;
    QPushButton* holCsvBtn_ = nullptr;
    QPushButton* thabanCsvBtn_ = nullptr;
    QLabel* datasetStatusLbl_ = nullptr;
    QLabel* pageSummaryLabel_ = nullptr;
};

class DatasetManagerDialog : public QDialog {
    Q_OBJECT
public:
    DatasetManagerDialog(
        datasets::DatasetKind kind,
        int year,
        datasets::DatasetService* db,
        QWidget* parent = nullptr
    );

    bool hasApprovedData() const { return approved_; }
    const datasets::ImportReport& report() const { return report_; }
    QString approvedReviewer() const { return reviewer_; }

private:
    void browseCsv();
    void loadCsvBytes(const std::string& bytes, const QString& sourceName);
    void populateTable();
    void approveAndApply();

    datasets::DatasetKind kind_;
    int year_;
    datasets::DatasetService* db_ = nullptr;
    datasets::ImportReport report_;
    QLabel* statusLabel_ = nullptr;
    QTableWidget* table_ = nullptr;
    QTableWidget* findingsTable_ = nullptr;
    QLineEdit* reviewerEdit_ = nullptr;
    QLineEdit* mapLabelEdit_ = nullptr;
    bool approved_ = false;
    QString reviewer_;
};

class PrintStudioDialog : public QDialog {
    Q_OBJECT
public:
    PrintStudioDialog(
        document::Document* doc,
        const calendar::CalendarModel* calendar,
        size_t currentPageIndex,
        const export_engine::SvgExportOptions& baseOpts,
        QWidget* parent = nullptr
    );

    QString issueLocation, issueCode;
    bool fixIssue = false;
private:
    void runPreflight();
    bool productionReady();
    std::string proofDigest() const;
    void exportPdf();
    void exportCmykPdf();
    void exportImposedPdf();
    void exportSvg();
    void exportPngProof();
    void lockApproval();
    export_engine::SvgExportOptions currentOptions() const;

    document::Document* doc_ = nullptr;
    const calendar::CalendarModel* calendar_ = nullptr;
    size_t currentPageIndex_ = 0;
    export_engine::SvgExportOptions baseOpts_;

    QTableWidget* preflightTable_ = nullptr;
    QLabel* preflightSummary_ = nullptr;
    QCheckBox* bleedChk_ = nullptr;
    QCheckBox* cropChk_ = nullptr;
    QCheckBox* regChk_ = nullptr;
    QCheckBox* colorBarChk_ = nullptr;
    QCheckBox* bindingChk_ = nullptr;
    QComboBox* stockCombo_ = nullptr;
    QCheckBox* duplexChk_ = nullptr;
    QLineEdit* approverEdit_ = nullptr;
    QLabel* approvalLabel_ = nullptr;
};

class BatchDialog : public QDialog {
    Q_OBJECT
public:
    BatchDialog(const document::Document* doc, const calendar::CalendarModel* calendar,
                const export_engine::SvgExportOptions& options, QWidget* parent = nullptr);

private:
    void loadClientsCsv();
    void runDryMerge();
    void exportBatchPdfs();

    const document::Document* doc_ = nullptr;
    const calendar::CalendarModel* calendar_ = nullptr;
    std::vector<omega::batch::ClientVariant> clients_;
    QString csvDirectory_;
    export_engine::SvgExportOptions options_;
    batch::BatchReport processClients(const QString& directory) const;
    QTableWidget* table_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
};

class LanguageDialog : public QDialog {
    Q_OBJECT
public:
    LanguageDialog(
        localization::Dictionary* dict,
        localization::NumeralScript script,
        QWidget* parent = nullptr
    );

    localization::NumeralScript numerals() const { return script_; }

private:
    localization::NumeralScript script_ = localization::NumeralScript::Latin;
    localization::Dictionary* dict_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* previewLabel_ = nullptr;
};

class PrintProofDialog : public QDialog {
    Q_OBJECT
public:
    PrintProofDialog(
        const document::Document* doc,
        const calendar::CalendarModel* calendar,
        size_t initialPageIndex,
        const export_engine::SvgExportOptions& baseOpts,
        QWidget* parent = nullptr
    );

private:
    void resizeEvent(QResizeEvent* event) override;
    bool refitPending_ = false;
    void renderProof();
    void exportPdf();
    void exportCmykPdf();
    export_engine::SvgExportOptions currentOptions() const;

    const document::Document* doc_ = nullptr;
    const calendar::CalendarModel* calendar_ = nullptr;
    size_t pageIndex_ = 0;
    export_engine::SvgExportOptions baseOpts_;

    QComboBox* pageCombo_ = nullptr;
    QComboBox* zoomCombo_ = nullptr;
    QCheckBox* bleedCropChk_ = nullptr;
    QCheckBox* regColorChk_ = nullptr;
    QCheckBox* bindingFoldChk_ = nullptr;
    QCheckBox* spreadChk_ = nullptr;
    QLabel* previewLabel_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
};

class ShortcutsDialog : public QDialog {
    Q_OBJECT
public:
    explicit ShortcutsDialog(QWidget* parent = nullptr);

private:
    QLineEdit* searchEdit_ = nullptr;
    QTableWidget* table_ = nullptr;
};

class InsertCalendarTableDialog : public QDialog {
    Q_OBJECT
public:
    explicit InsertCalendarTableDialog(
        int defaultYear = 2027,
        int defaultStartMonth = 1,
        int defaultMonthCount = 1,
        QWidget* parent = nullptr,
        size_t activeHolidayCount = 0,
        size_t activeThabanCount = 0
    );

    document::CalendarTableOptions tableOptions() const;
    int startYear() const;
    int startMonth() const;
    calendar::WeekStart weekStart() const;
    bool fixedSixRows() const;
    bool compactFiveRowWrap() const;
    bool applyAllPages() const;

    void setRecords(const std::vector<calendar::HolidayEntry>& h,const std::vector<calendar::LunarEntry>& t) {
        holidays_ = h;
        lunar_ = t;
        refreshDatasetStatus();
    }
    bool loadHolidayCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut = nullptr);
    bool loadThabanCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut = nullptr);
    bool hasCustomHolidayCsv() const { return hasCustomHolidays_; }
    const datasets::ImportReport& customHolidayReport() const { return customHolidayRep_; }
    bool hasCustomThabanCsv() const { return hasCustomThaban_; }
    const datasets::ImportReport& customThabanReport() const { return customThabanRep_; }

private:
    void browseHolidayCsv();
    void browseThabanCsv();
    void refreshDatasetStatus();

    std::vector<calendar::HolidayEntry> holidays_;
    std::vector<calendar::LunarEntry> lunar_;
    size_t activeHolCount_ = 0;
    size_t activeThabanCount_ = 0;
    bool hasCustomHolidays_ = false;
    bool hasCustomThaban_ = false;
    datasets::ImportReport customHolidayRep_;
    datasets::ImportReport customThabanRep_;

    QSpinBox* yearSpin_ = nullptr;
    QComboBox* startMonthSpin_ = nullptr;
    QComboBox* monthCountCombo_ = nullptr;
    QComboBox* layoutCombo_ = nullptr;
    QComboBox* weekStartCombo_ = nullptr;
    QComboBox* rowModeCombo_ = nullptr;
    QComboBox* numeralCombo_ = nullptr;
    QComboBox* thabanScriptCombo_ = nullptr;
    QComboBox* gridModeCombo_ = nullptr;
    QComboBox* dateSizeCombo_ = nullptr;
    QComboBox* thabanPosCombo_ = nullptr;
    QComboBox* holidayPosCombo_ = nullptr;
    QComboBox* targetCombo_ = nullptr;

    QCheckBox* chkMonthTitle_ = nullptr;
    QCheckBox* chkBilingMonth_ = nullptr;
    QCheckBox* chkWeekdayRow_ = nullptr;
    QCheckBox* chkBilingWeekdays_ = nullptr;
    QCheckBox* chkDateNumbers_ = nullptr;
    QCheckBox* chkCellBoxes_ = nullptr;
    QCheckBox* chkHolidays_ = nullptr;
    QCheckBox* chkThaban_ = nullptr;
    QCheckBox* chkIsoWeeks_ = nullptr;
    QCheckBox* chkAdjacentDates_ = nullptr;
    QCheckBox* chkLegend_ = nullptr;
    QPushButton* holCsvBtn_ = nullptr;
    QPushButton* thabanCsvBtn_ = nullptr;
    QLabel* datasetStatusLbl_ = nullptr;
};

} // namespace omega::ui
