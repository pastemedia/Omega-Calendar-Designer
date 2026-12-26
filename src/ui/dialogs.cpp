#include "ui/typing.hpp"
#include "ui/data_coverage.hpp"
#include "ui/project_files.hpp"
#include "ui/dialogs.hpp"

#include "batch/batch_service.hpp"
#include "core/sha256.hpp"
#include "export/cmyk_pdf_writer.hpp"
#include "export/pdf_exporter.hpp"
#include "export/ttf_embedder.hpp"
#include "imposition/imposition_service.hpp"
#include "preflight/preflight_service.hpp"
#include "ui/icons.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QTimer>
#include <QSpinBox>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace omega::ui {
namespace {

std::string resolveDialogFontPath(const char* filename) {
    QStringList candidates = {
        QCoreApplication::applicationDirPath() + "/resources/fonts/" + filename,
        QCoreApplication::applicationDirPath() + "/../resources/fonts/" + filename,
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c.toStdString();
    }
    return export_engine::resolveBundledFontPath(filename);
}

export_engine::CmykPdfOptions buildCmykExportOptions(
    const document::Document& doc,
    const export_engine::SvgExportOptions& baseOpts,
    bool bleed,
    bool crop,
    bool reg,
    bool colorBar,
    bool binding
) {
    export_engine::CmykPdfOptions cmykOpts;
    cmykOpts.includeBleed = bleed;
    cmykOpts.includeCropMarks = crop;
    cmykOpts.includeRegistrationMarks = reg;
    cmykOpts.includeColorBar = colorBar;
    cmykOpts.includeBindingMarks = binding;
    cmykOpts.showHolidays = baseOpts.showHolidays;
    cmykOpts.showThaban = baseOpts.showThaban;
    cmykOpts.showAdjacentDates = baseOpts.showAdjacentDates;
    cmykOpts.primaryDict = baseOpts.primaryDict;
    cmykOpts.bilingualWeekdays = baseOpts.bilingualWeekdays;
    cmykOpts.secondaryWeekdayLocale = baseOpts.secondaryWeekdayLocale;
    cmykOpts.thabanScript = baseOpts.thabanScript;
    cmykOpts.meiteiFontPath = resolveDialogFontPath("NotoSansMeeteiMayek-Regular.ttf");
    cmykOpts.bengaliFontPath = resolveDialogFontPath("NotoSansBengali-Regular.ttf");
    cmykOpts.devanagariFontPath = resolveDialogFontPath("NotoSansDevanagari-Regular.ttf");

    // Decode non-JPEG artwork with Qt and composite transparent pixels on paper white.
    for (const auto& [assetKey, bytes] : doc.assets) {
        if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF &&
            static_cast<unsigned char>(bytes[1]) == 0xD8) {
            continue; // Core JPEG decoder preserves CMYK and converts RGB.
        }
        QImage img;
        if (!img.loadFromData(reinterpret_cast<const uchar*>(bytes.data()), static_cast<int>(bytes.size()))) {
            continue;
        }
        if (img.hasAlphaChannel()) {
            QImage paper(img.size(), QImage::Format_RGB32);
            paper.fill(Qt::white);
            QPainter painter(&paper);
            painter.drawImage(0, 0, img);
            painter.end();
            img = std::move(paper);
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
    return cmykOpts;
}

} // namespace

// ---------- NewProjectDialog ----------

NewProjectDialog::NewProjectDialog(
    QWidget* parent,
    size_t activeHolidayCount,
    size_t activeThabanCount
)
    : QDialog(parent),
      activeHolCount_(activeHolidayCount),
      activeThabanCount_(activeThabanCount) {
    setWindowTitle("New Document — Omega Calendar Studio");
    resize(860, 620);

    struct SizePreset {
        const char* label;
        const char* sub;
        double wMm;
        double hMm;
        double bleedMm;
        double safeMm;
        document::ProductType type;
        int defaultPages;
    };
    static constexpr SizePreset kPresets[] = {
        {"A3 Wall Calendar",      "297 × 420 mm  •  Standard Commercial Wall",    297.0, 420.0, 3.0, 10.0, document::ProductType::Wall,      12},
        {"A4 Wall Calendar",      "210 × 297 mm  •  Compact Wall / Office",       210.0, 297.0, 3.0,  8.0, document::ProductType::Wall,      12},
        {"15 × 20 in Wall",       "381 × 508 mm  •  Medium Wall Sheet",           381.0, 508.0, 3.0, 12.0, document::ProductType::Wall,      12},
        {"18 × 23 in Demy Poster","457 × 584 mm  •  Annual Demy Single Sheet",    457.0, 584.0, 3.0, 12.0, document::ProductType::Annual,     1},
        {"20 × 30 in DC Poster",  "508 × 762 mm  •  Annual Double Crown Poster",  508.0, 762.0, 3.0, 14.0, document::ProductType::Annual,     1},
        {"Desk Tent 8 × 6 in",    "203 × 152 mm  •  Table Top Wire-O Tent",       203.2, 152.4, 3.0,  7.0, document::ProductType::Desk,      12},
        {"Desk A5 Landscape",     "210 × 148 mm  •  Table Top A5",                210.0, 148.0, 3.0,  7.0, document::ProductType::Desk,      12},
        {"Custom Size…",          "Enter any width & height in millimetres",      297.0, 420.0, 3.0, 10.0, document::ProductType::Wall,      12}
    };

    auto* main = new QHBoxLayout(this);
    main->setSpacing(14);

    // Left column: Print Canvas Presets
    auto* left = new QVBoxLayout();
    left->addWidget(new QLabel("<b>Print Canvas Presets</b>", this));
    presetList_ = new QListWidget(this);
    presetList_->setIconSize(QSize(44, 44));
    presetList_->setSpacing(4);
    for (size_t i = 0; i < sizeof(kPresets) / sizeof(kPresets[0]); ++i) {
        const auto& pr = kPresets[i];
        QPixmap pm(44, 44);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        double aspect = pr.wMm / pr.hMm;
        double pw = (aspect >= 1.0) ? 34.0 : (34.0 * aspect);
        double ph = (aspect >= 1.0) ? (34.0 / aspect) : 34.0;
        QRectF r((44.0 - pw) * 0.5, (44.0 - ph) * 0.5, pw, ph);
        p.fillRect(r, QColor("#f8fafc"));
        p.setPen(QPen(QColor("#64748b"), 1.2));
        p.drawRect(r);
        p.setPen(QPen(QColor("#94a3b8"), 0.8, Qt::DashLine));
        p.drawRect(r.adjusted(3, 3, -3, -3));
        p.end();
        auto* item = new QListWidgetItem(QIcon(pm),
                                         QString("%1\n%2").arg(pr.label, pr.sub));
        item->setData(Qt::UserRole, static_cast<int>(i));
        presetList_->addItem(item);
    }
    left->addWidget(presetList_, 1);

    // Dimension overrides below presets
    auto* dimBox = new QGroupBox("CANVAS SIZE (MM)", this);
    auto* dimGrid = new QGridLayout(dimBox);
    dimGrid->setSpacing(6);
    widthMmSpin_ = new QDoubleSpinBox(dimBox);
    widthMmSpin_->setRange(50.0, 2000.0); widthMmSpin_->setDecimals(1); widthMmSpin_->setSuffix(" mm");
    widthMmSpin_->setValue(297.0);
    heightMmSpin_ = new QDoubleSpinBox(dimBox);
    heightMmSpin_->setRange(50.0, 2000.0); heightMmSpin_->setDecimals(1); heightMmSpin_->setSuffix(" mm");
    heightMmSpin_->setValue(420.0);
    orientCombo_ = new QComboBox(dimBox);
    orientCombo_->addItems({"Portrait", "Landscape"});
    bleedMmSpin_ = new QDoubleSpinBox(dimBox);
    bleedMmSpin_->setRange(0.0, 20.0); bleedMmSpin_->setDecimals(1); bleedMmSpin_->setSuffix(" mm");
    bleedMmSpin_->setValue(3.0);
    safeMmSpin_ = new QDoubleSpinBox(dimBox);
    safeMmSpin_->setRange(2.0, 50.0); safeMmSpin_->setDecimals(1); safeMmSpin_->setSuffix(" mm");
    safeMmSpin_->setValue(10.0);

    dimGrid->addWidget(new QLabel("Width:", dimBox), 0, 0);
    dimGrid->addWidget(widthMmSpin_, 0, 1);
    dimGrid->addWidget(new QLabel("Height:", dimBox), 0, 2);
    dimGrid->addWidget(heightMmSpin_, 0, 3);
    dimGrid->addWidget(new QLabel("Orientation:", dimBox), 1, 0);
    dimGrid->addWidget(orientCombo_, 1, 1);
    dimGrid->addWidget(new QLabel("Bleed:", dimBox), 1, 2);
    dimGrid->addWidget(bleedMmSpin_, 1, 3);
    dimGrid->addWidget(new QLabel("Safe Margin:", dimBox), 2, 0);
    dimGrid->addWidget(safeMmSpin_, 2, 1);
    left->addWidget(dimBox);
    main->addLayout(left, 5);

    // Right column: Document pages + optional Data-Only Calendar Table Generation
    auto* right = new QVBoxLayout();
    auto* docBox = new QGroupBox("DOCUMENT SETUP", this);
    auto* dForm = new QFormLayout(docBox);
    dForm->setSpacing(6);
    titleEdit_ = new QLineEdit("2027 Calendar Design", docBox);
    enableKeyboard(titleEdit_);
    calPagesCombo_ = new QComboBox(docBox);
    calPagesCombo_->addItem("1 page (Annual / Single Sheet)", 1);
    calPagesCombo_->addItem("2 pages (6 months / page)", 2);
    calPagesCombo_->addItem("3 pages (4 months / page)", 3);
    calPagesCombo_->addItem("4 pages (3 months / page)", 4);
    calPagesCombo_->addItem("6 pages (2 months / page)", 6);
    calPagesCombo_->addItem("12 pages (1 month / page)", 12);
    calPagesCombo_->setCurrentIndex(5);
    coverChk_ = new QCheckBox("Front Cover Page (+1 blank page)", docBox);
    backCoverChk_ = new QCheckBox("Back Cover Page (+1 blank page)", docBox);
    pageSummaryLabel_ = new QLabel(docBox);
    pageSummaryLabel_->setStyleSheet("color: #60a5fa; font-weight: 600;");

    dForm->addRow("Title:", titleEdit_);
    dForm->addRow("Pages:", calPagesCombo_);
    dForm->addRow("", coverChk_);
    dForm->addRow("", backCoverChk_);
    dForm->addRow("Total:", pageSummaryLabel_);
    right->addWidget(docBox);

    auto* calBox = new QGroupBox("CALENDAR DATA TABLE (OPTIONAL)", this);
    auto* cLay = new QVBoxLayout(calBox);
    cLay->setSpacing(5);
    autoInsertChk_ = new QCheckBox("Auto-insert editable calendar tables", calBox);
    autoInsertChk_->setChecked(true);
    auto* hintLbl = new QLabel(
        "Edit dates and labels directly on the page. Uncheck for blank pages.",
        calBox);
    hintLbl->setWordWrap(true);
    hintLbl->setStyleSheet("font-size: 11px;");
    cLay->addWidget(autoInsertChk_);
    cLay->addWidget(hintLbl);

    auto* cForm = new QFormLayout();
    cForm->setSpacing(4);
    yearSpin_ = new QSpinBox(calBox); yearSpin_->setRange(1900, 2199); yearSpin_->setValue(2027);
    startMonthSpin_ = new QComboBox(calBox);
    for (int month = 1; month <= 12; ++month)
        startMonthSpin_->addItem(QLocale().monthName(month), month);
    weekStartCombo_ = new QComboBox(calBox); weekStartCombo_->addItems({"Sunday", "Monday"});
    numeralCombo_ = new QComboBox(calBox);
    numeralCombo_->addItems({"Latin (0-9)", "Meitei Mayek (꯰-꯹)", "Bengali (০-৯)", "Devanagari (०-९)"});
    thabanScriptCombo_ = new QComboBox(calBox);
    thabanScriptCombo_->addItems({"Meitei Mayek", "Bengali", "English"});
    gridModeCombo_ = new QComboBox(calBox);
    gridModeCombo_->addItem("Grid Boxes (Hairline, Transparent)", static_cast<int>(document::TableGridMode::GridBoxes));
    gridModeCombo_->addItem("Horizontal Lines Only", static_cast<int>(document::TableGridMode::HorizontalLines));
    gridModeCombo_->addItem("Borderless (Text Only)", static_cast<int>(document::TableGridMode::Borderless));

    auto populatePosCombo = [](QComboBox* cb, document::CellLabelPlacement defPos) {
        using P = document::CellLabelPlacement;
        cb->addItem("Top — Left",                     static_cast<int>(P::TopLeft));
        cb->addItem("Top — Right",                    static_cast<int>(P::TopRight));
        cb->addItem("Top — Center",                   static_cast<int>(P::TopCenter));
        cb->addItem("Bottom — Left",                  static_cast<int>(P::BottomLeft));
        cb->addItem("Bottom — Right",                 static_cast<int>(P::BottomRight));
        cb->addItem("Bottom — Center",                static_cast<int>(P::BottomCenter));
        cb->addItem("Left Edge — Rotated -90° (Up)",  static_cast<int>(P::LeftRotatedCCW));
        cb->addItem("Left Edge — Rotated +90° (Down)",static_cast<int>(P::LeftRotatedCW));
        cb->addItem("Right Edge — Rotated +90° (Down)",static_cast<int>(P::RightRotatedCW));
        cb->addItem("Right Edge — Rotated -90° (Up)", static_cast<int>(P::RightRotatedCCW));
        int idx = cb->findData(static_cast<int>(defPos));
        if (idx >= 0) cb->setCurrentIndex(idx);
    };
    thabanPosCombo_ = new QComboBox(calBox);
    populatePosCombo(thabanPosCombo_, document::CellLabelPlacement::TopRight);
    holidayPosCombo_ = new QComboBox(calBox);
    populatePosCombo(holidayPosCombo_, document::CellLabelPlacement::BottomCenter);

    cForm->addRow("Year:", yearSpin_);
    cForm->addRow("Start Month:", startMonthSpin_);
    cForm->addRow("Week Start:", weekStartCombo_);
    cForm->addRow("Numerals:", numeralCombo_);
    cForm->addRow("Thaban Script:", thabanScriptCombo_);
    cForm->addRow("Thaban Position:", thabanPosCombo_);
    cForm->addRow("Holiday Position:", holidayPosCombo_);
    cForm->addRow("Table Grid:", gridModeCombo_);
    cLay->addLayout(cForm);

    auto* chkRow = new QHBoxLayout();
    chkRow->setSpacing(8);
    chkThaban_ = new QCheckBox("Include Thaban", calBox);
    chkThaban_->setChecked(true);
    chkHolidays_ = new QCheckBox("Include Holidays", calBox);
    chkHolidays_->setChecked(true);
    chkLegend_ = new QCheckBox("Holiday List", calBox);
    chkLegend_->setChecked(false);
    chkRow->addWidget(chkThaban_);
    chkRow->addWidget(chkHolidays_);
    chkRow->addWidget(chkLegend_);
    cLay->addLayout(chkRow);

    auto* csvRow = new QHBoxLayout();
    csvRow->setSpacing(6);
    holCsvBtn_ = new QPushButton("Load Holidays CSV…", calBox);
    holCsvBtn_->setObjectName("secondaryBtn");
    connect(holCsvBtn_, &QPushButton::clicked, this, &NewProjectDialog::browseHolidayCsv);
    thabanCsvBtn_ = new QPushButton("Load Thaban CSV…", calBox);
    thabanCsvBtn_->setObjectName("secondaryBtn");
    connect(thabanCsvBtn_, &QPushButton::clicked, this, &NewProjectDialog::browseThabanCsv);
    csvRow->addWidget(holCsvBtn_, 1);
    csvRow->addWidget(thabanCsvBtn_, 1);
    cLay->addLayout(csvRow);

    datasetStatusLbl_ = new QLabel(calBox);
    datasetStatusLbl_->setWordWrap(true);
    cLay->addWidget(datasetStatusLbl_);
    right->addWidget(calBox);

    connect(chkThaban_, &QCheckBox::toggled, thabanPosCombo_, &QComboBox::setEnabled);
    connect(chkHolidays_, &QCheckBox::toggled, holidayPosCombo_, &QComboBox::setEnabled);
    connect(yearSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int year) {
        if (!titleEdit_->isModified()) titleEdit_->setText(QString("%1 Calendar Design").arg(year));
        refreshDatasetStatus();
    });

    auto syncAutoEnabled = [this]() {
        bool en = autoInsertChk_->isChecked();
        yearSpin_->setEnabled(en);
        startMonthSpin_->setEnabled(en);
        weekStartCombo_->setEnabled(en);
        numeralCombo_->setEnabled(en);
        thabanScriptCombo_->setEnabled(en);
        thabanPosCombo_->setEnabled(en && (!chkThaban_ || chkThaban_->isChecked()));
        holidayPosCombo_->setEnabled(en && (!chkHolidays_ || chkHolidays_->isChecked()));
        gridModeCombo_->setEnabled(en);
        if (chkThaban_) chkThaban_->setEnabled(en);
        if (chkHolidays_) chkHolidays_->setEnabled(en);
        if (chkLegend_) chkLegend_->setEnabled(en);
        if (holCsvBtn_) holCsvBtn_->setEnabled(en);
        if (thabanCsvBtn_) thabanCsvBtn_->setEnabled(en);
    };
    connect(autoInsertChk_, &QCheckBox::toggled, this, syncAutoEnabled);
    syncAutoEnabled();
    refreshDatasetStatus();

    auto updateSummary = [this]() {
        int cal = calPagesCombo_->currentData().toInt();
        int covers = (coverChk_->isChecked() ? 1 : 0) + (backCoverChk_->isChecked() ? 1 : 0);
        pageSummaryLabel_->setText(
            autoInsertChk_->isChecked()
                ? QString("%1 print page(s) with editable date tables").arg(cal + covers)
                : QString("%1 blank print page(s)").arg(cal + covers)
        );
    };
    connect(calPagesCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, updateSummary);
    connect(coverChk_, &QCheckBox::toggled, this, updateSummary);
    connect(backCoverChk_, &QCheckBox::toggled, this, updateSummary);
    connect(autoInsertChk_, &QCheckBox::toggled, this, updateSummary);

    connect(orientCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        double w = widthMmSpin_->value();
        double h = heightMmSpin_->value();
        if ((idx == 0 && w > h) || (idx == 1 && h > w)) {
            widthMmSpin_->setValue(h);
            heightMmSpin_->setValue(w);
        }
    });

    connect(presetList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || static_cast<size_t>(row) >= sizeof(kPresets) / sizeof(kPresets[0])) return;
        const auto& pr = kPresets[row];
        widthMmSpin_->setValue(pr.wMm);
        heightMmSpin_->setValue(pr.hMm);
        bleedMmSpin_->setValue(pr.bleedMm);
        safeMmSpin_->setValue(pr.safeMm);
        orientCombo_->blockSignals(true);
        orientCombo_->setCurrentIndex(pr.wMm > pr.hMm ? 1 : 0);
        orientCombo_->blockSignals(false);
        int pi = calPagesCombo_->findData(pr.defaultPages);
        if (pi >= 0) calPagesCombo_->setCurrentIndex(pi);
    });

    right->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText("Create Document");
    connect(startMonthSpin_,&QComboBox::currentIndexChanged,this,[this]{refreshDatasetStatus();});
    for (auto* check : {chkHolidays_,chkThaban_,chkLegend_})
        if (check) connect(check,&QCheckBox::toggled,this,[this]{refreshDatasetStatus();});

    connect(buttons,&QDialogButtonBox::accepted,this,[this] {
        refreshDatasetStatus();
        if (autoInsertChk_->isChecked() && datasetStatusLbl_->property("missing").toBool()) {
            QMessageBox::warning(this,"Missing calendar data",datasetStatusLbl_->text()+
                "\nLoad matching CSV files or uncheck the missing layers.");
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    right->addWidget(buttons);
    main->addLayout(right, 4);

    presetList_->setCurrentRow(0);
    updateSummary();
}

void NewProjectDialog::refreshDatasetStatus() {
    if (!datasetStatusLbl_ || !chkHolidays_ || !chkThaban_) return;
    const auto info = coverage(QDate(startYear(),startMonth(),1),12,
        hasCustomHolidays_ ? customHolidayRep_.holidays : holidays_,
        hasCustomThaban_ ? customThabanRep_.thaban : lunar_,
        chkHolidays_->isChecked() || (chkLegend_ && chkLegend_->isChecked()),chkThaban_->isChecked());
    datasetStatusLbl_->setWordWrap(true);
    datasetStatusLbl_->setText(info.holidays+"\n"+info.lunar+"\n"+
        (info.missing.empty() ? "Check the holiday list against your source." : info.missing.join(" · ")));
    datasetStatusLbl_->setStyleSheet(info.missing.empty() ? "color:#b9d5ff;" : "color:#fbbf24;");
    datasetStatusLbl_->setProperty("missing",!info.missing.empty());
}

bool NewProjectDialog::loadHolidayCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut) {
    int yr = yearSpin_ ? yearSpin_->value() : 2027;
    auto rep = datasets::DatasetService::previewImport(
        csvBytes, {}, datasets::DatasetKind::Holiday, yr, sourceName.toStdString());
    if (rep.hasErrors() || rep.holidays.empty()) {
        QString msg = rep.findings.empty()
                          ? QStringLiteral("No valid holiday rows found in CSV.")
                          : QString::fromStdString(rep.findings.front().message);
        if (rep.hasErrors()) {
            msg="Import stopped. Correct the following rows and try again.";
            for (auto& issue:rep.findings) if (issue.severity==datasets::Severity::Error)
                msg+=QString("\nRow %1 · %2").arg(issue.rowNumber).arg(QString::fromStdString(issue.message));
        }
        if (errOut) *errOut = msg;
        return false;
    }
    customHolidayRep_ = std::move(rep);
    hasCustomHolidays_ = true;
    if (chkHolidays_) chkHolidays_->setChecked(true);
    refreshDatasetStatus();
    return true;
}

bool NewProjectDialog::loadThabanCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut) {
    int yr = yearSpin_ ? yearSpin_->value() : 2027;
    auto rep = datasets::DatasetService::previewImport(
        csvBytes, {}, datasets::DatasetKind::Thaban, yr, sourceName.toStdString());
    if (rep.hasErrors() || rep.thaban.empty()) {
        QString msg = rep.findings.empty()
                          ? QStringLiteral("No valid Thaban lunar rows found in CSV.")
                          : QString::fromStdString(rep.findings.front().message);
        if (rep.hasErrors()) {
            msg="Import stopped. Correct the following rows and try again.";
            for (auto& issue:rep.findings) if (issue.severity==datasets::Severity::Error)
                msg+=QString("\nRow %1 · %2").arg(issue.rowNumber).arg(QString::fromStdString(issue.message));
        }
        if (errOut) *errOut = msg;
        return false;
    }
    customThabanRep_ = std::move(rep);
    hasCustomThaban_ = true;
    if (chkThaban_) chkThaban_->setChecked(true);
    refreshDatasetStatus();
    return true;
}

void NewProjectDialog::browseHolidayCsv() {
    QString path = QFileDialog::getOpenFileName(this, "Select Holidays CSV File", "", "CSV Files (*.csv);;All Files (*)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import Error", "Could not open file: " + path);
        return;
    }
    QByteArray bytes = f.readAll();
    QString err;
    if (!loadHolidayCsvBytes(std::string(bytes.constData(), static_cast<size_t>(bytes.size())),
                             QFileInfo(path).fileName(), &err)) {
        QMessageBox::warning(this, "Holidays CSV Error", err);
    }
}

void NewProjectDialog::browseThabanCsv() {
    QString path = QFileDialog::getOpenFileName(this, "Select Thaban Lunar CSV File", "", "CSV Files (*.csv);;All Files (*)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import Error", "Could not open file: " + path);
        return;
    }
    QByteArray bytes = f.readAll();
    QString err;
    if (!loadThabanCsvBytes(std::string(bytes.constData(), static_cast<size_t>(bytes.size())),
                            QFileInfo(path).fileName(), &err)) {
        QMessageBox::warning(this, "Thaban CSV Error", err);
    }
}

document::BlankDocumentOptions NewProjectDialog::blankDocumentOptions() const {
    document::BlankDocumentOptions o;
    o.title = titleEdit_->text().trimmed().isEmpty() ? "Untitled Calendar" : titleEdit_->text().trimmed().toStdString();
    o.trimWidthMm = widthMmSpin_->value();
    o.trimHeightMm = heightMmSpin_->value();
    o.bleedMm = bleedMmSpin_->value();
    o.safeMarginMm = safeMmSpin_->value();
    o.calendarPages = calPagesCombo_->currentData().toInt();
    o.includeFrontCover = coverChk_->isChecked();
    o.includeBackCover = backCoverChk_->isChecked();
    o.autoInsertTables = autoInsertChk_->isChecked();
    if (o.calendarPages == 1) o.productType = document::ProductType::Annual;
    else if (o.trimWidthMm > o.trimHeightMm) o.productType = document::ProductType::Desk;
    else o.productType = document::ProductType::Wall;

    auto& to = o.tableOptions;
    to.gridMode = static_cast<document::TableGridMode>(gridModeCombo_->currentData().toInt());
    to.thabanPlacement = static_cast<document::CellLabelPlacement>(thabanPosCombo_->currentData().toInt());
    to.holidayPlacement = static_cast<document::CellLabelPlacement>(holidayPosCombo_->currentData().toInt());
    to.includeHolidays = chkHolidays_ ? chkHolidays_->isChecked() : true;
    to.includeThaban = chkThaban_ ? chkThaban_->isChecked() : true;
    to.includeLegend = chkLegend_ ? chkLegend_->isChecked() : false;
    to.numeralScript = static_cast<localization::NumeralScript>(numeralCombo_->currentIndex());
    int ti = thabanScriptCombo_->currentIndex();
    to.thabanScript = (ti == 0) ? localization::LocaleId::MniMtei
                                : (ti == 1 ? localization::LocaleId::MniBeng : localization::LocaleId::En);
    to.secondaryWeekdayLocale = to.thabanScript;
    return o;
}

int NewProjectDialog::startYear() const { return yearSpin_->value(); }
int NewProjectDialog::startMonth() const { return startMonthSpin_->currentData().toInt(); }
calendar::WeekStart NewProjectDialog::weekStart() const {
    return weekStartCombo_->currentIndex() == 1 ? calendar::WeekStart::Monday : calendar::WeekStart::Sunday;
}
bool NewProjectDialog::fixedSixRows() const { return false; }
bool NewProjectDialog::compactFiveRowWrap() const { return false; }

QString NewProjectDialog::selectedTemplateId() const { return "blank-canvas"; }
QString NewProjectDialog::projectTitle() const { return titleEdit_->text(); }
QString NewProjectDialog::companyName() const { return ""; }
QString NewProjectDialog::contactLine() const { return ""; }
int NewProjectDialog::monthCount() const { return 12; }
document::PageConfig NewProjectDialog::pageConfig() const {
    document::PageConfig cfg;
    cfg.calendarPages = calPagesCombo_->currentData().toInt();
    cfg.includeCover = coverChk_->isChecked();
    cfg.includeBackCover = backCoverChk_->isChecked();
    cfg.includePlannerPages = false;
    return cfg;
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
    approveBtn->setObjectName("accentToolBtn");
    approveBtn->setDefault(true);
    connect(approveBtn, &QPushButton::clicked, this, &DatasetManagerDialog::approveAndApply);
    bottom->addWidget(approveBtn);

    auto* closeBtn = new QPushButton("Cancel", this);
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
        std::string customCol = mapLabelEdit_->text().trimmed().toStdString();
        if (customCol != "thaban") {
            map.canonicalToSource["raw_label"] = customCol;
        }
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
        QString("Loaded %1 valid row(s) • Findings: %2 • Click 'Approve & Attach to Calendar' below to apply.")
            .arg(count)
            .arg(report_.findings.size())
    );
}

void DatasetManagerDialog::approveAndApply() {
    if (report_.rawCsv.empty()) {
        QMessageBox::information(this, "No Data", "Import a CSV file first.");
        return;
    }
    const size_t validCount = (kind_ == datasets::DatasetKind::Holiday)
                                  ? report_.holidays.size()
                                  : report_.thaban.size();
    if (report_.hasErrors()) {
        QMessageBox::warning(this,"Import stopped","Correct the rejected rows in the preview before applying this file.");
        return;
    }
    if (validCount == 0) {
        QMessageBox::warning(this, "Validation Errors", "No valid rows could be parsed from this CSV file.");
        return;
    }
    reviewer_ = reviewerEdit_->text().trimmed();
    if (reviewer_.isEmpty()) reviewer_ = QStringLiteral("Operator");
    if (db_) {
        std::string err;
        const auto policy = datasets::CommitPolicy::AllOrNothing;
        auto rev = db_->commitImport(report_, policy, err);
        if (rev) {
            auto ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
            if (!db_->approve(rev->id, reviewer_.toStdString(), ts, err)) {
                QMessageBox::warning(this,"Approval failed",QString::fromStdString(err)); return;
            }
        } else { QMessageBox::warning(this,"Import failed",QString::fromStdString(err)); return; }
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
    preflightTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    preflightTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    preflightTable_->setColumnWidth(2, 255);
    preLay->addWidget(preflightTable_);
    auto jump = [this](bool fix) {
        int row = preflightTable_->currentRow();
        if (row < 0) return;
        issueCode = preflightTable_->item(row,1)->text();
        issueLocation = preflightTable_->item(row,2)->data(Qt::UserRole).toString();
        fixIssue = fix;
        accept();
    };
    auto* actions = new QHBoxLayout;
    auto* show = new QPushButton("Show on page");
    auto* repair = new QPushButton("Review selected");
    connect(preflightTable_,&QTableWidget::currentCellChanged,this,[this,repair](int row,int,int,int){
        auto* cell=row>=0 ? preflightTable_->item(row,1) : nullptr;
        const auto code=cell ? cell->text() : QString{};
        repair->setText(code=="MISSING_ASSET" ? "Choose photo" :
            code=="TEXT_OVERFLOW" ? "Fit text" : code=="DATE_POSITION" ? "Fix date placement" :
            code=="PRINTED_DATE" ? "Restore dates" : code.endsWith("_GAP") ? "Calendar data" : "Review selected");
    });
    actions->addWidget(show);
    actions->addWidget(repair);
    preLay->addLayout(actions);
    connect(show,&QPushButton::clicked,this,[jump]{jump(false);});
    connect(repair,&QPushButton::clicked,this,[jump]{jump(true);});
    connect(preflightTable_,&QTableWidget::cellDoubleClicked,this,[jump]{jump(false);});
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
    if (doc_->approval.approved && (doc_->approval.proofHash.empty() || doc_->approval.proofHash != proofDigest())) {
        doc_->invalidateApproval();
        approvalLabel_->setText("Proof changed. Approval cleared.");
    }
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
        auto* location = new QTableWidgetItem(QString::fromStdString(f.location));
        location->setData(Qt::UserRole,location->text());
        for (const auto& page : doc_->pages) {
            if (page.id != f.location && !f.location.starts_with(page.id+"/")) continue;
            location->setText(QString::fromStdString(page.name));
            for (const auto& o : page.objects) if (page.id+"/"+o.id==f.location) {
                auto date = o.metadata.count("isoDate") ? o.metadata.at("isoDate") : page.name;
                location->setText(QString::fromStdString(date+" · "+(o.text.empty()?o.name:o.text)));
                break;
            }
            break;
        }
        location->setToolTip(location->text()+"\n"+QString::fromStdString(f.remediation));
        preflightTable_->setItem(i, 2, location);
        preflightTable_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(f.message)));
    }
}

std::string PrintStudioDialog::proofDigest() const {
    const auto opts = currentOptions();
    auto settings = buildCmykExportOptions(*doc_, opts, opts.includeBleed, opts.includeCropMarks,
                                          opts.includeRegistrationMarks, opts.includeColorBar, opts.includeBindingMarks);
    export_engine::CmykPrepressReport report;
    export_engine::CmykPdfWriter::exportDocumentBytes(*doc_, *calendar_, settings, report);
    if (!report.ok) return {};
    return core::sha256Hex(report.sha256 + "/" + std::to_string(stockCombo_->currentIndex()) +
                           (duplexChk_->isChecked() ? "/duplex" : "/simplex"));
}

bool PrintStudioDialog::productionReady() {
    if (preflight::PreflightService::check(*doc_, *calendar_).hasBlockingErrors()) {
        runPreflight();
        QMessageBox::warning(this, "Production blocked", "Resolve the preflight errors before release.");
        return false;
    }
    if (doc_->approval.approved && doc_->approval.proofHash != proofDigest()) {
        doc_->invalidateApproval();
        approvalLabel_->setText("Proof changed. Approval cleared.");
        QMessageBox::warning(this, "Proof changed", "Review the changed artwork or output settings.");
        return false;
    }
    return true;
}

void PrintStudioDialog::exportPdf() {
    if (!productionReady()) return;
    QString path = QFileDialog::getSaveFileName(this, "Export Print PDF", projectName(*doc_) + ".pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    QString err;
    if (!export_engine::PdfExporter::exportDocumentPdf(path, *doc_, *calendar_, currentOptions(), err)) {
        QMessageBox::warning(this, "Export Failed", err);
        return;
    }
    QMessageBox::information(this, "Export Complete", "Multi-page vector PDF saved:\n" + path);
}

void PrintStudioDialog::exportCmykPdf() {
    if (!productionReady()) return;
    QString path = QFileDialog::getSaveFileName(this, "Export CMYK Prepress PDF",
                                                projectName(*doc_) + "-cmyk.pdf",
                                                "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    auto cmykOpts = buildCmykExportOptions(
        *doc_, baseOpts_,
        bleedChk_->isChecked(),
        cropChk_->isChecked(),
        regChk_->isChecked(),
        colorBarChk_->isChecked(),
        bindingChk_->isChecked());

    QString reportPath = path + ".prepress.json";
    auto rep = export_engine::CmykPdfWriter::exportDocumentToFile(
        path.toStdString(), *doc_, *calendar_, cmykOpts, reportPath.toStdString());
    if (!rep.ok) {
        QMessageBox::warning(this, "CMYK Export Failed", QString::fromStdString(rep.error));
        return;
    }
    QMessageBox::information(
        this, "CMYK Prepress Export Complete",
        QString("DeviceCMYK PDF saved (%1 page(s), %2 embedded image(s), %3 Unicode font(s)) with /MediaBox, /BleedBox, /TrimBox:\n%4\n\nReport: %5")
            .arg(rep.pageCount).arg(rep.embeddedImageCount).arg(rep.embeddedUnicodeFontCount)
            .arg(path, reportPath));
}

void PrintStudioDialog::exportImposedPdf() {
    if (!productionReady()) return;
    if (doc_->pages.empty()) return;
    QString path = QFileDialog::getSaveFileName(this, "Export Imposed PDF", projectName(*doc_) + "-imposed.pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    auto stocks = imposition::ImpositionService::builtInStocks();
    size_t idx = static_cast<size_t>(std::max(0, stockCombo_->currentIndex()));
    const auto& stock = stocks[idx];
    const auto& trim = doc_->pages.front().boxes.trimBox;
    auto man = imposition::ImpositionService::computeNUp(
        static_cast<int>(doc_->pages.size()), trim.w, trim.h, stock, duplexChk_->isChecked(), true,
        document::mmToUm(12) + (bleedChk_->isChecked() ? doc_->pages.front().boxes.bleedUm : 0)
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
    auto page=preflight::PreflightService::check(*doc_,*calendar_,{},int(currentPageIndex_));
    if(page.hasBlockingErrors()){
        runPreflight();
        QMessageBox::warning(this,"Page needs attention","Resolve the errors for this sheet before exporting.");
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, "Export Page SVG", projectName(*doc_) + ".svg", "SVG Files (*.svg)");
    if (path.isEmpty()) return;
    std::string err;
    if (!export_engine::SvgExporter::exportPageToFile(path.toStdString(), *doc_, currentPageIndex_, *calendar_, currentOptions(), err)) {
        QMessageBox::warning(this, "Export Failed", QString::fromStdString(err));
        return;
    }
    QMessageBox::information(this, "Export Complete", "Vector SVG saved:\n" + path);
}

void PrintStudioDialog::exportPngProof() {
    auto page=preflight::PreflightService::check(*doc_,*calendar_,{},int(currentPageIndex_));
    if(page.hasBlockingErrors()){
        runPreflight();
        QMessageBox::warning(this,"Page needs attention","Resolve the errors for this sheet before exporting.");
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, "Export PNG Proof", projectName(*doc_) + "-proof.png", "PNG Images (*.png)");
    if (path.isEmpty()) return;
    std::string svg = export_engine::PdfExporter::pageForQt(*doc_, currentPageIndex_, *calendar_, currentOptions());
    QSvgRenderer renderer(QByteArray(svg.data(), static_cast<int>(svg.size())));
    if (!renderer.isValid()) {
        QMessageBox::warning(this, "Proof failed", "Cannot render all artwork on this page.");
        return;
    }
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
    if (!productionReady()) return;
    QString who = approverEdit_->text().trimmed();
    if (who.isEmpty()) {
        QMessageBox::warning(this, "Approver Required", "Enter the approver name.");
        return;
    }
    std::string hash = proofDigest();
    if (hash.empty()) {
        QMessageBox::warning(this, "Approval blocked", "Cannot render all artwork in the proof.");
        return;
    }
    doc_->approval.approved = true;
    doc_->approval.approver = who.toStdString();
    doc_->approval.proofHash = hash;
    doc_->approval.timestampIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    approvalLabel_->setText(QString("Approved by %1 (%2…)").arg(who, QString::fromStdString(hash.substr(0, 8))));
}

// ---------- BatchDialog ----------

BatchDialog::BatchDialog(const document::Document* doc, const calendar::CalendarModel* calendar,
                         const export_engine::SvgExportOptions& options, QWidget* parent)
    : QDialog(parent), doc_(doc), calendar_(calendar), options_(options) {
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
    csvDirectory_ = QFileInfo(path).absolutePath();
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

batch::BatchReport BatchDialog::processClients(const QString& directory) const {
    return batch::BatchService::exportBatchToDirectory(
        *doc_, *calendar_, clients_, directory.toStdString(), csvDirectory_.toStdString(), options_,
        [this](const auto& variant, auto& options) {
            options = buildCmykExportOptions(variant, options_, options.includeBleed, options.includeCropMarks,
                                             options.includeRegistrationMarks, options.includeColorBar,
                                             options.includeBindingMarks);
        }, directory.isEmpty());
}

void BatchDialog::runDryMerge() {
    if (!doc_ || !calendar_ || clients_.empty()) return;
    auto rep = processClients({});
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
    auto rep = processClients(outDir);
    table_->setRowCount(static_cast<int>(rep.outcomes.size()));
    for (int i = 0; i < static_cast<int>(rep.outcomes.size()); ++i) {
        const auto& o = rep.outcomes[static_cast<size_t>(i)];
        table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(o.clientId)));
        table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(o.outputFilename)));
        table_->setItem(i, 3, new QTableWidgetItem(
            o.success ? QString("EXPORTED (%1…)").arg(QString::fromStdString(o.sha256.substr(0, 8)))
                      : QString::fromStdString("FAIL: " + o.error)));
    }
    if (!rep.error.empty()) {
        summaryLabel_->setText(QString::fromStdString(rep.error));
        QMessageBox::warning(this, "Batch Export", summaryLabel_->text());
        return;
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
    setWindowTitle("Calendar language and numerals");
    resize(540, 460);
    auto* lay = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    auto* language = new QComboBox(this);
    language->setObjectName("calendarLanguage");
    language->addItem("English", "en");
    language->addItem("Manipuri (Meitei Mayek)", "mni-Mtei");
    language->addItem("Manipuri (Bengali script)", "mni-Beng");
    language->addItem("Hindi", "hi-Deva");
    if (dict_) language->setCurrentIndex(std::max(0, language->findData(QString::fromStdString(dict_->locale))));
    auto* digits = new QComboBox(this);
    digits->setObjectName("calendarDigits");
    digits->addItems({"Latin", "Meitei Mayek", "Bengali", "Devanagari"});
    digits->setCurrentIndex(static_cast<int>(script));
    form->addRow("Month and weekday names", language);
    form->addRow("Date numerals", digits);
    previewLabel_ = new QLabel(this);
    auto preview = [this](int i) {
        script_ = static_cast<localization::NumeralScript>(i);
        previewLabel_->setText(QString::fromStdString(localization::formatNumerals("0123456789", script_)));
    };
    connect(digits, &QComboBox::currentIndexChanged, this, preview);
    preview(digits->currentIndex());
    form->addRow("Preview", previewLabel_);
    lay->addLayout(form);
    lay->addWidget(new QLabel("Holiday names use available CSV translations. Set Thaban separately.", this));
    table_ = new QTableWidget(this);
    table_->setColumnCount(2);
    table_->setHorizontalHeaderLabels({"Label", "Calendar text"});
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    lay->addWidget(table_, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    auto* apply = buttons->button(QDialogButtonBox::Apply);
    apply->setText("Apply to all pages");
    auto populate = [this, language, apply]() {
        const QString code = language->currentData().toString();
        QFile file(":/dictionaries/" + code + ".json");
        localization::Dictionary data;
        std::string error;
        table_->setRowCount(0);
        if (!file.open(QIODevice::ReadOnly) || !data.loadFromJsonString(file.readAll().toStdString(), error)) {
            apply->setEnabled(false);
            previewLabel_->setText("Language file unavailable");
            return;
        }
        apply->setEnabled(true);
        if (dict_ && (dict_->locale == data.locale || (dict_->locale.empty() && code == "en")))
            for (const auto& [key, value] : dict_->entries) data.entries[key] = value;
        auto row = [this, &data](const std::string& key) {
            int i = table_->rowCount();
            table_->insertRow(i);
            QString name = QString::fromStdString(key);
            if (name.startsWith("month."))
                name = QLocale::c().monthName(name.section('.', 1, 1).toInt());
            else if (name.startsWith("weekday.")) {
                int day = name.section('.', 1, 1).toInt();
                name = QLocale::c().dayName(day == 0 ? 7 : day) +
                       (name.endsWith(".short") ? " (header)" : " (full)");
            }
            auto* label = new QTableWidgetItem(name);
            label->setData(Qt::UserRole, QString::fromStdString(key));
            label->setFlags(label->flags() & ~Qt::ItemIsEditable);
            table_->setItem(i, 0, label);
            table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(data.lookup(key))));
        };
        for (int m = 1; m <= 12; ++m) row("month." + std::to_string(m));
        for (const auto& [key, value] : data.entries)
            if (!key.starts_with("month.")) row(key);
    };
    connect(language, &QComboBox::currentIndexChanged, this, populate);
    populate();
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this, [this, language]() {
        localization::Dictionary updated;
        updated.locale = language->currentData().toString().toStdString();
        for (int i = 0; i < table_->rowCount(); ++i) {
            auto text = table_->item(i, 1)->text().trimmed();
            if (text.isEmpty()) {
                table_->setCurrentCell(i, 1);
                table_->editItem(table_->item(i, 1));
                return;
            }
            updated.entries[table_->item(i, 0)->data(Qt::UserRole).toString().toStdString()] = text.toStdString();
        }
        if (dict_) *dict_ = std::move(updated);
        accept();
    });
    lay->addWidget(buttons);
}

// ---------- PrintProofDialog ----------

PrintProofDialog::PrintProofDialog(
    const document::Document* doc,
    const calendar::CalendarModel* calendar,
    size_t initialPageIndex,
    const export_engine::SvgExportOptions& baseOpts,
    QWidget* parent
) : QDialog(parent), doc_(doc), calendar_(calendar), pageIndex_(initialPageIndex), baseOpts_(baseOpts) {
    setWindowTitle("Print Proof & Prepress Preview — Omega Calendar Studio");
    resize(QSize(1080, 740).boundedTo(screen()->availableGeometry().size() - QSize(32, 64)));
    if (doc_ && !doc_->pages.empty() && pageIndex_ >= doc_->pages.size()) {
        pageIndex_ = 0;
    }

    auto* lay = new QVBoxLayout(this);

    // Top controls bar
    auto* top = new QHBoxLayout();
    auto* prevBtn = new QPushButton("Prev", this);
    prevBtn->setObjectName("secondaryBtn");
    pageCombo_ = new QComboBox(this);
    if (doc_) {
        for (size_t i = 0; i < doc_->pages.size(); ++i) {
            pageCombo_->addItem(QString("%1. %2").arg(i + 1).arg(QString::fromStdString(doc_->pages[i].name)));
        }
    }
    pageCombo_->setCurrentIndex(static_cast<int>(pageIndex_));
    auto* nextBtn = new QPushButton("Next", this);
    nextBtn->setObjectName("secondaryBtn");

    zoomCombo_ = new QComboBox(this);
    zoomCombo_->addItems({"Fit", "50%", "Print size", "150%"});
    zoomCombo_->setToolTip("Print size uses the screen’s reported physical DPI. Check a ruler before signing off.");

    bleedCropChk_ = new QCheckBox("Bleed && Crop", this);
    bleedCropChk_->setChecked(false);
    regColorChk_ = new QCheckBox("Registration && Color Bar", this);
    regColorChk_->setChecked(false);
    bindingFoldChk_ = new QCheckBox("Binding Marks", this);
    bindingFoldChk_->setChecked(false);
    spreadChk_ = new QCheckBox("2-Up Spread", this);
    spreadChk_->setChecked(false);
    spreadChk_->setEnabled(doc_ && doc_->pages.size() >= 2);

    top->addWidget(prevBtn);
    top->addWidget(pageCombo_);
    top->addWidget(nextBtn);
    top->addSpacing(8);
    top->addWidget(new QLabel("Zoom:", this));
    top->addWidget(zoomCombo_);
    top->addSpacing(8);
    top->addWidget(spreadChk_);
    top->addStretch(1);
    lay->addLayout(top);
    auto* marks = new QHBoxLayout();
    marks->addWidget(bleedCropChk_);
    marks->addWidget(regColorChk_);
    marks->addWidget(bindingFoldChk_);
    marks->addStretch(1);
    lay->addLayout(marks);

    // Scrollable proof preview
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(false);
    scroll->setAlignment(Qt::AlignCenter);
    scroll->setStyleSheet("QScrollArea { background-color: #1e293b; border: 1px solid #334155; }");
    previewLabel_ = new QLabel(scroll);
    previewLabel_->setAlignment(Qt::AlignCenter);
    previewLabel_->setStyleSheet("background: transparent;");
    scroll->setWidget(previewLabel_);
    lay->addWidget(scroll, 1);

    // Bottom summary & export buttons
    auto* bot = new QHBoxLayout();
    summaryLabel_ = new QLabel(this);
    summaryLabel_->setWordWrap(true);
    bot->addWidget(summaryLabel_, 1);

    auto* pdfBtn = new QPushButton("Export Print PDF…", this);
    pdfBtn->setObjectName("secondaryBtn");
    auto* cmykBtn = new QPushButton("Export CMYK Prepress PDF…", this);
    auto* closeBtn = new QPushButton("Close", this);
    closeBtn->setObjectName("secondaryBtn");
    bot->addWidget(pdfBtn);
    bot->addWidget(cmykBtn);
    bot->addWidget(closeBtn);
    lay->addLayout(bot);

    connect(prevBtn, &QPushButton::clicked, this, [this]() {
        if (pageIndex_ > 0) {
            --pageIndex_;
            pageCombo_->setCurrentIndex(static_cast<int>(pageIndex_));
        }
    });
    connect(nextBtn, &QPushButton::clicked, this, [this]() {
        if (doc_ && pageIndex_ + 1 < doc_->pages.size()) {
            ++pageIndex_;
            pageCombo_->setCurrentIndex(static_cast<int>(pageIndex_));
        }
    });
    connect(pageCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx >= 0 && doc_ && static_cast<size_t>(idx) < doc_->pages.size()) {
            pageIndex_ = static_cast<size_t>(idx);
            renderProof();
        }
    });
    connect(zoomCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { renderProof(); });
    connect(bleedCropChk_, &QCheckBox::toggled, this, [this](bool) { renderProof(); });
    connect(regColorChk_, &QCheckBox::toggled, this, [this](bool) { renderProof(); });
    connect(bindingFoldChk_, &QCheckBox::toggled, this, [this](bool) { renderProof(); });
    connect(spreadChk_, &QCheckBox::toggled, this, [this](bool) { renderProof(); });
    connect(pdfBtn, &QPushButton::clicked, this, &PrintProofDialog::exportPdf);
    connect(cmykBtn, &QPushButton::clicked, this, &PrintProofDialog::exportCmykPdf);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    QTimer::singleShot(0, this, &PrintProofDialog::renderProof);
}

void PrintProofDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (zoomCombo_ && zoomCombo_->currentIndex() == 0 && !refitPending_) {
        refitPending_ = true;
        QTimer::singleShot(60, this, [this] {
            refitPending_ = false;
            if (zoomCombo_->currentIndex() == 0) renderProof();
        });
    }
}

export_engine::SvgExportOptions PrintProofDialog::currentOptions() const {
    auto opts = baseOpts_;
    opts.includeBleed = bleedCropChk_->isChecked();
    opts.includeCropMarks = bleedCropChk_->isChecked();
    opts.includeRegistrationMarks = regColorChk_->isChecked();
    opts.includeColorBar = regColorChk_->isChecked();
    opts.includeBindingMarks = opts.includeFoldLines = bindingFoldChk_->isChecked();
    return opts;
}

void PrintProofDialog::renderProof() {
    if (!doc_ || !calendar_ || doc_->pages.empty()) {
        previewLabel_->setText("No pages to preview.");
        return;
    }
    auto opts = currentOptions();
    bool showSpread = spreadChk_->isChecked() && (pageIndex_ + 1 < doc_->pages.size());

    auto renderOne = [&](size_t idx) -> QImage {
        std::string svg = export_engine::PdfExporter::pageForQt(*doc_, idx, *calendar_, opts);
        QSvgRenderer renderer(QByteArray(svg.data(), static_cast<int>(svg.size())));
        if (!renderer.isValid()) return {};
        QSize sz = renderer.defaultSize();
        if (sz.isEmpty()) sz = QSize(800, 1100);
        int zIdx = zoomCombo_->currentIndex();
        double scale = 1.0;
        if (zIdx == 0) {
            auto* viewport = previewLabel_->parentWidget();
            double maxW = showSpread ? (viewport->width() - 24) / 2.0 : viewport->width() - 8;
            double maxH = viewport->height() - 8;
            scale = std::min(maxW / sz.width(), maxH / sz.height());
        } else {
            const auto& boxes=doc_->pages[idx].boxes;
            const double bleed=opts.includeBleed ? document::umToMm(boxes.bleedUm) : 0;
            const double marks=opts.includeCropMarks || opts.includeRegistrationMarks || opts.includeColorBar ? 12 : 0;
            const double width=document::umToMm(boxes.trimBox.w)+2*(bleed+marks);
            scale=width*screen()->physicalDotsPerInchX()/25.4/sz.width()*(zIdx==1 ? 0.5 : zIdx==3 ? 1.5 : 1.0);
        }
        scale=std::clamp(scale,0.001,6000.0/std::max(sz.width(),sz.height()));
        int outW = std::max(1,int(std::lround(sz.width()*scale)));
        int outH = std::max(1,int(std::lround(sz.height()*scale)));
        QImage img(outW, outH, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        renderer.render(&p);
        p.end();
        return img;
    };

    QImage leftImg = renderOne(pageIndex_);
    QImage rightImg = showSpread ? renderOne(pageIndex_ + 1) : QImage();
    if (leftImg.isNull() || (showSpread && rightImg.isNull())) {
        previewLabel_->setText("Cannot render all artwork on this page.");
        previewLabel_->adjustSize();
        return;
    }
    QImage out;
    if (showSpread) {
        int gap = 16;
        out = QImage(leftImg.width() + gap + rightImg.width(),
                     std::max(leftImg.height(), rightImg.height()),
                     QImage::Format_ARGB32_Premultiplied);
        out.fill(QColor("#0f172a"));
        QPainter p(&out);
        p.drawImage(0, 0, leftImg);
        p.drawImage(leftImg.width() + gap, 0, rightImg);
        p.end();
    } else {
        out = std::move(leftImg);
    }

    previewLabel_->setPixmap(QPixmap::fromImage(out));
    previewLabel_->resize(out.size());

    const auto& pg = doc_->pages[pageIndex_];
    double trimW = document::umToMm(pg.boxes.trimBox.w);
    double trimH = document::umToMm(pg.boxes.trimBox.h);
    double bleedMm = opts.includeBleed ? document::umToMm(pg.boxes.bleedUm) : 0.0;
    auto rep = preflight::PreflightService::check(*doc_, *calendar_);
    summaryLabel_->setText(
        QString("Trim: %1×%2 mm | Bleed: %3 mm | Pages: %4 | Preflight: %5 error(s), %6 warning(s)")
            .arg(trimW, 0, 'f', 1).arg(trimH, 0, 'f', 1).arg(bleedMm, 0, 'f', 1)
            .arg(doc_->pages.size()).arg(rep.errorCount()).arg(rep.warningCount()));
}

void PrintProofDialog::exportPdf() {
    if (!doc_ || !calendar_) return;
    QString path = QFileDialog::getSaveFileName(
        this, "Export Print PDF", projectName(*doc_) + ".pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    QString err;
    if (!export_engine::PdfExporter::exportDocumentPdf(path, *doc_, *calendar_, currentOptions(), err)) {
        QMessageBox::warning(this, "Export Failed", err);
        return;
    }
    QMessageBox::information(this, "Export Complete", "Multi-page vector PDF saved:\n" + path);
}

void PrintProofDialog::exportCmykPdf() {
    if (!doc_ || !calendar_) return;
    QString path = QFileDialog::getSaveFileName(
        this, "Export CMYK Prepress PDF", projectName(*doc_) + "-cmyk.pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    auto cmykOpts = buildCmykExportOptions(
        *doc_, baseOpts_,
        bleedCropChk_->isChecked(),
        bleedCropChk_->isChecked(),
        regColorChk_->isChecked(),
        regColorChk_->isChecked(),
        bindingFoldChk_->isChecked());
    QString reportPath = path + ".prepress.json";
    auto rep = export_engine::CmykPdfWriter::exportDocumentToFile(
        path.toStdString(), *doc_, *calendar_, cmykOpts, reportPath.toStdString());
    if (!rep.ok) {
        QMessageBox::warning(this, "CMYK Export Failed", QString::fromStdString(rep.error));
        return;
    }
    QMessageBox::information(
        this, "CMYK Prepress Export Complete",
        QString("DeviceCMYK PDF saved (%1 page(s), %2 embedded image(s), %3 Unicode font(s)):\n%4\n\nReport: %5")
            .arg(rep.pageCount).arg(rep.embeddedImageCount).arg(rep.embeddedUnicodeFontCount)
            .arg(path, reportPath));
}

// ---------- ShortcutsDialog ----------

ShortcutsDialog::ShortcutsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Keyboard Shortcuts — Omega Calendar Studio");
    resize(680, 560);

    auto* lay = new QVBoxLayout(this);
    auto* hdr = new QLabel("Photoshop-style shortcuts. Single-key tool shortcuts automatically pause while editing text.", this);
    hdr->setStyleSheet("color: #9ca3af;");
    lay->addWidget(hdr);

    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText("Search shortcuts (e.g. font, zoom, layer, crop)...");
    lay->addWidget(searchEdit_);

    table_ = new QTableWidget(this);
    table_->setColumnCount(3);
    table_->setHorizontalHeaderLabels({"Category", "Action", "Shortcut"});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->verticalHeader()->setVisible(false);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setAlternatingRowColors(true);

    struct Entry { const char* cat; const char* action; const char* key; };
    static constexpr Entry kEntries[] = {
        // Tools
        {"Tools", "Move / Select / Transform Tool", "V"},
        {"Tools", "Type Tool (click existing text to edit)", "T"},
        {"Tools", "Rectangle Shape Tool", "U / R"},
        {"Tools", "Ellipse / Badge Tool", "E"},
        {"Tools", "Image Frame Tool", "I"},
        {"Tools", "Crop / Pan Inside Image", "C"},
        {"Tools", "Insert Calendar Table Tool (data-only)", "G"},
        {"Tools", "Hand Tool (Pan Canvas)", "H  (or hold Space)"},
        {"Tools", "Zoom Tool (Alt+click or Right-click to zoom out)", "Z"},
        {"Tools", "Finish Editing / Return to Select", "Esc"},

        // Typography
        {"Typography", "Increase Font Size (+2 pt)", "Ctrl + Shift + >"},
        {"Typography", "Decrease Font Size (-2 pt)", "Ctrl + Shift + <"},
        {"Typography", "Toggle Bold", "Ctrl + B"},
        {"Typography", "Toggle Italic", "Ctrl + I"},
        {"Typography", "Toggle Underline", "Ctrl + U"},
        {"Typography", "Align Text Left", "Ctrl + Shift + L"},
        {"Typography", "Align Text Center", "Ctrl + Shift + C"},
        {"Typography", "Align Text Right", "Ctrl + Shift + R"},
        {"Typography", "Justify Paragraph", "Ctrl + Shift + J"},
        {"Typography", "Toggle All Caps", "Ctrl + Shift + K"},
        {"Typography", "Toggle Small Caps", "Ctrl + Shift + H"},
        {"Typography", "Tracking ±5%", "Alt + Right / Alt + Left"},
        {"Typography", "Leading ±5%", "Alt + Down / Alt + Up"},
        {"Typography", "Copy / Paste Type Style", "Ctrl + Alt + C / Ctrl + Alt + V"},
        {"Typography", "Edit Text on Canvas", "Double-click text"},
        {"View", "CMYK Soft Proof (FOGRA39L)", "Ctrl + Shift + Y"},

        // Selection & Editing
        {"Edit", "Undo", "Ctrl + Z"},
        {"Edit", "Redo", "Ctrl + Shift + Z  /  Ctrl + Y"},
        {"Edit", "Copy Selected Object", "Ctrl + C"},
        {"Edit", "Cut Selected Object", "Ctrl + X"},
        {"Edit", "Paste Object (+6 mm offset)", "Ctrl + V"},
        {"Edit", "Duplicate Layer / Object", "Ctrl + J  /  Ctrl + D"},
        {"Edit", "Group Selected Layers", "Ctrl + G"},
        {"Edit", "Ungroup Selected Layers", "Ctrl + Shift + G"},
        {"Edit", "Clone-Drag Object", "Alt + Drag"},
        {"Edit", "Select Single Member Inside Group", "Alt + Click"},
        {"Edit", "Axis-Lock Drag / 15° Snap Rotate", "Shift + Drag"},
        {"Edit", "Select All Unlocked Objects", "Ctrl + A"},
        {"Edit", "Deselect All", "Ctrl + Shift + A"},
        {"Edit", "Delete Selected", "Delete  /  Backspace"},
        {"Edit", "Nudge 1 mm / 5 mm / 0.5 mm", "Arrows / Shift+Arrows / Alt+Arrows"},

        // Layers & Order
        {"Layers", "Bring Forward One Step", "Ctrl + ]"},
        {"Layers", "Send Backward One Step", "Ctrl + ["},
        {"Layers", "Bring to Front", "Ctrl + Shift + ]"},
        {"Layers", "Send to Back", "Ctrl + Shift + ["},
        {"Layers", "Lock / Unlock Selected", "Ctrl + L"},
        {"Layers", "Hide / Show Selected", "Ctrl + ,"},
        {"Layers", "Set Opacity (10%..90%, 100%)", "1 .. 9,  0"},

        // View & Guides
        {"View", "Fit Page to Window", "Ctrl + 0"},
        {"View", "Actual Size (100%)", "Ctrl + 1"},
        {"View", "Zoom In / Out", "Ctrl + + / Ctrl + - / Alt+Wheel"},
        {"View", "Toggle Rulers", "Ctrl + R"},
        {"View", "Toggle Column & Center Guides", "Ctrl + ;"},
        {"View", "Toggle Snap Grid", "Ctrl + '"},
        {"View", "Toggle All Guides & Marks (Extras)", "Ctrl + H"},
        {"View", "Hide / Show Panels (Full Canvas)", "Tab"},
        {"View", "Show / Focus Inspector Properties", "F6"},
        {"View", "Show / Focus Layers Panel", "F7"},

        // Navigation & File
        {"File", "New Calendar Project", "Ctrl + N"},
        {"File", "Open .ocal Project", "Ctrl + O"},
        {"File", "Save Project", "Ctrl + S"},
        {"File", "Save Project As…", "Ctrl + Shift + S"},
        {"File", "Live Print Proof & 2-Up Spread", "Ctrl + Shift + P"},
        {"File", "Print Studio / CMYK PDF Export", "Ctrl + P"},
        {"File", "Previous / Next Page", "Page Up / Page Down"},
        {"Text", "Cycle on-canvas typing language", "Ctrl + Space"},
        {"Text", "Meitei Mayek, Bengali and Hindi keyboard", "Ctrl + Alt + K"},
        {"Help", "Open Keyboard Shortcuts", "F1  /  Ctrl + /  /  ?"},
    };

    const int count = static_cast<int>(sizeof(kEntries) / sizeof(kEntries[0]));
    table_->setRowCount(count);
    for (int i = 0; i < count; ++i) {
        table_->setItem(i, 0, new QTableWidgetItem(kEntries[i].cat));
        table_->setItem(i, 1, new QTableWidgetItem(kEntries[i].action));
        auto* kItem = new QTableWidgetItem(kEntries[i].key);
        QFont kf = kItem->font();
        kf.setBold(true);
        kItem->setFont(kf);
        kItem->setForeground(QColor("#93c5fd"));
        table_->setItem(i, 2, kItem);
    }
    lay->addWidget(table_, 1);

    connect(searchEdit_, &QLineEdit::textChanged, this, [this](const QString& q) {
        QString needle = q.trimmed().toLower();
        for (int r = 0; r < table_->rowCount(); ++r) {
            bool match = needle.isEmpty();
            for (int c = 0; c < 3 && !match; ++c) {
                if (auto* it = table_->item(r, c)) {
                    if (it->text().toLower().contains(needle)) match = true;
                }
            }
            table_->setRowHidden(r, !match);
        }
    });

    auto* closeBtn = new QPushButton("Close", this);
    closeBtn->setObjectName("secondaryBtn");
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignRight);
}

// ---------- InsertCalendarTableDialog ----------

InsertCalendarTableDialog::InsertCalendarTableDialog(
    int defaultYear,
    int defaultStartMonth,
    int defaultMonthCount,
    QWidget* parent,
    size_t activeHolidayCount,
    size_t activeThabanCount
)
    : QDialog(parent),
      activeHolCount_(activeHolidayCount),
      activeThabanCount_(activeThabanCount) {
    setWindowTitle("Insert Calendar Table");
    resize(600, std::min(750, screen()->availableGeometry().height() - 70));
    auto* shell = new QVBoxLayout(this);
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("propsScroll");
    scroll->setWidgetResizable(true);
    auto* body = new QWidget;
    scroll->setWidget(body);
    shell->addWidget(scroll);
    auto* lay = new QVBoxLayout(body);
    lay->setSpacing(10);

    auto* info = new QLabel(
        "Choose the dates and layout. You can edit each label and cell on the canvas.",
        this);
    info->setWordWrap(true);
    info->setStyleSheet("color: #60a5fa; background: rgba(59,130,246,0.10); border: 1px solid rgba(96,165,250,0.30); border-radius: 6px; padding: 8px; font-size: 11px;");
    lay->addWidget(info);

    auto* rangeBox = new QGroupBox("CALENDAR DATA", this);
    auto* rf = new QFormLayout(rangeBox);
    rf->setSpacing(6);
    yearSpin_ = new QSpinBox(rangeBox); yearSpin_->setRange(1900, 2199); yearSpin_->setValue(defaultYear);
    startMonthSpin_ = new QComboBox(rangeBox);
    for (int month = 1; month <= 12; ++month)
        startMonthSpin_->addItem(QLocale().monthName(month), month);
    startMonthSpin_->setCurrentIndex(std::clamp(defaultStartMonth, 1, 12) - 1);
    monthCountCombo_ = new QComboBox(rangeBox);
    monthCountCombo_->addItem("1 month", 1);
    monthCountCombo_->addItem("2 months", 2);
    monthCountCombo_->addItem("3 months", 3);
    monthCountCombo_->addItem("4 months", 4);
    monthCountCombo_->addItem("6 months", 6);
    monthCountCombo_->addItem("12 months (Full Year)", 12);
    int mi = monthCountCombo_->findData(defaultMonthCount);
    monthCountCombo_->setCurrentIndex(mi >= 0 ? mi : 0);

    layoutCombo_ = new QComboBox(rangeBox);
    layoutCombo_->addItem("1 × 1 (Single Month)", "1x1");
    layoutCombo_->addItem("2 × 1 (Two Columns)", "2x1");
    layoutCombo_->addItem("3 × 1 (Quarter Strip)", "3x1");
    layoutCombo_->addItem("2 × 2 (Four Months)", "2x2");
    layoutCombo_->addItem("3 × 2 (Half Year)", "3x2");
    layoutCombo_->addItem("4 × 3 (Annual Grid)", "4x3");
    layoutCombo_->addItem("3 × 4 (Annual portrait)", "3x4");
    layoutCombo_->addItem("1 × 3 (Slim quarterly)", "1x3");

    weekStartCombo_ = new QComboBox(rangeBox);
    weekStartCombo_->addItems({"Sunday", "Monday"});

    rowModeCombo_ = new QComboBox(rangeBox);
    rowModeCombo_->addItem("Auto (5 or 6 rows)", "auto");
    rowModeCombo_->addItem("Fixed 6 Rows", "fixed6");
    rowModeCombo_->addItem("Compact 5-Row Wrap (24/31)", "compact5");

    numeralCombo_ = new QComboBox(rangeBox);
    numeralCombo_->addItems({"Latin (0-9)", "Meitei Mayek (꯰-꯹)", "Bengali (০-৯)", "Devanagari (०-९)"});

    thabanScriptCombo_ = new QComboBox(rangeBox);
    thabanScriptCombo_->addItems({"Meitei Mayek", "Bengali", "English"});

    gridModeCombo_ = new QComboBox(rangeBox);
    gridModeCombo_->addItem("Grid Boxes (Transparent, Hairline)", static_cast<int>(document::TableGridMode::GridBoxes));
    gridModeCombo_->addItem("Horizontal Lines Only", static_cast<int>(document::TableGridMode::HorizontalLines));
    gridModeCombo_->addItem("Borderless (Text Only)", static_cast<int>(document::TableGridMode::Borderless));

    dateSizeCombo_ = new QComboBox(rangeBox);
    dateSizeCombo_->addItem("Large — Fill Cell (Default)", 1.0);
    dateSizeCombo_->addItem("Extra Large — Hero Cell (115%)", 1.15);
    dateSizeCombo_->addItem("Medium (75%)", 0.75);
    dateSizeCombo_->addItem("Compact (55%)", 0.55);

    auto populatePosCombo = [](QComboBox* cb, document::CellLabelPlacement defPos) {
        using P = document::CellLabelPlacement;
        cb->addItem("Top — Left",                      static_cast<int>(P::TopLeft));
        cb->addItem("Top — Right",                     static_cast<int>(P::TopRight));
        cb->addItem("Top — Center",                    static_cast<int>(P::TopCenter));
        cb->addItem("Bottom — Left",                   static_cast<int>(P::BottomLeft));
        cb->addItem("Bottom — Right",                  static_cast<int>(P::BottomRight));
        cb->addItem("Bottom — Center",                 static_cast<int>(P::BottomCenter));
        cb->addItem("Left Edge — Rotated -90° (Up)",   static_cast<int>(P::LeftRotatedCCW));
        cb->addItem("Left Edge — Rotated +90° (Down)", static_cast<int>(P::LeftRotatedCW));
        cb->addItem("Right Edge — Rotated +90° (Down)",static_cast<int>(P::RightRotatedCW));
        cb->addItem("Right Edge — Rotated -90° (Up)",  static_cast<int>(P::RightRotatedCCW));
        int idx = cb->findData(static_cast<int>(defPos));
        if (idx >= 0) cb->setCurrentIndex(idx);
    };
    thabanPosCombo_ = new QComboBox(rangeBox);
    populatePosCombo(thabanPosCombo_, document::CellLabelPlacement::TopRight);
    holidayPosCombo_ = new QComboBox(rangeBox);
    populatePosCombo(holidayPosCombo_, document::CellLabelPlacement::BottomCenter);

    targetCombo_ = new QComboBox(rangeBox);
    targetCombo_->addItem("Insert on Current Page", "current");
    targetCombo_->addItem("Generate Across All Pages", "all");

    auto* row1 = new QHBoxLayout();
    row1->addWidget(yearSpin_);
    row1->addWidget(new QLabel("Start Month:", rangeBox));
    row1->addWidget(startMonthSpin_);
    rf->addRow("Year:", row1);
    rf->addRow("Months:", monthCountCombo_);
    rf->addRow("Arrangement:", layoutCombo_);
    rf->addRow("Week Start:", weekStartCombo_);
    rf->addRow("Row Mode:", rowModeCombo_);
    rf->addRow("Numerals:", numeralCombo_);
    rf->addRow("Date Size:", dateSizeCombo_);
    rf->addRow("Thaban Script:", thabanScriptCombo_);
    rf->addRow("Thaban Position:", thabanPosCombo_);
    rf->addRow("Holiday Position:", holidayPosCombo_);
    rf->addRow("Grid Structure:", gridModeCombo_);
    rf->addRow("Placement:", targetCombo_);
    lay->addWidget(rangeBox);

    auto syncLayoutForCount = [this]() {
        int mc = monthCountCombo_->currentData().toInt();
        QString key = "1x1";
        if (mc == 2) key = "2x1";
        else if (mc == 3) key = "3x1";
        else if (mc == 4) key = "2x2";
        else if (mc == 6) key = "3x2";
        else if (mc >= 12) key = "4x3";
        int idx = layoutCombo_->findData(key);
        if (idx >= 0) layoutCombo_->setCurrentIndex(idx);
    };
    connect(monthCountCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, syncLayoutForCount);
    syncLayoutForCount();

    auto* incBox = new QGroupBox("DATA ELEMENTS && CSV DATASETS", this);
    auto* incLay = new QVBoxLayout(incBox);
    incLay->setSpacing(6);
    auto* ig = new QGridLayout();
    ig->setSpacing(6);
    chkMonthTitle_     = new QCheckBox("Month Header", incBox); chkMonthTitle_->setChecked(true);
    chkBilingMonth_    = new QCheckBox("Bilingual Month / Lunar Range", incBox); chkBilingMonth_->setChecked(true);
    chkWeekdayRow_     = new QCheckBox("Weekday Row", incBox); chkWeekdayRow_->setChecked(true);
    chkBilingWeekdays_ = new QCheckBox("Bilingual Weekdays", incBox); chkBilingWeekdays_->setChecked(true);
    chkDateNumbers_    = new QCheckBox("Date Numbers", incBox); chkDateNumbers_->setChecked(true);
    chkCellBoxes_      = new QCheckBox("Cell Boxes / Rules", incBox); chkCellBoxes_->setChecked(true);
    chkHolidays_       = new QCheckBox("Holidays (in cell)", incBox); chkHolidays_->setChecked(true);
    chkThaban_         = new QCheckBox("Thaban Lunar Labels", incBox); chkThaban_->setChecked(true);
    chkIsoWeeks_       = new QCheckBox("ISO Week Numbers", incBox); chkIsoWeeks_->setChecked(false);
    chkAdjacentDates_  = new QCheckBox("Adjacent Month Dates", incBox); chkAdjacentDates_->setChecked(false);
    chkLegend_         = new QCheckBox("Holiday Legend List", incBox); chkLegend_->setChecked(false);

    connect(chkThaban_, &QCheckBox::toggled, thabanPosCombo_, &QComboBox::setEnabled);
    connect(chkHolidays_, &QCheckBox::toggled, holidayPosCombo_, &QComboBox::setEnabled);
    connect(chkDateNumbers_, &QCheckBox::toggled, dateSizeCombo_, &QComboBox::setEnabled);

    ig->addWidget(chkMonthTitle_,     0, 0); ig->addWidget(chkBilingMonth_,    0, 1);
    ig->addWidget(chkWeekdayRow_,     1, 0); ig->addWidget(chkBilingWeekdays_, 1, 1);
    ig->addWidget(chkDateNumbers_,    2, 0); ig->addWidget(chkCellBoxes_,      2, 1);
    ig->addWidget(chkHolidays_,       3, 0); ig->addWidget(chkThaban_,         3, 1);
    ig->addWidget(chkIsoWeeks_,       4, 0); ig->addWidget(chkAdjacentDates_,  4, 1);
    ig->addWidget(chkLegend_,         5, 0);
    incLay->addLayout(ig);

    auto* csvRow = new QHBoxLayout();
    csvRow->setSpacing(6);
    holCsvBtn_ = new QPushButton("Load Holidays CSV…", incBox);
    holCsvBtn_->setObjectName("secondaryBtn");
    connect(holCsvBtn_, &QPushButton::clicked, this, &InsertCalendarTableDialog::browseHolidayCsv);
    thabanCsvBtn_ = new QPushButton("Load Thaban CSV…", incBox);
    thabanCsvBtn_->setObjectName("secondaryBtn");
    connect(thabanCsvBtn_, &QPushButton::clicked, this, &InsertCalendarTableDialog::browseThabanCsv);
    csvRow->addWidget(holCsvBtn_, 1);
    csvRow->addWidget(thabanCsvBtn_, 1);
    incLay->addLayout(csvRow);

    datasetStatusLbl_ = new QLabel(incBox);
    datasetStatusLbl_->setWordWrap(true);
    incLay->addWidget(datasetStatusLbl_);
    lay->addWidget(incBox);

    connect(yearSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
        refreshDatasetStatus();
    });
    refreshDatasetStatus();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText("Insert Table Layers");
    connect(startMonthSpin_,&QComboBox::currentIndexChanged,this,[this]{refreshDatasetStatus();});
    for (auto* check : {chkHolidays_,chkThaban_,chkLegend_})
        if (check) connect(check,&QCheckBox::toggled,this,[this]{refreshDatasetStatus();});
    connect(monthCountCombo_,&QComboBox::currentIndexChanged,this,[this]{refreshDatasetStatus();});
    connect(buttons,&QDialogButtonBox::accepted,this,[this] {
        refreshDatasetStatus();
        if (datasetStatusLbl_->property("missing").toBool()) {
            QMessageBox::warning(this,"Missing calendar data",datasetStatusLbl_->text()+
                "\nLoad matching CSV files or uncheck the missing layers.");
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    shell->addWidget(buttons);
}

void InsertCalendarTableDialog::refreshDatasetStatus() {
    if (!datasetStatusLbl_ || !chkHolidays_ || !chkThaban_) return;
    const auto info = coverage(QDate(startYear(),startMonth(),1),monthCountCombo_->currentData().toInt(),
        hasCustomHolidays_ ? customHolidayRep_.holidays : holidays_,
        hasCustomThaban_ ? customThabanRep_.thaban : lunar_,
        chkHolidays_->isChecked() || (chkLegend_ && chkLegend_->isChecked()),chkThaban_->isChecked());
    datasetStatusLbl_->setWordWrap(true);
    datasetStatusLbl_->setText(info.holidays+"\n"+info.lunar+"\n"+
        (info.missing.empty() ? "Check the holiday list against your source." : info.missing.join(" · ")));
    datasetStatusLbl_->setStyleSheet(info.missing.empty() ? "color:#b9d5ff;" : "color:#fbbf24;");
    datasetStatusLbl_->setProperty("missing",!info.missing.empty());
}

bool InsertCalendarTableDialog::loadHolidayCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut) {
    int yr = yearSpin_ ? yearSpin_->value() : 2027;
    auto rep = datasets::DatasetService::previewImport(
        csvBytes, {}, datasets::DatasetKind::Holiday, yr, sourceName.toStdString());
    if (rep.hasErrors() || rep.holidays.empty()) {
        QString msg = rep.findings.empty()
                          ? QStringLiteral("No valid holiday rows found in CSV.")
                          : QString::fromStdString(rep.findings.front().message);
        if (rep.hasErrors()) {
            msg="Import stopped. Correct the following rows and try again.";
            for (auto& issue:rep.findings) if (issue.severity==datasets::Severity::Error)
                msg+=QString("\nRow %1 · %2").arg(issue.rowNumber).arg(QString::fromStdString(issue.message));
        }
        if (errOut) *errOut = msg;
        return false;
    }
    customHolidayRep_ = std::move(rep);
    hasCustomHolidays_ = true;
    if (chkHolidays_) chkHolidays_->setChecked(true);
    refreshDatasetStatus();
    return true;
}

bool InsertCalendarTableDialog::loadThabanCsvBytes(const std::string& csvBytes, const QString& sourceName, QString* errOut) {
    int yr = yearSpin_ ? yearSpin_->value() : 2027;
    auto rep = datasets::DatasetService::previewImport(
        csvBytes, {}, datasets::DatasetKind::Thaban, yr, sourceName.toStdString());
    if (rep.hasErrors() || rep.thaban.empty()) {
        QString msg = rep.findings.empty()
                          ? QStringLiteral("No valid Thaban lunar rows found in CSV.")
                          : QString::fromStdString(rep.findings.front().message);
        if (rep.hasErrors()) {
            msg="Import stopped. Correct the following rows and try again.";
            for (auto& issue:rep.findings) if (issue.severity==datasets::Severity::Error)
                msg+=QString("\nRow %1 · %2").arg(issue.rowNumber).arg(QString::fromStdString(issue.message));
        }
        if (errOut) *errOut = msg;
        return false;
    }
    customThabanRep_ = std::move(rep);
    hasCustomThaban_ = true;
    if (chkThaban_) chkThaban_->setChecked(true);
    refreshDatasetStatus();
    return true;
}

void InsertCalendarTableDialog::browseHolidayCsv() {
    QString path = QFileDialog::getOpenFileName(this, "Select Holidays CSV File", "", "CSV Files (*.csv);;All Files (*)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import Error", "Could not open file: " + path);
        return;
    }
    QByteArray bytes = f.readAll();
    QString err;
    if (!loadHolidayCsvBytes(std::string(bytes.constData(), static_cast<size_t>(bytes.size())),
                             QFileInfo(path).fileName(), &err)) {
        QMessageBox::warning(this, "Holidays CSV Error", err);
    }
}

void InsertCalendarTableDialog::browseThabanCsv() {
    QString path = QFileDialog::getOpenFileName(this, "Select Thaban Lunar CSV File", "", "CSV Files (*.csv);;All Files (*)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import Error", "Could not open file: " + path);
        return;
    }
    QByteArray bytes = f.readAll();
    QString err;
    if (!loadThabanCsvBytes(std::string(bytes.constData(), static_cast<size_t>(bytes.size())),
                            QFileInfo(path).fileName(), &err)) {
        QMessageBox::warning(this, "Thaban CSV Error", err);
    }
}

document::CalendarTableOptions InsertCalendarTableDialog::tableOptions() const {
    document::CalendarTableOptions o;
    o.monthCount = monthCountCombo_->currentData().toInt();
    QString lk = layoutCombo_->currentData().toString();
    if (lk == "2x1")      { o.cols = 2; o.rows = 1; }
    else if (lk == "3x1") { o.cols = 3; o.rows = 1; }
    else if (lk == "2x2") { o.cols = 2; o.rows = 2; }
    else if (lk == "3x2") { o.cols = 3; o.rows = 2; }
    else if (lk == "3x4") { o.cols = 3; o.rows = 4; }
    else if (lk == "1x3") { o.cols = 1; o.rows = 3; }
    else if (lk == "4x3") { o.cols = 4; o.rows = 3; }
    else                  { o.cols = 1; o.rows = 1; }
    o.gridMode = static_cast<document::TableGridMode>(gridModeCombo_->currentData().toInt());
    o.dateSizeScale = dateSizeCombo_ ? dateSizeCombo_->currentData().toDouble() : 1.0;
    o.thabanPlacement = static_cast<document::CellLabelPlacement>(thabanPosCombo_->currentData().toInt());
    o.holidayPlacement = static_cast<document::CellLabelPlacement>(holidayPosCombo_->currentData().toInt());
    o.includeMonthTitle = chkMonthTitle_->isChecked();
    o.includeBilingualMonth = chkBilingMonth_->isChecked();
    o.includeWeekdayRow = chkWeekdayRow_->isChecked();
    o.includeBilingualWeekdays = chkBilingWeekdays_->isChecked();
    o.includeDateNumbers = chkDateNumbers_->isChecked();
    o.includeCellBoxes = chkCellBoxes_->isChecked();
    o.includeHolidays = chkHolidays_->isChecked();
    o.includeThaban = chkThaban_->isChecked();
    o.includeIsoWeeks = chkIsoWeeks_->isChecked();
    o.includeAdjacentDates = chkAdjacentDates_->isChecked();
    o.includeLegend = chkLegend_->isChecked();
    o.numeralScript = static_cast<localization::NumeralScript>(numeralCombo_->currentIndex());
    int ti = thabanScriptCombo_->currentIndex();
    o.thabanScript = (ti == 0) ? localization::LocaleId::MniMtei
                               : (ti == 1 ? localization::LocaleId::MniBeng : localization::LocaleId::En);
    o.secondaryWeekdayLocale = o.thabanScript;
    return o;
}

int InsertCalendarTableDialog::startYear() const { return yearSpin_->value(); }
int InsertCalendarTableDialog::startMonth() const { return startMonthSpin_->currentData().toInt(); }
calendar::WeekStart InsertCalendarTableDialog::weekStart() const {
    return weekStartCombo_->currentIndex() == 1 ? calendar::WeekStart::Monday : calendar::WeekStart::Sunday;
}
bool InsertCalendarTableDialog::fixedSixRows() const {
    return rowModeCombo_->currentData().toString() == "fixed6";
}
bool InsertCalendarTableDialog::compactFiveRowWrap() const {
    return rowModeCombo_->currentData().toString() == "compact5";
}
bool InsertCalendarTableDialog::applyAllPages() const {
    return targetCombo_->currentData().toString() == "all";
}

} // namespace omega::ui
