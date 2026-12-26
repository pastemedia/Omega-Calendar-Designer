#include "ui/data_coverage.hpp"
#include <QLabel>
#include "document/ocal_archive.hpp"
#include "ui/main_window.hpp"
#include "ui/icons.hpp"
#include "ui/project_files.hpp"
#include "preflight/preflight_service.hpp"
#include "export/pdf_exporter.hpp"
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUuid>
#include <QWizard>
#include <QGroupBox>
#include <QSaveFile>
#include <QSvgRenderer>
#include <set>

namespace omega::ui {
namespace {
using document::DocObject;
using document::ObjectKind;
QString str(const std::string& s) { return QString::fromStdString(s); }
std::string meta(const DocObject& o, const std::string& k) {
    auto it = o.metadata.find(k);
    return it == o.metadata.end() ? "" : it->second;
}
QString span(QDate start, int count) {
    return start.toString("MMM yyyy") + " – " + start.addMonths(count-1).toString("MMM yyyy");
}
bool artwork(const DocObject& o) {
    return meta(o,"tableId").empty() && meta(o,"calRole").empty();
}
}
void MainWindow::updateCaption() {
    setWindowTitle(str(doc_.title) + "[*] — Omega Calendar Studio");
    setWindowModified(savedDigest_.empty() || projectDigest()!=savedDigest_);
}

void MainWindow::rememberProject() {
    QSettings settings;
    auto paths = settings.value("projects/recent").toStringList();
    paths.removeAll(currentFilePath_);
    paths.prepend(currentFilePath_);
    settings.setValue("projects/recent",paths.mid(0,6));
}

void MainWindow::setupGuidedTools() {
    connect(scene_,&canvas::CalendarScene::eventRequested,this,&MainWindow::editEvent,Qt::QueuedConnection);
    auto* menu = menuBar()->addMenu("Design");
    addToolBarBreak();
    guideBar_ = addToolBar("Design");
    guideBar_->setObjectName("designTools");
    guideBar_->setMovable(false);
    auto* mode = new QComboBox;
    mode->setObjectName("workspaceMode");
    mode->addItems({"Beginner","Professional"});
    guideBar_->addWidget(mode);
    connect(mode,&QComboBox::currentIndexChanged,this,[this](int index) {
        setBeginner(index==0);
        QSettings().setValue("workspace/pro",index==1);
    });
    auto tool = [&](QString label, auto fn, bool visible=true) {
        auto* a = menu->addAction(label,this,fn);
        if (visible) guideBar_->addAction(a);
    };
    tool("Start",&MainWindow::welcome);
    tool("Add event",[this] { editEvent(); });
    tool("Apply design",&MainWindow::applyDesign);
    tool("Arrange",&MainWindow::proposeSpacing);
    tool("Fit text",[this]{ fitPageLabels(false); });
    tool("Preview",&MainWindow::openPrintProofDialog);
    tool("Export",&MainWindow::simpleExport);
    tool("Fit overflowing text on all pages",[this]{fitPageLabels(true);},false);
    tool("Move page earlier",[this]{movePage(-1);},false);
    tool("Move page later",[this]{movePage(1);},false);
    tool("Restore generated dates",&MainWindow::restoreDates,false);
    tool("Remove unused photo frames",[this] {
        auto before = DocumentLayoutSnapshot::capture(doc_);
        for (auto& page:doc_.pages)
            std::erase_if(page.objects,[](const DocObject& o){
                return !o.locked && o.kind==ObjectKind::Image && o.assetPath.empty() && meta(o,"placeholder")=="1";
            });
        doc_.invalidateApproval();
        pushDocMutation("Remove empty frames",std::move(before));
        refreshPagesList();
        refreshCanvas();
    },false);
    tool("Rename project…",[this]{
        auto title = QInputDialog::getText(this,"Rename project","Project title",QLineEdit::Normal,str(doc_.title)).trimmed();
        if (title.isEmpty()) return;
        auto before = DocumentLayoutSnapshot::capture(doc_);
        doc_.title = title.toStdString();
        pushDocMutation("Rename project",std::move(before));
        doc_.invalidateApproval();
        updateCaption();
    },false);
    mode->setCurrentIndex(QSettings().value("workspace/pro",false).toBool()?1:0);
    setBeginner(mode->currentIndex()==0);
    if (qApp->property("studioUpdates").toBool())
        QTimer::singleShot(0,this,&MainWindow::welcome);
}

void MainWindow::setBeginner(bool beginner) {
    beginner_ = beginner;
    if (auto* form = qobject_cast<QFormLayout*>(textPropsCard_->layout())) {
        for (int i : {0,1,2,10,11,12,13,15,17,18,19,20,21})
            if (i < form->rowCount()) form->setRowVisible(i,!beginner);
    }
}

void MainWindow::welcome() {
    QDialog dlg(this);
    dlg.setWindowTitle("Welcome to Omega Calendar Studio");
    auto* box = new QVBoxLayout(&dlg);
    box->setContentsMargins(28,24,28,24);
    box->setSpacing(12);
    box->addWidget(new QLabel("<h2>Design your calendar</h2>Choose a layout, add photos and events, then preview and export."));
    auto add = [&](QString name, auto fn) {
        auto* b = new QPushButton(name);
        b->setMinimumHeight(38);
        box->addWidget(b);
        connect(b,&QPushButton::clicked,&dlg,[&,fn]{ dlg.accept(); fn(); });
        return b;
    };
    add("Create a calendar",[this]{guidedNew();})->setDefault(true);
    add("Open a project…",[this]{loadOcal();});
    add("Advanced setup and CSV import…",[this]{openNewProjectDialog();});
    bool first = true;
    for (auto path : QSettings().value("projects/recent").toStringList()) {
        if (!QFileInfo::exists(path)) continue;
        if (first) box->addWidget(new QLabel("<b>Recent projects</b>"));
        first = false;
        add(QFileInfo(path).fileName(),[this,path]{loadOcal(path);})->setToolTip(path);
    }
    add("Continue in workspace",[]{});
    dlg.exec();
}

void MainWindow::guidedNew() {
    struct Template { QString name; int w,h; document::ProductType type; };
    using document::ProductType;
    const Template presets[] = {{"Wall · A4",210,297,ProductType::Wall},{"Photo · A3",297,420,ProductType::Wall},
        {"Desk · 203 × 152 mm",203,152,ProductType::Desk},{"Year · 457 × 584 mm",457,584,ProductType::Annual}};
    QWizard wiz(this);
    wiz.setWindowTitle("New calendar");
    wiz.setMinimumSize(550,465);
    wiz.setStyleSheet("QWizard QPushButton:disabled { color: #9097a3; background: #454950; }");
    wiz.setButtonText(QWizard::FinishButton,"Create calendar");
    auto* first = new QWizardPage;
    first->setTitle("Choose a layout");
    auto* grid = new QGridLayout(first);
    QButtonGroup choices;
    auto options = [&](int i) {
        document::BlankDocumentOptions bo;
        bo.trimWidthMm = presets[i].w;
        bo.trimHeightMm = presets[i].h;
        bo.productType = presets[i].type;
        bo.calendarPages = i==3 ? 1 : 12;
        bo.tableOptions.monthCount = 12/bo.calendarPages;
        return bo;
    };
    auto sample = calendar::CalendarService::generate({2027,1,12},{});
    for (int i=0;i<4;++i) {
        auto doc = document::CalendarTableGenerator::createBlankDocument(options(i),sample);
        auto preview = renderPageThumbnail(doc,0,175,129);
        if (i==1) {
            QPainter p(&preview);
            QRect area(48,8,79,37);
            p.fillRect(area,QColor("#c5e6f4"));
            p.setBrush(QColor("#ffa743")); p.setPen(Qt::NoPen);
            p.drawEllipse(area.topRight()+QPoint(-14,11),7,7);
            p.setBrush(QColor("#277468"));
            p.drawPolygon(QPolygon{area.bottomLeft(),area.center(),area.bottomRight()});
        }
        auto* b = new QToolButton;
        b->setIcon(preview);
        b->setIconSize({175,129});
        b->setText(presets[i].name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        choices.addButton(b,i);
        grid->addWidget(b,i/2,i%2);
    }
    choices.button(0)->setChecked(true);
    wiz.addPage(first);
    auto* second = new QWizardPage;
    second->setTitle("Dates and calendar information");
    auto* form = new QFormLayout(second);
    auto* title = new QLineEdit("My calendar");
    auto* start = new QDateEdit(QDate(2027,1,1));
    start->setDateRange({1900,1,1},{2099,12,1});
    start->setDisplayFormat("MMMM yyyy");
    auto* week = new QComboBox;
    week->addItems({"Sunday","Monday"});
    auto* hol = new QCheckBox("Include public holidays");
    auto* lunar = new QCheckBox("Include Thaban (lunar dates)");
    hol->setChecked(true); lunar->setChecked(true);
    auto* info = new QLabel;
    info->setMinimumHeight(165);
    info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    form->addRow("Title",title); form->addRow("First month",start); form->addRow("Week starts",week);
    form->addRow(hol); form->addRow(lunar); form->addRow(info);
    wiz.addPage(second);
    auto refresh = [&]{
        auto a = start->date();
        const auto infoData=coverage(a,12,holidays_,thaban_,hol->isChecked(),lunar->isChecked());
        auto missing=infoData.missing;
        bool ok = missing.empty();
        info->setText(span(a,12) + QString(" · %1 page(s)\n").arg(options(choices.checkedId()).calendarPages)
            + infoData.holidays+"\n"+infoData.lunar+"\n"
            + (ok ? "Double-click a date to add a birthday or event." :
            "Missing records — " + missing.join(", ") + ". Uncheck missing layers or use Advanced setup to load CSV files."));
        wiz.button(QWizard::FinishButton)->setEnabled(ok);
    };
    connect(&wiz,&QWizard::currentIdChanged,&wiz,refresh);
    connect(start,&QDateEdit::dateChanged,&wiz,refresh);
    connect(hol,&QCheckBox::toggled,&wiz,refresh);
    connect(lunar,&QCheckBox::toggled,&wiz,refresh);
    if (!wiz.exec() || !confirmReplacement()) return;
    auto bo = options(choices.checkedId());
    bo.title = title->text().trimmed().toStdString();
    bo.tableOptions.includeHolidays = hol->isChecked();
    bo.tableOptions.includeThaban = lunar->isChecked();
    calendar::WeekRules rules;
    if (week->currentIndex()) rules.firstWeekday=calendar::WeekStart::Monday;
    createProject(bo,rules,start->date().year(),start->date().month(),choices.checkedId()==1);
}

void MainWindow::saveCaption(DocObject& obj) {
    if (meta(obj,"calRole")!="holidayText" || meta(obj,"isoDate").empty()) return;
    auto& fields = doc_.dateStyleOverrides[meta(obj,"isoDate")];
    if (fields.count("personal")) {
        auto pos = obj.text.rfind(" / ");
        if (pos==std::string::npos) fields["personal"]=obj.text;
        else {
            fields["caption"]=obj.text.substr(0,pos);
            fields["personal"]=obj.text.substr(pos+3);
        }
    } else fields["caption"]=obj.text;
}

void MainWindow::editEvent(QString iso) {
    if (propTextTimer_->isActive()) commitPropertyText();
    if (iso.isEmpty()) if (auto* o=findSelectedObject()) iso=str(meta(*o,"isoDate"));
    auto r=calendar_.range;
    QDate start(r.startYear,r.startMonth,1);
    if (iso.isEmpty() && currentPageIndex_<doc_.pages.size())
        for (auto& o:doc_.pages[currentPageIndex_].objects)
            if (meta(o,"calRole")=="dateNum") { iso=str(meta(o,"isoDate")); break; }
    QDialog dlg(this);
    dlg.setWindowTitle("Edit holiday or event");
    auto* f=new QFormLayout(&dlg);
    auto* date=new QDateEdit;
    date->setCalendarPopup(true);
    date->setDateRange(start,start.addMonths(r.monthCount).addDays(-1));
    date->setDate(iso.isEmpty()?start:QDate::fromString(iso,Qt::ISODate));
    date->setDisplayFormat("dddd, d MMMM yyyy");
    auto* holiday=new QLineEdit;
    auto* personal=new QLineEdit;
    personal->setObjectName("eventName");
    personal->setPlaceholderText("Birthday, anniversary or other event");
    f->addRow("Date",date);
    f->addRow("Holiday name",holiday);
    f->addRow("Personal event",personal);
    f->addRow(new QLabel("Clear a field to restore its default. Imported records stay unchanged."));
    auto load=[&]{
        auto key=date->date().toString(Qt::ISODate).toStdString();
        holiday->clear(); personal->clear();
        QStringList names;
        for (auto& h:holidays_) if (h.date.toIsoString()==key) names<<str(h.nameEn);
        holiday->setPlaceholderText(names.empty() ? "No public holiday" : names.join(" / "));
        holiday->setToolTip(names.join("\n"));
        holiday->setEnabled(showHolidays_);
        auto it=doc_.dateStyleOverrides.find(key);
        if (it!=doc_.dateStyleOverrides.end()) {
            auto& values=it->second;
            if (values.count("caption")) holiday->setText(str(values.at("caption")));
            if (values.count("personal")) personal->setText(str(values.at("personal")));
        }
    };
    load();
    connect(date,&QDateEdit::dateChanged,&dlg,load);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    f->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if (!dlg.exec()) return;
    auto key=date->date().toString(Qt::ISODate).toStdString();
    updateCalendar("Edit event",false,false,[&]{
        auto& attrs=doc_.dateStyleOverrides[key];
        auto set=[&](std::string field,QString value) {
            if (value.trimmed().isEmpty()) attrs.erase(field);
            else attrs[field]=value.trimmed().toStdString();
        };
        set("caption",holiday->text());
        set("personal",personal->text());
        if (attrs.empty()) doc_.dateStyleOverrides.erase(key);
    },key);
    for (size_t i=0;i<doc_.pages.size();++i)
        for (auto& o:doc_.pages[i].objects) if (meta(o,"isoDate")==key && meta(o,"calRole")=="holidayText") {
            navigatePage(int(i)-int(currentPageIndex_));
            selectObjectById(str(o.id));
            return;
        }
}

void MainWindow::restoreDates() {
    updateCalendar("Restore generated dates",false,false,[&]{
        QSignalBlocker block(tblChkDateNum_);
        tblChkDateNum_->setChecked(true);
    });
}

void MainWindow::adjustLayout() {
    const int per=currentTableTabOptions().monthCount;
    auto r=calendar_.range;
    QDate start(r.startYear,r.startMonth,1);
    int needed=(r.monthCount+per-1)/per;
    int count=0;
    bool simple=true, displaced=false;
    size_t last=0;
    for (size_t i=0;i<doc_.pages.size();++i) {
        auto& page=doc_.pages[i];
        std::set<std::string> tables;
        for (auto& o:page.objects) if (!meta(o,"tableId").empty()) tables.insert(meta(o,"tableId"));
        if (tables.empty()) continue;
        if (tables.size()!=1 || page.role!="month") simple=false;
        count+=int(tables.size());
        last=i;
        if (count>needed && std::any_of(page.objects.begin(),page.objects.end(),[](const DocObject& o){
            return artwork(o) && !(meta(o,"placeholder")=="1" && o.assetPath.empty());
        })) displaced=true;
    }
    if (!count) return;
    QMessageBox msg(this);
    msg.setWindowTitle("Change month layout");
    msg.setText(QString("Place %1 month(s) on each sheet in calendar order?").arg(per));
    msg.setInformativeText(QString("Keep dates — %1 · %2 sheets\nKeep sheets — %3 · %4 sheets\n%5")
        .arg(span(start,r.monthCount)).arg(needed).arg(span(start,count*per)).arg(count)
        .arg(!simple?"Custom layouts with several tables need to keep their sheets.":
            displaced?"Keeping dates will save a backup of the original artwork before removing sheets.":"Artwork stays on retained sheets."));
    auto* dates=msg.addButton("Keep dates",QMessageBox::AcceptRole);
    auto* sheets=msg.addButton("Keep sheets",QMessageBox::ActionRole);
    dates->setEnabled(simple);
    sheets->setEnabled(count*per<=240);
    msg.addButton(QMessageBox::Cancel);
    msg.setDefaultButton(simple?dates:sheets);
    msg.exec();
    bool keep=msg.clickedButton()==dates;
    if (!keep && msg.clickedButton()!=sheets) {syncCalendarDataTabControls();return;}
    if (keep && displaced) {
        auto path=QFileDialog::getSaveFileName(this,"Save original design before changing layout",
                projectName(doc_)+" original.ocal","Omega Calendar (*.ocal)");
        std::string error;
        if (path.isEmpty() || QFileInfo(path)==QFileInfo(currentFilePath_) ||
            !document::OcalArchive::save(path.toStdString(),doc_,error)) {
            if (!path.isEmpty()) QMessageBox::warning(this,"Layout unchanged",error.empty()?"Choose a separate backup file.":str(error));
            syncCalendarDataTabControls();
            return;
        }
    }
    reflow_=true;
    updateCalendar("Change month layout",true,false,[&]{
        if (!keep) {calendar_.range.monthCount=count*per;return;}
        int n=0;
        std::erase_if(doc_.pages,[&](const document::Page& p){
            return std::any_of(p.objects.begin(),p.objects.end(),[](auto& o){return !meta(o,"tableId").empty();}) && ++n>needed;
        });
        while (count++<needed) {
            auto p=doc_.pages[last];
            p.id=QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
            std::erase_if(p.objects,artwork);
            for (auto& o:p.objects) o.metadata["tableId"]="table-"+p.id;
            doc_.pages.insert(doc_.pages.begin()+ ++last,std::move(p));
        }
    });
    reflow_=false;
    syncCalendarDataTabControls();
}

void MainWindow::movePage(int delta) {
    auto to=int(currentPageIndex_)+delta;
    if (to<0 || to>=int(doc_.pages.size())) return;
    auto before=DocumentLayoutSnapshot::capture(doc_);
    std::swap(doc_.pages[to],doc_.pages[currentPageIndex_]);
    currentPageIndex_=to;
    doc_.invalidateApproval();
    pushDocMutation("Reorder pages",std::move(before));
    refreshPagesList();
    refreshCanvas();
}

void MainWindow::applyDesign() {
    if (currentPageIndex_>=doc_.pages.size()) return;
    QDialog dlg(this);
    dlg.setWindowTitle("Apply design to all months");
    auto* box=new QVBoxLayout(&dlg);
    box->addWidget(new QLabel("Copy artwork from this page. Calendar dates and other artwork stay in place."));
    auto add=[&](QString label,bool checked){
        auto* b=new QCheckBox(label);
        box->addWidget(b); b->setChecked(checked);
        return b;
    };
    auto* headings=add("Headings and text",true);
    auto* frames=add("Photo frame size and position",true);
    auto* photos=add("Replace corresponding photos with this page’s photos",false);
    auto* shapes=add("Shapes and decorations",true);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel);
    box->addWidget(buttons);
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dlg,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if (!dlg.exec()) return;
    auto before=DocumentLayoutSnapshot::capture(doc_);
    const auto& source=doc_.pages[currentPageIndex_];
    for (auto& page:doc_.pages) {
        if (&page==&source || page.role!="month") continue;
        int imageIndex=0;
        for (const auto& o:source.objects) {
            if (!artwork(o)) continue;
            bool image=o.kind==ObjectKind::Image;
            bool text=o.kind==ObjectKind::Text || o.kind==ObjectKind::VariableText;
            if (image ? !frames->isChecked() && !photos->isChecked() : !(text?headings:shapes)->isChecked()) continue;
            std::string key=source.id+"/"+o.id;
            int index=0;
            auto it=std::find_if(page.objects.begin(),page.objects.end(),[&](const auto& other){
                return image ? artwork(other) && other.kind==ObjectKind::Image && index++==imageIndex :
                    meta(other,"designSource")==key;
            });
            if (image) ++imageIndex;
            if (it!=page.objects.end() && it->locked) continue;
            auto copy=o;
            copy.parentId.clear();
            copy.metadata["designSource"]=key;
            if (image && (!photos->isChecked() || o.assetPath.empty())) {
                if (!frames->isChecked()) continue;
                if (it!=page.objects.end()) {it->bounds=o.bounds; it->transform=o.transform;continue;}
                copy.assetPath.clear(); copy.imagePixelW=copy.imagePixelH=0;
                copy.metadata["placeholder"]="1";
                copy.name="Drop a photo here or double-click";
            }
            if (it!=page.objects.end()) {
                if (image && !frames->isChecked()) {copy.bounds=it->bounds;copy.transform=it->transform;}
                copy.id=it->id;
                *it=std::move(copy);
            } else {
                copy.id=QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
                page.objects.push_back(std::move(copy));
            }
        }
    }
    doc_.invalidateApproval();
    pushDocMutation("Apply design",std::move(before));
    refreshPagesList(); refreshCanvas();
}

void MainWindow::proposeSpacing() {
    auto objects=findSelectedObjects();
    if (objects.size()<2) {
        QMessageBox::information(this,"Arrange","Select two or more items with Shift-click. Select at least three to space them evenly.");
        return;
    }
    QRectF bounds;
    for (auto* o:objects) bounds|=QRectF(o->bounds.x,o->bounds.y,o->bounds.w,o->bounds.h);
    bool row=bounds.width()>=bounds.height();
    if (QMessageBox::question(this,"Arrange",QString("Align centres in a %1%2?")
        .arg(row?"row":"column",objects.size()>2?" and space evenly":""))!=QMessageBox::Yes) return;
    undoStack_.beginMacro("Arrange");
    alignSelected(row?4:1);
    if (objects.size()>2) distributeSelected(row);
    undoStack_.endMacro();
}

void MainWindow::fitPageLabels(bool allPages) {
    if (propTextTimer_->isActive()) commitPropertyText();
    scene_->commitActiveInlineTextEdit();
    if (!allPages && findSelectedObject()) {fitSelectedTextToFrame();return;}
    auto report=preflight::PreflightService::check(doc_,calendar_);
    std::set<std::string> targets;
    for (auto& f:report.findings) if (f.code=="TEXT_OVERFLOW") targets.insert(f.location);
    auto start=currentPageIndex_;
    int count=0;
    undoStack_.beginMacro("Fit overflowing text");
    for (size_t i=0;i<doc_.pages.size();++i) {
        if (!allPages && i!=start) continue;
        auto& page=doc_.pages[i];
        QStringList ids;
        for (auto& o:page.objects)
            if (!o.locked && targets.count(page.id+"/"+o.id)) ids<<str(o.id);
        if (ids.empty()) continue;
        navigatePage(int(i)-int(currentPageIndex_));
        scene_->selectObjectsByIds(ids);
        fitSelectedTextToFrame();
        count+=ids.size();
    }
    navigatePage(int(start)-int(currentPageIndex_));
    undoStack_.endMacro();
    statusBar()->showMessage(QString("Checked %1 overflowing frames. Preview the result before printing.").arg(count),5000);
}

void MainWindow::jumpToIssue(QString location,QString code,bool fix) {
    for (size_t i=0;i<doc_.pages.size();++i) {
        auto& page=doc_.pages[i];
        if (location!=str(page.id) && !location.startsWith(str(page.id)+"/")) continue;
        navigatePage(int(i)-int(currentPageIndex_));
        if (code.endsWith("_GAP")) {openCalendarTab();return;}
        if (fix && code=="PRINTED_DATE") {restoreDates();return;}
        for (auto& obj:page.objects) if (location==str(page.id+"/"+obj.id)) {
            selectObjectById(str(obj.id));
            if (fix && code=="TEXT_OVERFLOW" && !obj.locked) fitSelectedTextToFrame();
            view_->actualSize();
            view_->zoomBy(2.5);
            if (!scene_->selectedItems().isEmpty()) view_->centerOn(scene_->selectedItems().first());
            return;
        }
        fitPage();
        return;
    }
    openCalendarTab();
}

void MainWindow::simpleExport() {
    if (currentPageIndex_>=doc_.pages.size()) return;
    if (propTextTimer_->isActive()) commitPropertyText();
    scene_->commitActiveInlineTextEdit();
    const auto& box=doc_.pages[currentPageIndex_].boxes;
    const auto w=document::umToMm(box.trimBox.w),h=document::umToMm(box.trimBox.h);
    double margin=12+document::umToMm(box.bleedUm);
    QDialog dlg(this);
    dlg.setWindowTitle("Export calendar");
    auto* layout=new QVBoxLayout(&dlg);
    layout->addWidget(new QLabel(QString("<b>%1 × %2 mm</b> finished size · page %3 of %4<br>Home and sharing files have no printer’s marks.")
        .arg(w).arg(h).arg(currentPageIndex_+1).arg(doc_.pages.size())));
    auto add=[&](QString text,int result){
        auto* b=new QPushButton(text);
        b->setMinimumHeight(38);
        layout->addWidget(b);
        connect(b,&QPushButton::clicked,&dlg,[&dlg,result]{dlg.done(result);});
    };
    add("Home printing · PDF · actual size",1);
    add("Share · PDF · all pages",2);
    add("WhatsApp / social · PNG · current page · 2048 px",3);
    add(QString("Commercial print · Print Studio · %1 × %2 mm with marks").arg(w+margin*2).arg(h+margin*2),4);
    int choice=dlg.exec();
    if (!choice) return;
    if (choice==4) {openPrintStudio();return;}
    auto report=preflight::PreflightService::check(doc_,calendar_);
    if (report.hasBlockingErrors()) {openPrintStudio();return;}
    bool png=choice==3;
    auto path=QFileDialog::getSaveFileName(this,"Export calendar",projectName(doc_)+
        (png?QString(" page %1.png").arg(currentPageIndex_+1):choice==1?" print.pdf":" share.pdf"),png?"PNG (*.png)":"PDF (*.pdf)");
    if (path.isEmpty()) return;
    export_engine::SvgExportOptions opts;
    opts.includeBleed=opts.includeCropMarks=opts.includeRegistrationMarks=false;
    opts.includeColorBar=opts.includeBindingMarks=opts.includeFoldLines=false;
    opts.primaryDict=dict_; opts.numeralScript=numeralScript_; opts.thabanScript=thabanScript_;
    opts.showHolidays=showHolidays_; opts.showThaban=showThaban_;
    opts.showIsoWeeks=showIsoWeeks_; opts.showAdjacentDates=showAdjacentDates_;
    opts.bilingualWeekdays=bilingualWeekdays_; opts.secondaryWeekdayLocale=secondaryWeekdayLocale_;
    QString error;
    if (png) {
        QSvgRenderer renderer(QByteArray::fromStdString(export_engine::PdfExporter::pageForQt(doc_,currentPageIndex_,calendar_,opts)));
        QImage image(renderer.viewBox().size().scaled(2048,2048,Qt::KeepAspectRatio),QImage::Format_RGB32);
        if (!renderer.isValid() || image.isNull()) {QMessageBox::warning(this,"Export failed","Unable to render page.");return;}
        image.fill(Qt::white);
        QPainter painter(&image);
        renderer.render(&painter);
        painter.end();
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || !image.save(&out,"PNG") || !out.commit()) error="Could not write the PNG file.";
    } else if (!export_engine::PdfExporter::exportDocumentPdf(path,doc_,calendar_,opts,error) && error.isEmpty())
        error="Could not write the PDF file.";
    if (!error.isEmpty()) QMessageBox::warning(this,"Export failed",error);
    else statusBar()->showMessage("Saved "+path,6000);
}
} // namespace omega::ui
