#include <QDoubleSpinBox>
#include "ui/press_output.hpp"
#include <QStandardPaths>
#include "export/pdf_exporter.hpp"
#include "core/sha256.hpp"
#include "ui/main_window.hpp"
#include "ui/vector_path.hpp"
#include "document/ocal_archive.hpp"
#include "export/svg_exporter.hpp"
#include "preflight/preflight_service.hpp"
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <algorithm>
#include <set>

namespace omega::ui {
namespace {
void controls(QDialog& dialog,QFormLayout* form,const QString& label) {
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(label);
    form->addRow(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
}

class CurveBoard final : public QWidget {
    struct Segment { char op; int start, count; };
    std::vector<Segment> segments;
    std::vector<QPointF> points, original;
    int active=-1;
    QRectF area() const {return QRectF(width()*.16,height()*.27,width()*.68,height()*.46);}
    QPointF screen(QPointF p) const {
        return area().topLeft()+QPointF(p.x()*area().width()/100,p.y()*area().height()/100);
    }
public:
    explicit CurveBoard(const document::VectorAsset& asset) {
        setMinimumSize(500,290);
        document::visitAsset(asset,0,0,100,100,[&](char op,const auto& coords,int n) {
            segments.push_back({op,int(points.size()),n/2});
            for (int i=0;i<n;i+=2) points.emplace_back(coords[i],coords[i+1]);
        });
        original=points;
    }
    void reset(){points=original;update();}
    std::string variant() const {
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s<<"curve:";
        for (auto seg:segments) {
            s<<seg.op;
            for (int i=0;i<seg.count;++i) {
                const auto p=points[seg.start+i];
                s<<" "<<p.x()<<" "<<p.y();
            }
        }
        return s.str();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#e6edf7"));p.fillRect(area(),Qt::white);
        auto path=variant();
        document::VectorAsset a{};
        if (document::resolveVector(path,a)) p.fillPath(assetPath(a,area()),QColor("#85b5ea"));
        QPointF prev;
        for (auto s:segments) {
            if (!s.count) continue;
            QPointF end=screen(points[s.start+s.count-1]);
            if (s.op=='C') {
                auto one=screen(points[s.start]),two=screen(points[s.start+1]);
                p.setPen(QPen(QColor("#425875"),1,Qt::DashLine));
                p.drawLine(prev,one);p.drawLine(two,end);
                p.setBrush(QColor("#f9ad34"));p.drawEllipse(one,5,5);p.drawEllipse(two,5,5);
            }
            p.setPen(Qt::white);p.setBrush(QColor("#183873"));p.drawEllipse(end,6,6);prev=end;
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        active=-1;
        for (int i=0;i<int(points.size());++i)
            if (QLineF(screen(points[i]),e->position()).length()<10) active=i;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (active<0 || !(e->buttons()&Qt::LeftButton)) return;
        auto pos=e->position()-area().topLeft();
        points[active]={std::clamp(100*pos.x()/area().width(),-20.,120.),
                        std::clamp(100*pos.y()/area().height(),-35.,135.)};
        update();
    }
};
}

void MainWindow::editCurve() {
    auto* obj=findSelectedObject();
    const auto id=obj && obj->metadata.count("shapeVariant")?obj->metadata.at("shapeVariant"):"";
    document::VectorAsset custom{};
    auto* asset=document::resolveVector(id,custom);
    if (!asset || obj->locked || obj->kind!=document::ObjectKind::Rect ||
        (QString(asset->category)!="Curves" && QString(asset->category)!="Shapes")) {
        QMessageBox::information(this,"Edit nodes","Select one unlocked item from Asset library → Curves or Shapes.");return;
    }
    QDialog d(this);d.setWindowTitle("Edit curve nodes");
    auto* form=new QFormLayout(&d);
    form->addRow(new QLabel("Drag blue points to move corners. Orange handles adjust the bend."));
    auto* board=new CurveBoard(*asset);
    form->addRow(board);
    auto* reset=new QPushButton("Reset points");form->addRow(reset);
    connect(reset,&QPushButton::clicked,board,&CurveBoard::reset);
    controls(d,form,"Apply shape");
    if (!d.exec()) return;
    auto before=DocumentLayoutSnapshot::capture(doc_);
    obj->metadata["shapeVariant"]=board->variant();
    doc_.invalidateApproval();pushDocMutation("Edit curve",std::move(before));refreshCanvas();
}

void MainWindow::businessTemplate() {
    setProperty("businessWizard",true);
    guidedNew();
    setProperty("businessWizard",false);
}

void MainWindow::versions() {
    if (currentFilePath_.isEmpty()) {
        QMessageBox::information(this,"Version history","Save a project first. Each new save keeps the last ten versions beside your project.");return;
    }
    QDir dir(currentFilePath_+".versions");
    auto files=dir.entryList({"*.ocal"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed);
    if (!dir.exists() || files.empty()) {
        QMessageBox::information(this,"Version history","No earlier versions yet. Save changes to create a snapshot.");return;
    }
    bool ok=false;
    auto name=QInputDialog::getItem(this,"Version history","Open a previous version as a copy (UTC)",files,0,false,&ok);
    if (!ok) return;
    auto path=dir.filePath(name);
    // Open a separate copy so future saves cannot overwrite the archived version.
    auto dest=QFileDialog::getSaveFileName(this,"Save restored copy",currentFilePath_+"-restored.ocal","Calendar (*.ocal)");
    if (dest.isEmpty()) return;
    if (!QFile::copy(path,dest)) {
        QMessageBox::warning(this,"Restore failed","Choose a new file name in a writable folder.");return;
    }
    loadOcal(dest);
}

void MainWindow::gridPresets() {
    QSettings settings;
    settings.beginGroup("calendarGrids3");
    QDialog d(this);d.setWindowTitle("Reusable calendar grids");
    auto* form=new QFormLayout(&d);
    auto* names=new QComboBox;names->setEditable(true);
    names->addItems(settings.childKeys());
    form->addRow("Preset",names);
    std::array<QComboBox*,4> source{tblGridMode_,tblDateSize_,tblThabanPos_,tblHolidayPos_};
    std::array<QComboBox*,4> boxes{};
    const QStringList labels{"Lines","Date size","Thaban position","Holiday position"};
    for (int i=0;i<4;++i) {
        boxes[i]=new QComboBox;
        for (int j=0;j<source[i]->count();++j) boxes[i]->addItem(source[i]->itemText(j));
        boxes[i]->setCurrentIndex(source[i]->currentIndex());form->addRow(labels[i],boxes[i]);
    }
    auto restore=[&] {
        auto values=settings.value(names->currentText()).toList();
        if (values.size()==4) for (int i=0;i<4;++i)
            if (values[i].toInt()>=0 && values[i].toInt()<boxes[i]->count()) boxes[i]->setCurrentIndex(values[i].toInt());
    };
    connect(names,&QComboBox::activated,&d,restore);
    if (names->count()) restore();
    auto* save=new QPushButton("Save preset locally");
    form->addRow(save);
    connect(save,&QPushButton::clicked,&d,[&] {
        auto name=names->currentText().trimmed();
        if (name.isEmpty() || name.contains('/') || name.contains('\\')) return;
        QVariantList values;
        for (auto* box:boxes) values<<box->currentIndex();
        settings.setValue(name,values);
        if (names->findText(name)<0) names->addItem(name);
        save->setText("Saved · "+name);
    });
    controls(d,form,"Apply to all pages");
    if (!d.exec()) return;
    for (int i=0;i<4;++i) {
        QSignalBlocker block(source[i]);
        source[i]->setCurrentIndex(boxes[i]->currentIndex());
    }
    applyCalendarDataTabToAllPages("Apply grid preset",false);
}

void MainWindow::replaceColours() {
    auto hex=[](const document::Color& c){return QString::fromStdString(export_engine::SvgExporter::colorToCssHex(c));};
    QDialog d(this);d.setWindowTitle("Replace colour");
    auto* form=new QFormLayout(&d);
    auto* source=new QComboBox;
    QMap<QString,int> counts;
    for (auto& page:doc_.pages) for (auto& o:page.objects) {
        if (o.kind!=document::ObjectKind::Image) ++counts[hex(o.fill)];
        if (o.stroke) ++counts[hex(*o.stroke)];
    }
    for (auto it=counts.cbegin();it!=counts.cend();++it) {
        QPixmap chip(48,20);chip.fill(QColor(it.key()));
        source->addItem(QIcon(chip),it.key()+"  ·  "+QString::number(it.value()),it.key());
    }
    if (!source->count()) return;
    if (auto* o=findSelectedObject()) source->setCurrentIndex(std::max(0,source->findData(hex(o->fill))));
    auto* dest=new QLineEdit("#135D67");
    auto* picker=new QPushButton("Choose…");
    auto* row=new QHBoxLayout;row->addWidget(dest);row->addWidget(picker);
    connect(picker,&QPushButton::clicked,&d,[&]{
        auto chosen=QColorDialog::getColor(QColor(dest->text()),&d);
        if (chosen.isValid()) dest->setText(chosen.name());
    });
    auto* pageOnly=new QCheckBox("Current page only");
    auto* locked=new QCheckBox("Include locked objects");
    auto* strokes=new QCheckBox("Include outlines");strokes->setChecked(true);
    form->addRow("Match by preview RGB",source);form->addRow("Replace with RGB",row);
    form->addRow(pageOnly);form->addRow(locked);form->addRow(strokes);
    form->addRow(new QLabel("Matches object colours, including CMYK equivalents. Photos stay unchanged."));
    controls(d,form,"Replace");
    if (!d.exec()) return;
    QColor c(dest->text());
    if (!c.isValid()) {QMessageBox::warning(this,"Invalid colour","Choose a colour or enter a value like #135D67.");return;}
    auto before=DocumentLayoutSnapshot::capture(doc_);
    int n=0;
    auto replace=[&](document::Color& value){
        if (hex(value)!=source->currentData().toString()) return;
        value={document::ColorSpace::RGB,0,0,0,0,"",uint8_t(c.red()),uint8_t(c.green()),uint8_t(c.blue()),1};
        ++n;
    };
    for (size_t i=0;i<doc_.pages.size();++i) {
        if (pageOnly->isChecked() && i!=currentPageIndex_) continue;
        for (auto& o:doc_.pages[i].objects) {
            if (o.locked && !locked->isChecked()) continue;
            if (o.kind!=document::ObjectKind::Image) replace(o.fill);
            if (strokes->isChecked() && o.stroke) replace(*o.stroke);
        }
    }
    if (n) {
        doc_.invalidateApproval();pushDocMutation("Replace colour",std::move(before));refreshCanvas();refreshPagesList();
    }
    statusBar()->showMessage(QString("Replaced %1 colours").arg(n),4500);
}

void MainWindow::brandKit() {
    QSettings settings;settings.beginGroup("brandKits3");
    QDialog d(this);d.setWindowTitle("Brand kits and font pairs");
    auto* form=new QFormLayout(&d);
    auto* saved=new QComboBox;
    saved->addItem("Keep current wording");
    for (auto key:settings.childGroups()) saved->addItem(settings.value(key+"/title").toString(),key);
    auto* pair=new QComboBox;
    pair->addItems({"Keep fonts","Editorial · serif heading and sans text","Modern · sans heading and serif text","Clean · sans throughout"});
    auto* accent=new QPushButton("Keep current colours");
    QColor colour;
    connect(accent,&QPushButton::clicked,&d,[&]{
        auto c=QColorDialog::getColor(QColor("#153d62"),&d);
        if (c.isValid()) {colour=c;accent->setText(c.name());}
    });
    auto* remove=new QPushButton("Delete saved kit");
    connect(remove,&QPushButton::clicked,&d,[&]{
        if (saved->currentIndex()<=0 || QMessageBox::question(&d,"Delete kit","Remove these local details and logo?")!=QMessageBox::Yes) return;
        settings.remove(saved->currentData().toString());saved->removeItem(saved->currentIndex());saved->setCurrentIndex(0);
    });
    auto* help=new QLabel("Save a kit during photo calendar setup. Apply it to existing unlocked header, footer and logo layers. Font pairs affect brand text only.");
    help->setWordWrap(true);form->addRow(help);
    form->addRow("Customer",saved);form->addRow("Typography",pair);form->addRow("Bands",accent);form->addRow(remove);
    auto* store=new QCheckBox("Remember fonts and colour in selected kit");form->addRow(store);
    connect(saved,&QComboBox::currentIndexChanged,&d,[&]{
        auto key=saved->currentData().toString();
        colour=key.isEmpty()?QColor{}:QColor(settings.value(key+"/accent").toString());
        accent->setText(colour.isValid()?colour.name():"Keep current colours");
        pair->setCurrentIndex(key.isEmpty()?0:settings.value(key+"/fonts",0).toInt());
    });
    controls(d,form,"Apply across pages");
    if (!d.exec()) return;
    const auto key=saved->currentData().toString();
    if (!key.isEmpty() && store->isChecked()) {
        settings.setValue(key+"/fonts",pair->currentIndex());
        settings.setValue(key+"/accent",colour.isValid()?colour.name():"");
    }
    const QMap<QString,QString> labels{{"photo-title","title"},{"photo-subtitle","printSubtitle"},
                                        {"photo-footer","printFooter"},{"photo-contact","printContact"}};
    auto before=DocumentLayoutSnapshot::capture(doc_);
    const auto bytes=settings.value(key+"/logo").toByteArray();
    const auto logo=QImage::fromData(bytes);
    int changed=0;
    for (auto& page:doc_.pages) for (auto& o:page.objects) {
        if (o.locked) continue;
        if (o.name=="Header logo" && !key.isEmpty() && !logo.isNull()) {
            const auto size=logo.size().scaled(int(o.bounds.w),int(o.bounds.h),Qt::KeepAspectRatio);
            o.bounds.x+=(o.bounds.w-size.width())/2;o.bounds.y+=(o.bounds.h-size.height())/2;
            o.bounds.w=size.width();o.bounds.h=size.height();
            o.imagePixelW=logo.width();o.imagePixelH=logo.height();
            o.assetPath="assets/"+core::sha256Hex(bytes.toStdString())+"."+settings.value(key+"/ext").toString().toStdString();
            doc_.assets[o.assetPath]=bytes.toStdString();++changed;
        }
        if (colour.isValid() && (o.name=="Header band" || o.name=="Year panel" || o.name=="Footer band" || o.name=="Footer rule")) {
            o.fill={document::ColorSpace::RGB,0,0,0,0,"",uint8_t(colour.red()),uint8_t(colour.green()),uint8_t(colour.blue()),1};
            ++changed;
        }
        if (!o.metadata.count("designSource") || !o.metadata.count("masterText")) continue;
        auto role=QString::fromStdString(o.metadata.at("designSource"));
        if (!labels.contains(role)) continue;
        if (!key.isEmpty()) {o.text=settings.value(key+"/"+labels.value(role)).toString().toStdString();++changed;}
        if (pair->currentIndex()>0) {
            bool serif=pair->currentIndex()==(role=="photo-title"?1:2);
            o.fontFamily=serif?"Times New Roman":"Arial";++changed;
        }
    }
    if (changed) {
        doc_.invalidateApproval();pushDocMutation("Apply brand kit",std::move(before));refreshCanvas();refreshPagesList();
    }
    statusBar()->showMessage(QString("Updated %1 brand properties").arg(changed),5000);
}

void MainWindow::productionCheck() {
    scene_->commitActiveInlineTextEdit();
    if (propTextTimer_->isActive()) commitPropertyText();
    QDialog d(this);d.setWindowTitle("Production checks");d.resize(680,530);
    auto* form=new QFormLayout(&d);
    auto* clearance=new QDoubleSpinBox;
    clearance->setRange(0,100);clearance->setSuffix(" mm");
    clearance->setValue(doc_.pages.empty()?12:document::umToMm(doc_.pages.front().boxes.bindingClearanceUm));
    auto* edge=new QComboBox;edge->addItems({"Top binding","Left binding","No binding"});
    if (!doc_.pages.empty()) {
        auto binding=doc_.pages.front().boxes.bindingEdge;
        edge->setCurrentIndex(binding=="left"?1:binding=="none"?2:0);
    }
    auto* row=new QHBoxLayout;row->addWidget(edge);row->addWidget(clearance);form->addRow("Punch clearance",row);
    auto* log=new QPlainTextEdit;log->setReadOnly(true);
    log->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    log->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    form->addRow(log);
    auto* buttons=new QHBoxLayout;
    auto* save=new QPushButton("Save report…");buttons->addWidget(save);
    auto* fit=new QPushButton("Fit overflowing text");buttons->addWidget(fit);
    form->addRow(buttons);
    auto* profile=new QLineEdit(QSettings().value("press/profile").toString());
    auto* browse=new QPushButton("Browse…");
    auto* profiles=new QHBoxLayout;profiles->addWidget(profile);profiles->addWidget(browse);
    form->addRow("CMYK profile",profiles);
    connect(browse,&QPushButton::clicked,&d,[&] {
        auto path=QFileDialog::getOpenFileName(&d,"Select the printer's profile",{},"ICC profile (*.icc *.icm)");
        if (!path.isEmpty()) profile->setText(path);
    });
    auto* outline=new QCheckBox("Convert fonts to outlines");form->addRow(outline);
    auto* help=new QLabel("Optional PDF/X-3 export uses installed Ghostscript at finished size with no extra bleed. Review the warnings and confirm the result in a separate PDF/X validator before printing.");
    help->setWordWrap(true);form->addRow(help);
    controls(d,form,"Export CMYK PDF/X-3…");
    const auto report=preflight::PreflightService::check(doc_,calendar_);
    auto refresh=[&] {
        QStringList rows;
        rows<<QString("Pages %1 · Errors %2 · Warnings %3 before layout review").arg(doc_.pages.size()).arg(report.errorCount()).arg(report.warningCount());
        for (const auto& f:report.findings)
            rows<<QString::fromStdString(f.code+" · "+f.location+" · "+f.message);
        int n=0;
        for (const auto& page:doc_.pages) {
            ++n;
            std::vector<const document::DocObject*> text;
            for (const auto& o:page.objects)
                if (o.visible && !o.text.empty() && (o.kind==document::ObjectKind::Text || o.kind==document::ObjectKind::VariableText)) text.push_back(&o);
            std::sort(text.begin(),text.end(),[](auto* a,auto* b){return a->bounds.y<b->bounds.y;});
            int hits=0;
            for (size_t i=0;i<text.size();++i) {
                const auto& a=text[i]->bounds;
                auto name=QString::fromStdString(text[i]->name);
                const auto trim=page.boxes.trimBox;
                if (edge->currentIndex()!=2 && (edge->currentIndex()==0 ? a.y-trim.y:a.x-trim.x)<document::mmToUm(clearance->value()))
                    rows<<QString("Page %1 · Check punch clearance · %2").arg(n).arg(name);
                for (size_t j=i+1;j<text.size() && hits<30;++j) {
                    const auto& b=text[j]->bounds;
                    if (b.y>=a.y+a.h) break;
                    const double dx=std::min(a.x+a.w,b.x+b.w)-std::max(a.x,b.x);
                    const double dy=std::min(a.y+a.h,b.y+b.h)-b.y;
                    if (dx<=0 || dy<=0 || dx*dy < .35*std::min(double(a.w)*a.h,double(b.w)*b.h)) continue;
                    if (text[i]->metadata.count("isoDate") && text[j]->metadata.count("isoDate") &&
                        text[i]->metadata.at("isoDate")==text[j]->metadata.at("isoDate") &&
                        text[i]->metadata.count("calRole") && text[j]->metadata.count("calRole") &&
                        text[i]->metadata.at("calRole")!=text[j]->metadata.at("calRole")) continue;
                    rows<<QString("Page %1 · Possible text overlap · %2 / %3").arg(n).arg(name,QString::fromStdString(text[j]->name));
                    ++hits;
                }
            }
            if (hits==30) rows<<"Only the first 30 possible overlaps are shown on this page.";
        }
        if (rows.size()==1) rows<<"No issues detected. Review a printed proof at actual size.";
        log->setPlainText(rows.join("\n"));
    };
    refresh();
    connect(edge,&QComboBox::currentIndexChanged,&d,refresh);
    connect(clearance,&QDoubleSpinBox::valueChanged,&d,refresh);
    connect(fit,&QPushButton::clicked,&d,[&]{d.done(2);});
    connect(save,&QPushButton::clicked,&d,[&]{
        const auto path=QFileDialog::getSaveFileName(&d,"Save production report","production.txt","Text (*.txt)");
        if (path.isEmpty()) return;
        QSaveFile file(path);auto data=log->toPlainText().toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
            QMessageBox::warning(&d,"Cannot save report",file.errorString());
    });
    int choice=d.exec();
    if (choice==2) {fitPageLabels(true);return;}
    if (!choice) return;
    if (report.hasBlockingErrors()) {reviewCalendar();return;}
#ifdef Q_OS_WIN
    auto engine=QStandardPaths::findExecutable("gswin64c.exe");
    QDir root(qEnvironmentVariable("ProgramFiles")+"/gs");
    for (const auto& v:root.entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name|QDir::Reversed)) {
        auto path=root.filePath(v+"/bin/gswin64c.exe");
        if (engine.isEmpty() && QFileInfo(path).isFile()) engine=path;
    }
#else
    auto engine=QStandardPaths::findExecutable("gs");
#endif
    if (engine.isEmpty()) {QMessageBox::information(this,"Ghostscript required","Install Ghostscript for this option or use Print Studio for the built-in export.");return;}
    auto path=QFileDialog::getSaveFileName(this,"Export at finished size","press.pdf","PDF (*.pdf)");
    if (path.isEmpty()) return;
    QTemporaryDir dir;
    if (!dir.isValid()) {QMessageBox::warning(this,"Export failed","Temporary storage unavailable.");return;}
    export_engine::SvgExportOptions opts;
    opts.includeBleed=opts.includeCropMarks=opts.includeRegistrationMarks=false;
    opts.includeColorBar=opts.includeBindingMarks=opts.includeFoldLines=false;
    opts.primaryDict=dict_;opts.numeralScript=numeralScript_;opts.thabanScript=thabanScript_;
    opts.bilingualWeekdays=bilingualWeekdays_;opts.secondaryWeekdayLocale=secondaryWeekdayLocale_;
    opts.showHolidays=showHolidays_;opts.showThaban=showThaban_;opts.showAdjacentDates=showAdjacentDates_;
    QString error;
    if (export_engine::PdfExporter::exportDocumentPdf(dir.filePath("source.pdf"),doc_,calendar_,opts,error))
        error=convertPressPdf(this,engine,profile->text(),dir.path(),path,outline->isChecked(),int(doc_.pages.size()));
    if (!error.isEmpty()) {QMessageBox::warning(this,"Press export",error);return;}
    QSettings().setValue("press/profile",profile->text());
    statusBar()->showMessage("Saved PDF and structural report. Confirm compliance before production.",8000);
}
} // namespace omega::ui
