#pragma once

#include "batch/batch_service.hpp"
#include "calendar/civil_date.hpp"
#include "datasets/dataset_service.hpp"
#include "document/document_model.hpp"
#include "document/template_factory.hpp"
#include "export/svg_exporter.hpp"
#include "localization/locale.hpp"

#include <QDialog>
#include <QString>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QTableWidget;

namespace omega::ui {

class NewProjectDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewProjectDialog(QWidget* parent = nullptr);

    QString selectedTemplateId() const;
    QString projectTitle() const;
    QString companyName() const;
    QString contactLine() const;
    int startYear() const;
    int startMonth() const;
    int monthCount() const;
    document::PageConfig pageConfig() const;
    calendar::WeekStart weekStart() const;
    localization::NumeralScript numeralScript() const;

private:
    QComboBox* categoryCombo_ = nullptr;
    QListWidget* templateList_ = nullptr;
    QLabel* descLabel_ = nullptr;
    QLineEdit* titleEdit_ = nullptr;
    QLineEdit* companyEdit_ = nullptr;
    QLineEdit* contactEdit_ = nullptr;
    QSpinBox* yearSpin_ = nullptr;
    QSpinBox* startMonthSpin_ = nullptr;
    QComboBox* calPagesCombo_ = nullptr;
    QCheckBox* coverChk_ = nullptr;
    QCheckBox* backCoverChk_ = nullptr;
    QCheckBox* plannerChk_ = nullptr;
    QLabel* pageSummaryLabel_ = nullptr;
    QComboBox* weekStartCombo_ = nullptr;
    QComboBox* numeralCombo_ = nullptr;
    std::vector<document::TemplateInfo> templates_;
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

private:
    void runPreflight();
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
    BatchDialog(const document::Document* doc, const calendar::CalendarModel* calendar, QWidget* parent = nullptr);

private:
    void loadClientsCsv();
    void runDryMerge();
    void exportBatchPdfs();

    const document::Document* doc_ = nullptr;
    const calendar::CalendarModel* calendar_ = nullptr;
    std::vector<omega::batch::ClientVariant> clients_;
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

private:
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

} // namespace omega::ui
