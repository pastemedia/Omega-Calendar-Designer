#include "ui/dialogs.hpp"

#include "batch/batch_service.hpp"
#include "core/sha256.hpp"
#include "export/cmyk_pdf_writer.hpp"
#include "export/pdf_exporter.hpp"
#include "imposition/imposition_service.hpp"
#include "preflight/preflight_service.hpp"
#include "ui/icons.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace omega::ui {

// ---------- NewProjectDialog ----------

NewProjectDialog::NewProjectDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("New Calendar Project — Omega Calendar Studio");
    resize(900, 580);
    templates_ = document::TemplateFactory::builtInTemplates();

    auto* main = new QHBoxLayout(this);

    auto* left = new QVBoxLayout();
    left->addWidget(new QLabel("<b>Choose a Template</b>", this));
    categoryCombo_ = new QComboBox(this);
    categoryCombo_->addItem(QString("All Templates (%1)").arg(templates_.size()), "all");
    categoryCombo_->addItem("Wall Monthly", "wall");
    categoryCombo_->addItem("Desk / Table Top", "desk");
    categoryCombo_->addItem("Annual DC / Demy Posters", "annual");
    categoryCombo_->addItem("Tall Slim Multi-Sheet", "quarterly");
    left->addWidget(categoryCombo_);

    templateList_ = new QListWidget(this);
    templateList_->setIconSize(QSize(86, 68));
    templateList_->setSpacing(4);
    left->addWidget(templateList_, 1);
    descLabel_ = new QLabel(this);
    descLabel_->setWordWrap(true);
    descLabel_->setStyleSheet("color: #94a3b8; font-size: 11px;");
    left->addWidget(descLabel_);
    main->addLayout(left, 4);

    auto* right = new QVBoxLayout();
    auto* form = new QFormLayout();
    titleEdit_ = new QLineEdit("2027 Commercial Calendar", this);
    companyEdit_ = new QLineEdit("Omega Offset Printers", this);
    contactEdit_ = new QLineEdit("Imphal, Manipur • www.omegaoffset.local", this);
    yearSpin_ = new QSpinBox(this);
    yearSpin_->setRange(1900, 2199);
    yearSpin_->setValue(2027);
    startMonthSpin_ = new QSpinBox(this);
    startMonthSpin_->setRange(1, 12);
    startMonthSpin_->setValue(1);
    calPagesCombo_ = new QComboBox(this);
    calPagesCombo_->addItem("1 page (12 months/sheet)", 1);
    calPagesCombo_->addItem("2 pages (6 months/sheet)", 2);
    calPagesCombo_->addItem("3 pages (4 months/sheet)", 3);
    calPagesCombo_->addItem("4 pages (3 months/sheet)", 4);
    calPagesCombo_->addItem("6 pages (2 months/sheet)", 6);
    calPagesCombo_->addItem("12 pages (1 month/sheet)", 12);
    calPagesCombo_->setCurrentIndex(5);

    coverChk_ = new QCheckBox("Front Cover Page (+1)", this);
    backCoverChk_ = new QCheckBox("Back Cover Page (+1)", this);
    plannerChk_ = new QCheckBox("Monthly Planner / Notes Pages (+1 per calendar page)", this);
    pageSummaryLabel_ = new QLabel(this);
    pageSummaryLabel_->setStyleSheet("color: #60a5fa; font-weight: 600;");

    weekStartCombo_ = new QComboBox(this);
    weekStartCombo_->addItems({"Sunday", "Monday"});
    numeralCombo_ = new QComboBox(this);
    numeralCombo_->addItems({"Latin (0-9)", "Meitei Mayek (꯰-꯹)", "Bengali (০-৯)", "Devanagari (०-९)"});

    form->addRow("Project Title:", titleEdit_);
    form->addRow("Company Name:", companyEdit_);
    form->addRow("Footer Contact:", contactEdit_);
    form->addRow("Start Year:", yearSpin_);
    form->addRow("Start Month:", startMonthSpin_);
    form->addRow("Calendar Pages:", calPagesCombo_);
    form->addRow("", coverChk_);
    form->addRow("", backCoverChk_);
    form->addRow("", plannerChk_);
    form->addRow("Total Output:", pageSummaryLabel_);
    form->addRow("Week Start:", weekStartCombo_);
    form->addRow("Numerals:", numeralCombo_);
    right->addLayout(form);
    right->addStretch(1);

    auto updateSummary = [this]() {
        int cal = calPagesCombo_->currentData().toInt();
        int covers = (coverChk_->isChecked() ? 1 : 0) + (backCoverChk_->isChecked() ? 1 : 0);
        int planners = plannerChk_->isChecked() ? cal : 0;
        int total = cal + covers + planners;
        pageSummaryLabel_->setText(
            QString("%1 page(s)  (%2 cal%3%4)")
                .arg(total)
                .arg(cal)
                .arg(planners > 0 ? QString(" + %1 planner").arg(planners) : "")
                .arg(covers > 0 ? QString(" + %1 cover").arg(covers) : "")
        );
    };
    connect(calPagesCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, updateSummary);
    connect(coverChk_, &QCheckBox::toggled, this, updateSummary);
    connect(backCoverChk_, &QCheckBox::toggled, this, updateSummary);
    connect(plannerChk_, &QCheckBox::toggled, this, updateSummary);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText("Create Project");
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    right->addWidget(buttons);
    main->addLayout(right, 3);

    auto updateDesc = [this, updateSummary]() {
        auto* cur = templateList_->currentItem();
        int idx = cur ? cur->data(Qt::UserRole).toInt() : -1;
        if (idx >= 0 && static_cast<size_t>(idx) < templates_.size()) {
            const auto& t = templates_[static_cast<size_t>(idx)];
            descLabel_->setText(
                QString("%1\nTrim: %2 × %3 mm • Default %4 calendar page(s)")
                    .arg(QString::fromStdString(t.description))
                    .arg(document::umToMm(t.trimWidthUm), 0, 'f', 1)
                    .arg(document::umToMm(t.trimHeightUm), 0, 'f', 1)
                    .arg(t.defaultMonths)
            );
            int targetIdx = calPagesCombo_->findData(t.defaultMonths);
            if (targetIdx >= 0) calPagesCombo_->setCurrentIndex(targetIdx);
            if (t.id == "desk-8x6-tent") {
                coverChk_->setChecked(true);
                backCoverChk_->setChecked(false);
                plannerChk_->setChecked(false);
            } else if (t.type == document::ProductType::Desk) {
                coverChk_->setChecked(true);
                backCoverChk_->setChecked(true);
                plannerChk_->setChecked(false);
            } else if (t.type == document::ProductType::Wall) {
                coverChk_->setChecked(true);
                backCoverChk_->setChecked(false);
                plannerChk_->setChecked(false);
            } else {
                coverChk_->setChecked(false);
                backCoverChk_->setChecked(false);
                plannerChk_->setChecked(false);
            }
            updateSummary();
        }
    };

    auto populateList = [this, updateDesc]() {
        QString cat = categoryCombo_->currentData().toString();
        templateList_->clear();
        for (size_t i = 0; i < templates_.size(); ++i) {
            const auto& t = templates_[i];
            bool match = (cat == "all") ||
                         (cat == "wall" && (t.type == document::ProductType::Wall || t.type == document::ProductType::Dual)) ||
                         (cat == "desk" && t.type == document::ProductType::Desk) ||
                         (cat == "annual" && t.type == document::ProductType::Annual) ||
                         (cat == "quarterly" && t.type == document::ProductType::Quarterly);
            if (!match) continue;
            QString dim = QString("%1 × %2 mm")
                              .arg(document::umToMm(t.trimWidthUm), 0, 'f', 0)
                              .arg(document::umToMm(t.trimHeightUm), 0, 'f', 0);
            auto* item = new QListWidgetItem(
                QIcon(renderTemplateThumbnail(t, 86, 68)),
                QString("%1\n%2  •  %3 sheet(s)").arg(QString::fromStdString(t.name), dim).arg(t.defaultMonths)
            );
            item->setData(Qt::UserRole, static_cast<int>(i));
            templateList_->addItem(item);
        }
        if (templateList_->count() > 0) templateList_->setCurrentRow(0);
        updateDesc();
    };

    connect(templateList_, &QListWidget::currentRowChanged, this, updateDesc);
    connect(categoryCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, populateList);
    populateList();
}

QString NewProjectDialog::selectedTemplateId() const {
    auto* cur = templateList_->currentItem();
    int idx = cur ? cur->data(Qt::UserRole).toInt() : -1;
    if (idx < 0 || static_cast<size_t>(idx) >= templates_.size()) return "wall-monthly-demy-placeholder";
    return QString::fromStdString(templates_[static_cast<size_t>(idx)].id);
}
QString NewProjectDialog::projectTitle() const { return titleEdit_->text(); }
QString NewProjectDialog::companyName() const { return companyEdit_->text(); }
QString NewProjectDialog::contactLine() const { return contactEdit_->text(); }
int NewProjectDialog::startYear() const { return yearSpin_->value(); }
int NewProjectDialog::startMonth() const { return startMonthSpin_->value(); }
int NewProjectDialog::monthCount() const { return 12; }
document::PageConfig NewProjectDialog::pageConfig() const {
    document::PageConfig cfg;
    cfg.calendarPages = calPagesCombo_->currentData().toInt();
    cfg.includeCover = coverChk_->isChecked();
    cfg.includeBackCover = backCoverChk_->isChecked();
    cfg.includePlannerPages = plannerChk_->isChecked();
    return cfg;
}
calendar::WeekStart NewProjectDialog::weekStart() const {
    return weekStartCombo_->currentIndex() == 1 ? calendar::WeekStart::Monday : calendar::WeekStart::Sunday;
}
localization::NumeralScript NewProjectDialog::numeralScript() const {
    return static_cast<localization::NumeralScript>(numeralCombo_->currentIndex());
}

// ---------- DatasetManagerDialog ----------

DatasetManagerDialog::DatasetManagerDialog(
    datasets::DatasetKind kind,
    int year,
    datasets::DatasetService* db,
    QWidget* parent
)
    : QDialog(parent), kind_(kind), year_(year), db_(db) {
    setWindowTitle(kind_ == datasets::DatasetKind::Holiday
                       ? QString("Holiday CSV Manager (%1)").arg(year_)
                       : QString("Manipuri Thaban CSV Manager (%1)").arg(year_));
    resize(820, 540);

    auto* layout = new QVBoxLayout(this);
    auto* topBar = new QHBoxLayout();
    auto* importBtn = new QPushButton("Import CSV File...", this);
    connect(importBtn, &QPushButton::clicked, this, &DatasetManagerDialog::browseCsv);
    topBar->addWidget(importBtn);

    if (kind_ == datasets::DatasetKind::Thaban) {
        topBar->addWidget(new QLabel("Minimal label column:", this));
        mapLabelEdit_ = new QLineEdit("thaban", this);
        mapLabelEdit_->setMaximumWidth(120);
        topBar->addWidget(mapLabelEdit_);
    }

    statusLabel_ = new QLabel("No CSV loaded yet. Import a UTF-8 CSV to validate and approve.", this);
    topBar->addWidget(statusLabel_, 1);
    layout->addLayout(topBar);

    auto* tabs = new QTabWidget(this);
    table_ = new QTableWidget(this);
    table_->setAlternatingRowColors(true);
    tabs->addTab(table_, "Parsed Entries");

    findingsTable_ = new QTableWidget(this);
    findingsTable_->setColumnCount(4);
    findingsTable_->setHorizontalHeaderLabels({"Line", "Severity", "Code", "Message"});
    findingsTable_->horizontalHeader()->setStretchLastSection(true);
    tabs->addTab(findingsTable_, "Validation Findings");
    layout->addWidget(tabs, 1);

    auto* bottom = new QHBoxLayout();
    bottom->addWidget(new QLabel("Reviewer:", this));
    reviewerEdit_ = new QLineEdit("Operator", this);
    reviewerEdit_->setMaximumWidth(180);
    bottom->addWidget(reviewerEdit_);
    bottom->addStretch(1);

    auto* approveBtn = new QPushButton("Approve & Attach to Calendar", this);
    connect(approveBtn, &QPushButton::clicked, this, &DatasetManagerDialog::approveAndApply);
    bottom->addWidget(approveBtn);

    auto* closeBtn = new QPushButton("Close", this);
    closeBtn->setObjectName("secondaryBtn");
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    bottom->addWidget(closeBtn);
    layout->addLayout(bottom);
}

void DatasetManagerDialog::browseCsv() {
    QString path = QFileDialog::getOpenFileName(this, "Select CSV File", "", "CSV Files (*.csv);;All Files (*)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import Error", "Could not open file: " + path);
        return;
    }
    QByteArray bytes = f.readAll();
    loadCsvBytes(std::string(bytes.constData(), static_cast<size_t>(bytes.size())), path);
}

void DatasetManagerDialog::loadCsvBytes(const std::string& bytes, const QString& sourceName) {
    datasets::ColumnMap map;
    if (kind_ == datasets::DatasetKind::Thaban && mapLabelEdit_ && !mapLabelEdit_->text().trimmed().isEmpty()) {
        map.canonicalToSource["raw_label"] = mapLabelEdit_->text().trimmed().toStdString();
    }
    report_ = datasets::DatasetService::previewImport(bytes, map, kind_, year_, sourceName.toStdString());
    populateTable();
}

void DatasetManagerDialog::populateTable() {
    if (kind_ == datasets::DatasetKind::Holiday) {
        table_->setColumnCount(5);
        table_->setHorizontalHeaderLabels({"Date", "Name (EN)", "Meitei / Bengali / Hindi", "Category", "Color"});
        table_->setRowCount(static_cast<int>(report_.holidays.size()));
        for (int i = 0; i < static_cast<int>(report_.holidays.size()); ++i) {
            const auto& h = report_.holidays[static_cast<size_t>(i)];
            table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(h.date.toIsoString())));
            table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(h.nameEn)));
            QString other = QString::fromStdString(h.nameMniMtei + " " + h.nameMniBeng + " " + h.nameHi).trimmed();
            table_->setItem(i, 2, new QTableWidgetItem(other));
            table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(h.category)));
            table_->setItem(i, 4, new QTableWidgetItem(QString::fromStdString(h.color)));
        }
    } else {
        table_->setColumnCount(5);
        table_->setHorizontalHeaderLabels({"Gregorian Date", "Raw Label", "Display (Mtei)", "Display (Beng)", "Intercalary"});
        table_->setRowCount(static_cast<int>(report_.thaban.size()));
        for (int i = 0; i < static_cast<int>(report_.thaban.size()); ++i) {
            const auto& l = report_.thaban[static_cast<size_t>(i)];
            table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(l.gregorianDate.toIsoString())));
            table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(l.rawLabel)));
            table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(l.displayMtei)));
            table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(l.displayBeng)));
            table_->setItem(i, 4, new QTableWidgetItem(l.isIntercalary.has_value() ? (*l.isIntercalary ? "Yes" : "No") : ""));
        }
    }
    table_->horizontalHeader()->setStretchLastSection(true);

    findingsTable_->setRowCount(static_cast<int>(report_.findings.size()));
    for (int i = 0; i < static_cast<int>(report_.findings.size()); ++i) {
        const auto& f = report_.findings[static_cast<size_t>(i)];
        findingsTable_->setItem(i, 0, new QTableWidgetItem(QString::number(f.rowNumber)));
        findingsTable_->setItem(i, 1, new QTableWidgetItem(f.severity == datasets::Severity::Error ? "ERROR" : "WARN"));
        findingsTable_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(f.code)));
        findingsTable_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(f.message)));
    }

    size_t count = kind_ == datasets::DatasetKind::Holiday ? report_.holidays.size() : report_.thaban.size();
    statusLabel_->setText(
        QString("Loaded %1 row(s) • Findings: %2 • SHA-256: %3…")
            .arg(count)
            .arg(report_.findings.size())
            .arg(QString::fromStdString(report_.sha256.substr(0, 12)))
    );
}

void DatasetManagerDialog::approveAndApply() {
    if (report_.rawCsv.empty()) {
        QMessageBox::information(this, "No Data", "Import a CSV file first.");
        return;
    }
    if (report_.hasErrors()) {
        QMessageBox::warning(this, "Validation Errors", "Fix blocking CSV validation errors before approving.");
        return;
    }
    reviewer_ = reviewerEdit_->text().trimmed();
    if (reviewer_.isEmpty()) {
        QMessageBox::warning(this, "Reviewer Required", "Enter a reviewer name to approve this dataset revision.");
        return;
    }
    if (db_) {
        std::string err;
        auto rev = db_->commitImport(report_, datasets::CommitPolicy::AllOrNothing, err);
        if (!rev) {
            QMessageBox::warning(this, "Commit Failed", QString::fromStdString(err));
            return;
        }
        auto ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
        db_->approve(rev->id, reviewer_.toStdString(), ts, err);
    }
    approved_ = true;
    accept();
}

// ---------- PrintStudioDialog ----------

PrintStudioDialog::PrintStudioDialog(
    document::Document* doc,
    const calendar::CalendarModel* calendar,
    size_t currentPageIndex,
    const export_engine::SvgExportOptions& baseOpts,
    QWidget* parent
)
    : QDialog(parent), doc_(doc), calendar_(calendar), currentPageIndex_(currentPageIndex), baseOpts_(baseOpts) {
    setWindowTitle("Print Studio & Prepress — Omega Calendar Studio");
    resize(820, 560);

    auto* layout = new QVBoxLayout(this);

    // Preflight group
    auto* preGroup = new QGroupBox("Preflight Audit", this);
    auto* preLay = new QVBoxLayout(preGroup);
    auto* preTop = new QHBoxLayout();
    preflightSummary_ = new QLabel("Run preflight to check dates, Thaban coverage, trim, assets, and safe zones.", this);
    auto* runPreBtn = new QPushButton("Re-run Audit", this);
    runPreBtn->setObjectName("secondaryBtn");
    connect(runPreBtn, &QPushButton::clicked, this, &PrintStudioDialog::runPreflight);
    preTop->addWidget(preflightSummary_, 1);
    preTop->addWidget(runPreBtn);
    preLay->addLayout(preTop);

    preflightTable_ = new QTableWidget(this);
    preflightTable_->setColumnCount(4);
    preflightTable_->setHorizontalHeaderLabels({"Severity", "Code", "Location", "Message"});
    preflightTable_->horizontalHeader()->setStretchLastSection(true);
    preLay->addWidget(preflightTable_);
    layout->addWidget(preGroup, 1);

    // Prepress marks & imposition options
    auto* optRow = new QHBoxLayout();
    auto* marksGroup = new QGroupBox("Prepress Marks", this);
    auto* mLay = new QVBoxLayout(marksGroup);
    bleedChk_ = new QCheckBox("Include Bleed (3 mm default)", this); bleedChk_->setChecked(true);
    cropChk_ = new QCheckBox("Crop Marks", this); cropChk_->setChecked(true);
    regChk_ = new QCheckBox("Registration Targets", this); regChk_->setChecked(true);
    colorBarChk_ = new QCheckBox("CMYK Color Bar", this); colorBarChk_->setChecked(true);
    bindingChk_ = new QCheckBox("Binding / Wire-O Guides", this); bindingChk_->setChecked(true);
    mLay->addWidget(bleedChk_);
    mLay->addWidget(cropChk_);
    mLay->addWidget(regChk_);
    mLay->addWidget(colorBarChk_);
    mLay->addWidget(bindingChk_);
    optRow->addWidget(marksGroup);

    auto* impGroup = new QGroupBox("Press Sheet Imposition & Approval", this);
    auto* iLay = new QFormLayout(impGroup);
    stockCombo_ = new QComboBox(this);
    for (const auto& s : imposition::ImpositionService::builtInStocks()) {
        stockCombo_->addItem(QString::fromStdString(s.name), QString::fromStdString(s.id));
    }
    duplexChk_ = new QCheckBox("Duplex (Front/Back Long-Edge Flip)", this);
    duplexChk_->setChecked(true);
    approverEdit_ = new QLineEdit(this);
    approverEdit_->setPlaceholderText("Customer / Operator Name");
    approvalLabel_ = new QLabel(doc_->approval.approved
                                    ? QString("Approved by %1").arg(QString::fromStdString(doc_->approval.approver))
                                    : "Status: Unapproved Draft", this);
    auto* lockBtn = new QPushButton("Lock Proof Approval", this);
    lockBtn->setObjectName("secondaryBtn");
    connect(lockBtn, &QPushButton::clicked, this, &PrintStudioDialog::lockApproval);
    iLay->addRow("Stock Sheet:", stockCombo_);
    iLay->addRow("", duplexChk_);
    iLay->addRow("Approver:", approverEdit_);
    iLay->addRow("", approvalLabel_);
    iLay->addRow("", lockBtn);
    optRow->addWidget(impGroup);
    layout->addLayout(optRow);

    // Export actions
    auto* expRow = new QHBoxLayout();
    auto* pdfBtn = new QPushButton("Export Print PDF (All Pages)", this);
    auto* cmykBtn = new QPushButton("Export CMYK Prepress PDF", this);
    auto* impBtn = new QPushButton("Export Imposed Sheet PDF", this);
    auto* svgBtn = new QPushButton("Export Current Page SVG", this);
    auto* pngBtn = new QPushButton("Export PNG Proof", this);
    auto* closeBtn = new QPushButton("Close", this);
    closeBtn->setObjectName("secondaryBtn");

    connect(pdfBtn, &QPushButton::clicked, this, &PrintStudioDialog::exportPdf);
    connect(cmykBtn, &QPushButton::clicked, this, &PrintStudioDialog::exportCmykPdf);
    connect(impBtn, &QPushButton::clicked, this, &PrintStudioDialog::exportImposedPdf);
    connect(svgBtn, &QPushButton::clicked, this, &PrintStudioDialog::exportSvg);
    connect(pngBtn, &QPushButton::clicked, this, &PrintStudioDialog::exportPngProof);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    expRow->addWidget(pdfBtn);
    expRow->addWidget(cmykBtn);
    expRow->addWidget(impBtn);
    expRow->addWidget(svgBtn);
    expRow->addWidget(pngBtn);
    expRow->addStretch(1);
    expRow->addWidget(closeBtn);
    layout->addLayout(expRow);

    runPreflight();
}

export_engine::SvgExportOptions PrintStudioDialog::currentOptions() const {
    auto opts = baseOpts_;
    opts.includeBleed = bleedChk_->isChecked();
    opts.includeCropMarks = cropChk_->isChecked();
    opts.includeRegistrationMarks = regChk_->isChecked();
    opts.includeColorBar = colorBarChk_->isChecked();
    opts.includeBindingMarks = bindingChk_->isChecked();
    return opts;
}

void PrintStudioDialog::runPreflight() {
    auto rep = preflight::PreflightService::check(*doc_, *calendar_);
    preflightSummary_->setText(
        QString("Blocking Errors: <b>%1</b> &nbsp;|&nbsp; Warnings: <b>%2</b>")
            .arg(rep.errorCount())
            .arg(rep.warningCount())
    );
    preflightTable_->setRowCount(static_cast<int>(rep.findings.size()));
    for (int i = 0; i < static_cast<int>(rep.findings.size()); ++i) {
        const auto& f = rep.findings[static_cast<size_t>(i)];
        preflightTable_->setItem(i, 0, new QTableWidgetItem(
            f.severity == preflight::FindingSeverity::Error ? "ERROR" : "WARNING"));
        preflightTable_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(f.code)));
        preflightTable_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(f.location)));
        preflightTable_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(f.message)));
    }
}

void PrintStudioDialog::exportPdf() {
    QString path = QFileDialog::getSaveFileName(this, "Export Print PDF", QString::fromStdString(doc_->documentId) + ".pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    QString err;
    if (!export_engine::PdfExporter::exportDocumentPdf(path, *doc_, *calendar_, currentOptions(), err)) {
        QMessageBox::warning(this, "Export Failed", err);
        return;
    }
    QMessageBox::information(this, "Export Complete", "Multi-page vector PDF saved:\n" + path);
}

void PrintStudioDialog::exportCmykPdf() {
    QString path = QFileDialog::getSaveFileName(this, "Export CMYK Prepress PDF",
                                                QString::fromStdString(doc_->documentId) + "-cmyk.pdf",
                                                "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    export_engine::CmykPdfOptions cmykOpts;
    cmykOpts.includeBleed = bleedChk_->isChecked();
    cmykOpts.includeCropMarks = cropChk_->isChecked();
    cmykOpts.includeRegistrationMarks = regChk_->isChecked();
    cmykOpts.includeColorBar = colorBarChk_->isChecked();
    cmykOpts.includeBindingMarks = bindingChk_->isChecked();
    cmykOpts.showHolidays = baseOpts_.showHolidays;
    cmykOpts.showThaban = baseOpts_.showThaban;
    cmykOpts.primaryDict = baseOpts_.primaryDict;

    // Decode any embedded assets (PNG/WEBP/BMP/SVG/etc.) into 4-channel DeviceCMYK pixels
    // so non-JPEG artwork embeds directly inside the CMYK PDF without losing fidelity.
    for (const auto& [assetKey, bytes] : doc_->assets) {
        if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF &&
            static_cast<unsigned char>(bytes[1]) == 0xD8) {
            continue; // Native JPEG pass-through via /DCTDecode
        }
        QImage img;
        if (!img.loadFromData(reinterpret_cast<const uchar*>(bytes.data()), static_cast<int>(bytes.size()))) {
            continue;
        }
        if (img.width() > 2400 || img.height() > 2400) {
            img = img.scaled(2400, 2400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        img = img.convertToFormat(QImage::Format_RGB888);
        export_engine::EmbeddedRasterImage enc;
        enc.width = img.width();
        enc.height = img.height();
        enc.components = 4;
        enc.rawPixels.reserve(static_cast<size_t>(enc.width) * static_cast<size_t>(enc.height) * 4);
        for (int py = 0; py < img.height(); ++py) {
            const uchar* row = img.constScanLine(py);
            for (int px = 0; px < img.width(); ++px) {
                document::Color c;
                c.space = document::ColorSpace::RGB;
                c.r = row[px * 3];
                c.g = row[px * 3 + 1];
                c.b = row[px * 3 + 2];
                auto k = export_engine::CmykPdfWriter::toCmyk(c);
                enc.rawPixels.push_back(static_cast<char>(std::lround(k.c * 255.0)));
                enc.rawPixels.push_back(static_cast<char>(std::lround(k.m * 255.0)));
                enc.rawPixels.push_back(static_cast<char>(std::lround(k.y * 255.0)));
                enc.rawPixels.push_back(static_cast<char>(std::lround(k.k * 255.0)));
            }
        }
        cmykOpts.rasterImages[assetKey] = std::move(enc);
    }

    QString reportPath = path + ".prepress.json";
    auto rep = export_engine::CmykPdfWriter::exportDocumentToFile(
        path.toStdString(), *doc_, *calendar_, cmykOpts, reportPath.toStdString());
    if (!rep.ok) {
        QMessageBox::warning(this, "CMYK Export Failed", QString::fromStdString(rep.error));
        return;
    }
    QMessageBox::information(
        this, "CMYK Prepress Export Complete",
        QString("DeviceCMYK PDF saved (%1 page(s), %2 embedded image(s)) with /MediaBox, /BleedBox, /TrimBox:\n%3\n\nReport: %4")
            .arg(rep.pageCount).arg(rep.embeddedImageCount).arg(path, reportPath));
}

void PrintStudioDialog::exportImposedPdf() {
    if (doc_->pages.empty()) return;
    QString path = QFileDialog::getSaveFileName(this, "Export Imposed PDF", QString::fromStdString(doc_->documentId) + "-imposed.pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    auto stocks = imposition::ImpositionService::builtInStocks();
    size_t idx = static_cast<size_t>(std::max(0, stockCombo_->currentIndex()));
    const auto& stock = stocks[idx];
    const auto& trim = doc_->pages.front().boxes.trimBox;
    auto man = imposition::ImpositionService::computeNUp(
        static_cast<int>(doc_->pages.size()), trim.w, trim.h, stock, duplexChk_->isChecked(), true
    );
    QString err;
    if (!export_engine::PdfExporter::exportImposedPdf(path, *doc_, *calendar_, man, currentOptions(), err)) {
        QMessageBox::warning(this, "Export Failed", err);
        return;
    }
    QMessageBox::information(this, "Export Complete",
        QString("Imposed PDF saved (%1 sheet(s), %2×%3 per side):\n%4")
            .arg(man.sheetsRequired).arg(man.cols).arg(man.rows).arg(path));
}

void PrintStudioDialog::exportSvg() {
    QString path = QFileDialog::getSaveFileName(this, "Export Page SVG", QString::fromStdString(doc_->documentId) + ".svg", "SVG Files (*.svg)");
    if (path.isEmpty()) return;
    std::string err;
    if (!export_engine::SvgExporter::exportPageToFile(path.toStdString(), *doc_, currentPageIndex_, *calendar_, currentOptions(), err)) {
        QMessageBox::warning(this, "Export Failed", QString::fromStdString(err));
        return;
    }
    QMessageBox::information(this, "Export Complete", "Vector SVG saved:\n" + path);
}

void PrintStudioDialog::exportPngProof() {
    QString path = QFileDialog::getSaveFileName(this, "Export PNG Proof", QString::fromStdString(doc_->documentId) + "-proof.png", "PNG Images (*.png)");
    if (path.isEmpty()) return;
    std::string svg = export_engine::SvgExporter::exportPage(*doc_, currentPageIndex_, *calendar_, currentOptions());
    QSvgRenderer renderer(QByteArray(svg.data(), static_cast<int>(svg.size())));
    QSize outSize = renderer.defaultSize();
    if (outSize.isEmpty()) outSize = QSize(1200, 1600);
    else outSize = outSize.scaled(1600, 2200, Qt::KeepAspectRatio);
    QImage img(outSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter p(&img);
    renderer.render(&p);
    p.end();
    if (!img.save(path, "PNG")) {
        QMessageBox::warning(this, "Export Failed", "Could not write PNG proof.");
        return;
    }
    QMessageBox::information(this, "Export Complete", "PNG proof saved:\n" + path);
}

void PrintStudioDialog::lockApproval() {
    QString who = approverEdit_->text().trimmed();
    if (who.isEmpty()) {
        QMessageBox::warning(this, "Approver Required", "Enter the approver name.");
        return;
    }
    std::string hash = core::sha256Hex(doc_->toJson().dump(false));
    doc_->approval.approved = true;
    doc_->approval.approver = who.toStdString();
    doc_->approval.proofHash = hash;
    doc_->approval.timestampIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    approvalLabel_->setText(QString("Approved by %1 (%2…)").arg(who, QString::fromStdString(hash.substr(0, 8))));
}

// ---------- BatchDialog ----------

BatchDialog::BatchDialog(const document::Document* doc, const calendar::CalendarModel* calendar, QWidget* parent)
    : QDialog(parent), doc_(doc), calendar_(calendar) {
    setWindowTitle("Bulk Client Branding — Omega Calendar Studio");
    resize(780, 460);
    auto* lay = new QVBoxLayout(this);
    auto* bar = new QHBoxLayout();
    auto* loadBtn = new QPushButton("Load Client CSV...", this);
    auto* runBtn = new QPushButton("Validate Manifest", this);
    runBtn->setObjectName("secondaryBtn");
    auto* exportBtn = new QPushButton("Export Batch CMYK PDFs...", this);
    connect(loadBtn, &QPushButton::clicked, this, &BatchDialog::loadClientsCsv);
    connect(runBtn, &QPushButton::clicked, this, &BatchDialog::runDryMerge);
    connect(exportBtn, &QPushButton::clicked, this, &BatchDialog::exportBatchPdfs);
    bar->addWidget(loadBtn);
    bar->addWidget(runBtn);
    bar->addWidget(exportBtn);
    summaryLabel_ = new QLabel("Expected: client_id, company_name, address, phone, website, logo_path", this);
    bar->addWidget(summaryLabel_, 1);
    lay->addLayout(bar);

    table_ = new QTableWidget(this);
    table_->setColumnCount(4);
    table_->setHorizontalHeaderLabels({"Client ID", "Company", "Output Filename", "Status"});
    table_->horizontalHeader()->setStretchLastSection(true);
    lay->addWidget(table_, 1);

    auto* closeBtn = new QPushButton("Close", this);
    closeBtn->setObjectName("secondaryBtn");
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignRight);
}

void BatchDialog::loadClientsCsv() {
    QString path = QFileDialog::getOpenFileName(this, "Select Client CSV", "", "CSV Files (*.csv);;All Files (*)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    QByteArray b = f.readAll();
    std::string err;
    clients_ = batch::BatchService::parseClientsCsv(std::string(b.constData(), static_cast<size_t>(b.size())), err);
    if (!err.empty()) {
        QMessageBox::warning(this, "CSV Error", QString::fromStdString(err));
        return;
    }
    table_->setRowCount(static_cast<int>(clients_.size()));
    for (int i = 0; i < static_cast<int>(clients_.size()); ++i) {
        table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(clients_[static_cast<size_t>(i)].clientId)));
        table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(clients_[static_cast<size_t>(i)].companyName)));
        table_->setItem(i, 2, new QTableWidgetItem("Pending"));
        table_->setItem(i, 3, new QTableWidgetItem("Loaded"));
    }
    summaryLabel_->setText(QString("Loaded %1 client variant(s).").arg(clients_.size()));
}

void BatchDialog::runDryMerge() {
    if (!doc_ || clients_.empty()) return;
    auto rep = batch::BatchService::runDryMerge(*doc_, clients_);
    table_->setRowCount(static_cast<int>(rep.outcomes.size()));
    for (int i = 0; i < static_cast<int>(rep.outcomes.size()); ++i) {
        const auto& o = rep.outcomes[static_cast<size_t>(i)];
        table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(o.clientId)));
        table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(o.outputFilename)));
        table_->setItem(i, 3, new QTableWidgetItem(o.success ? "READY" : QString::fromStdString("FAIL: " + o.error)));
    }
    summaryLabel_->setText(QString("Total: %1 | Ready: %2 | Isolated Failures: %3")
                               .arg(rep.total).arg(rep.succeeded).arg(rep.failed));
}

void BatchDialog::exportBatchPdfs() {
    if (!doc_ || !calendar_ || clients_.empty()) {
        QMessageBox::information(this, "Batch Export", "Load a client CSV first.");
        return;
    }
    QString outDir = QFileDialog::getExistingDirectory(this, "Select Batch Output Folder");
    if (outDir.isEmpty()) return;
    auto rep = batch::BatchService::exportBatchToDirectory(
        *doc_, *calendar_, clients_, outDir.toStdString(), outDir.toStdString());
    table_->setRowCount(static_cast<int>(rep.outcomes.size()));
    for (int i = 0; i < static_cast<int>(rep.outcomes.size()); ++i) {
        const auto& o = rep.outcomes[static_cast<size_t>(i)];
        table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(o.clientId)));
        table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(o.outputFilename)));
        table_->setItem(i, 3, new QTableWidgetItem(
            o.success ? QString("EXPORTED (%1…)").arg(QString::fromStdString(o.sha256.substr(0, 8)))
                      : QString::fromStdString("FAIL: " + o.error)));
    }
    summaryLabel_->setText(QString("Exported: %1/%2 | Failures: %3 | Manifest saved")
                               .arg(rep.succeeded).arg(rep.total).arg(rep.failed));
    QMessageBox::information(
        this, "Batch Export Complete",
        QString("Exported %1 of %2 branded CMYK PDF(s).\nIsolated failures: %3\nManifest: %4")
            .arg(rep.succeeded).arg(rep.total).arg(rep.failed)
            .arg(QString::fromStdString(rep.manifestPath)));
}

// ---------- LanguageDialog ----------

LanguageDialog::LanguageDialog(
    localization::Dictionary* dict,
    localization::NumeralScript script,
    QWidget* parent
) : QDialog(parent), dict_(dict) {
    setWindowTitle("Language & Numeral Manager");
    resize(560, 440);
    auto* lay = new QVBoxLayout(this);

    previewLabel_ = new QLabel(
        QString("Numeral Preview (0123456789): <b>%1</b>")
            .arg(QString::fromStdString(localization::formatNumerals("0123456789", script))),
        this);
    lay->addWidget(previewLabel_);

    table_ = new QTableWidget(this);
    table_->setColumnCount(2);
    table_->setHorizontalHeaderLabels({"Key", "Localized Text"});
    table_->horizontalHeader()->setStretchLastSection(true);
    int r = 0;
    if (dict_) {
        table_->setRowCount(static_cast<int>(dict_->entries.size()));
        for (const auto& [k, v] : dict_->entries) {
            table_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(k)));
            table_->setItem(r, 1, new QTableWidgetItem(QString::fromStdString(v)));
            ++r;
        }
    }
    lay->addWidget(table_, 1);

    auto* saveBtn = new QPushButton("Apply Changes", this);
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        if (dict_) {
            for (int i = 0; i < table_->rowCount(); ++i) {
                auto* ki = table_->item(i, 0);
                auto* vi = table_->item(i, 1);
                if (ki && vi) dict_->entries[ki->text().toStdString()] = vi->text().toStdString();
            }
        }
        accept();
    });
    lay->addWidget(saveBtn, 0, Qt::AlignRight);
}

} // namespace omega::ui
