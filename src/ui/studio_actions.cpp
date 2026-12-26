#include "ui/typing.hpp"
#include "ui/main_window.hpp"
#include "ui/icons.hpp"
#include "ui/project_files.hpp"
#include "export/pdf_exporter.hpp"
#include "preflight/preflight_service.hpp"
#include <QMap>
#include <QDrag>
#include <QMimeData>
#include <QListView>
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QFontComboBox>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QPainterPath>
#include <QDialog>
#include <QMouseEvent>
#include "document/ocal_archive.hpp"
#include "core/sha256.hpp"
#include <QSaveFile>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QGraphicsItem>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QUuid>
#include <sstream>

namespace omega::ui {
namespace {
using document::DocObject;
using document::ObjectKind;
QString qs(const std::string& value){return QString::fromStdString(value);}
std::string field(const DocObject& o,const char* k) {
    const auto it=o.metadata.find(k);
    return it==o.metadata.end() ? "" : it->second;
}
void finishButtons(QDialog& dialog,QLayout* layout,QString label) {
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(label);
    layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
}
bool emptyFrame(const DocObject& o) {
    return o.kind==ObjectKind::Image && o.assetPath.empty() && field(o,"placeholder")=="1";
}
}

void MainWindow::syncMasterText(const DocObject& obj) {
    if(field(obj,"masterText")!="1" || field(obj,"designSource").empty())return;
    const auto key=field(obj,"designSource");
    for(auto& p:doc_.pages)for(auto& other:p.objects)
        if(!other.locked && field(other,"masterText")=="1" && field(other,"designSource")==key) other.text=obj.text;
    QTimer::singleShot(0,this,&MainWindow::refreshPagesList);
}

void MainWindow::setupStudioActions(QMenu* menu) {
    menu->addAction("Detach selected text from master",this,[this]{
        auto* o=findSelectedObject();
        if(!o || !o->metadata.count("masterText"))return;
        auto before=DocumentLayoutSnapshot::capture(doc_);
        o->metadata.erase("masterText");
        o->metadata["localText"]="1";
        pushDocMutation("Detach local text",std::move(before));
        refreshCanvas();
    });
    auto* focus=menu->addAction("Focus canvas",QKeySequence(Qt::Key_F11),this,[this] {
        if (isFullScreen()) {
            showNormal();
            setPanelsHidden(false);
            menuBar()->show();
            statusBar()->show();
        } else {
            showFullScreen();
            setPanelsHidden(true);
            menuBar()->hide();
            statusBar()->hide();
        }
        QTimer::singleShot(0,this,&MainWindow::fitPage);
    });
    addAction(focus);
    focus->setToolTip("F11 to enter or leave full screen");
    guideBar_->addAction(focus);
    menu->addAction("Business calendars…",this,&MainWindow::businessTemplate);
    menu->addAction("Brand kits…",this,&MainWindow::brandKit);
    menu->addAction("Replace colour…",this,&MainWindow::replaceColours);
    menu->addAction("Grid presets…",this,&MainWindow::gridPresets);
    menu->addAction("Edit curve nodes…",this,&MainWindow::editCurve);
    menu->addAction("Production checks…",this,&MainWindow::productionCheck);
    menu->addAction("Asset library…",this,&MainWindow::assetLibrary);
    photosAction_=menu->addAction("Photos",this,&MainWindow::photoManager);
    guideBar_->addAction(photosAction_);
    guideBar_->addAction(menu->addAction("Check calendar",this,&MainWindow::reviewCalendar));
    menu->addAction("Calendar events and holidays…",this,&MainWindow::eventList);
    menu->addAction("Languages by component…",this,&MainWindow::languageSettings);
    menu->addAction("Saved colours…",this,&MainWindow::designLibrary);
    menu->addAction("Page background…",this,&MainWindow::changeBackground);
    menu->addAction("Fit misplaced dates into cells",this,&MainWindow::fixDatePositions);
    menu->addAction("Lock / unlock calendar structure",this,[this]{lockCalendar(!protectDates_);});
    menu->addAction("Add next month",this,[this]{
        if(calendar_.range.monthCount<240) adjustLayout(calendar_.range.monthCount+1);
    });
    menu->addAction("Remove current sheet…",this,[this]{
        if(doc_.pages.size()<2 || currentPageIndex_>=doc_.pages.size()) return;
        auto& p=doc_.pages[currentPageIndex_];
        if (QMessageBox::question(this,"Remove sheet","Remove "+qs(p.name)+" and its artwork? Check the date range after removal.",
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
        auto before=DocumentLayoutSnapshot::capture(doc_);
        doc_.pages.erase(doc_.pages.begin()+currentPageIndex_);
        scene_->clearSelectionAndModes();
        doc_.invalidateApproval();
        pushDocMutation("Remove sheet",std::move(before));
        refreshPagesList();refreshCanvas();
    });
    menu->addAction("Find layer…",QKeySequence::Find,this,[this]{
        if(panelsHidden_) setPanelsHidden(false);
        rightDock_->show();layerFilterEdit_->setFocus();layerFilterEdit_->selectAll();
    });
    auto* bar=new QToolBar(view_->viewport());
    floatingTools_=bar;
    bar->setObjectName("selectionTools");
    bar->hide();
    bar->addAction("Colour",this,&MainWindow::pickColorForSelected);
    bar->addAction("Fit text",this,[this]{fitSelectedTextToFrame();});
    bar->addAction("Event",this,[this]{editEvent();});
    bar->addAction("Photo",this,[this]{
        if(auto* o=findSelectedObject()) replaceImageById(qs(o->id));
    });
    auto* zoom=menu->addAction("Zoom to selection",this,[this]{
        const auto items=scene_->selectedItems();
        if(items.isEmpty())return;
        QRectF area;
        for(auto* item:items) area|=item->sceneBoundingRect();
        if (area.isEmpty()) return;
        const auto size=view_->viewport()->size();
        const double scale=std::min(size.width()/area.width(),size.height()/area.height());
        view_->zoomBy(0.55*scale/view_->transform().m11());
        view_->centerOn(area.center());
    });
    zoom->setToolTip("Enlarge the selected day or artwork. Ctrl+0 fits the page.");
    bar->addAction(zoom);
    bar->addAction("×",bar,&QWidget::hide);
    connect(scene_,&canvas::CalendarScene::objectSelected,this,[this]{
        QTimer::singleShot(0,this,&MainWindow::showSelectionTools);
    });
}

void MainWindow::showSelectionTools() {
    if(!floatingTools_)return;
    if (scene_->focusItem()) {floatingTools_->hide();return;}
    auto* o=findSelectedObject();
    auto* bar=floatingTools_;
    if (!o || o->locked || scene_->selectedObjectIds().size()!=1 || !beginner_ || panelsHidden_) {bar->hide();return;}
    auto actions=bar->actions();
    actions[0]->setVisible(o->kind!=ObjectKind::Image);
    actions[1]->setVisible(o->kind==ObjectKind::Text && field(*o,"calRole")!="dateNum");
    actions[2]->setVisible(!field(*o,"isoDate").empty());
    actions[3]->setVisible(o->kind==ObjectKind::Image);
    bar->adjustSize();
    bar->move(std::max(0,(view_->viewport()->width()-bar->width())/2),4);
    bar->show();bar->raise();
}

void MainWindow::lockCalendar(bool lock) {
    auto before=DocumentLayoutSnapshot::capture(doc_);
    protectDates_=lock;
    for(auto& page:doc_.pages) for(auto& o:page.objects) {
        if(lock && !o.locked && o.metadata.count("tableId")) {
            o.locked=true;o.metadata["studioLock"]="1";
        } else if(!lock && o.metadata.erase("studioLock")) o.locked=false;
    }
    scene_->clearSelectionAndModes();
    doc_.invalidateApproval();
    pushDocMutation(lock?"Lock calendar":"Unlock calendar",std::move(before));
    refreshCanvas();
    statusBar()->showMessage(lock?"Calendar locked. Edit artwork freely.":"Calendar unlocked.",4000);
}

void MainWindow::fixDatePositions() {
    auto before=DocumentLayoutSnapshot::capture(doc_);
    const auto report=preflight::PreflightService::check(doc_,calendar_);
    std::set<std::string> misplaced;
    for(const auto& f:report.findings) if(f.code=="DATE_POSITION") misplaced.insert(f.location);
    int changed=0;
    for(auto& p:doc_.pages) for(auto& o:p.objects) {
        if(!misplaced.count(p.id+"/"+o.id)) continue;
        document::RectUm box;
        std::istringstream input(field(o,"dayCell"));
        input>>box.x>>box.y>>box.w>>box.h;
        for(const auto& cell:p.objects) if(field(cell,"calRole")=="cellBg" && cell.bounds.h>1000 &&
            field(cell,"isoDate")==field(o,"isoDate") && field(cell,"tableId")==field(o,"tableId")) {
            box=cell.bounds;break;
        }
        if(!box.isValid())continue;
        auto& r=o.bounds;
        r.w=std::min(r.w,box.w);r.h=std::min(r.h,box.h);
        r.x=box.x+(box.w-r.w)/2;r.y=box.y+(box.h-r.h)/2;
        ++changed;
    }
    if(changed) {
        doc_.invalidateApproval();
        pushDocMutation("Fit misplaced dates",std::move(before));
        refreshPagesList();refreshCanvas();
    }
    statusBar()->showMessage(QString("Repositioned %1 dates. Run Check calendar again.").arg(changed),6000);
}

std::map<std::string,std::string> MainWindow::recurringEvents() const {
    std::map<std::string,std::string> result;
    for(const auto& [key,fields]:doc_.dateStyleOverrides) {
        if(!fields.count("personal") || fields.at("personal").empty()) continue;
        result[key]=fields.at("personal");
    }
    for(const auto& [key,fields]:doc_.dateStyleOverrides) {
        if(!fields.count("annual") || !fields.count("personal") || key.size()!=10)continue;
        for(const auto& month:calendar_.months) {
            auto iso=std::to_string(month.year)+key.substr(4);
            auto day=QDate::fromString(qs(iso),Qt::ISODate);
            if(day.isValid() && day.month()==month.month && !result.count(iso)) result[iso]=fields.at("personal");
        }
    }
    return result;
}

void MainWindow::eventList() {
    QDialog d(this);d.setWindowTitle("Events, holidays and Thaban");d.resize(680,460);
    auto* layout=new QVBoxLayout(&d);
    auto* search=new QLineEdit;search->setPlaceholderText("Search date, name or lunar date");
    enableKeyboard(search);
    layout->addWidget(search);
    auto* table=new QTreeWidget;layout->addWidget(table);
    table->setRootIsDecorated(false);
    table->setHeaderLabels({"Date","Personal event","Holiday","Thaban"});
    table->setColumnWidth(0,112);table->setColumnWidth(1,150);table->setColumnWidth(2,230);
    auto events=recurringEvents();
    std::map<std::string,QStringList> holidays;
    for(const auto& h:holidays_)holidays[h.date.toIsoString()]<<qs(h.nameEn);
    std::map<std::string,QString> lunar;
    for(const auto& l:thaban_)lunar[l.gregorianDate.toIsoString()]=qs(l.rawLabel);
    QDate start(calendar_.range.startYear,calendar_.range.startMonth,1);
    auto end=start.addMonths(calendar_.range.monthCount);
    for(auto date=start;date<end;date=date.addDays(1)){
        auto key=date.toString(Qt::ISODate).toStdString();
        QString holiday=holidays[key].join(" / ");
        auto it=doc_.dateStyleOverrides.find(key);
        if(it!=doc_.dateStyleOverrides.end() && it->second.count("caption"))holiday=qs(it->second.at("caption"));
        auto* row=new QTreeWidgetItem(table,{qs(key),qs(events[key]),holiday,lunar[key]});
        row->setToolTip(2,holiday);
    }
    QStringList outside;
    for(const auto& [key,value]:events) {
        auto date=QDate::fromString(qs(key),Qt::ISODate);
        if(!value.empty() && (date<start || date>=end))outside<<qs(key+" · "+value);
    }
    if(!outside.empty()){
        auto* label=new QLabel("Saved outside this range · "+outside.join(", "));label->setWordWrap(true);layout->addWidget(label);
    }
    connect(search,&QLineEdit::textChanged,&d,[table](QString text){
        for(int i=0;i<table->topLevelItemCount();++i){
            auto* row=table->topLevelItem(i);QStringList values;
            for(int c=0;c<4;++c)values<<row->text(c);
            row->setHidden(!values.join(" ").contains(text,Qt::CaseInsensitive));
        }
    });
    connect(table,&QTreeWidget::itemDoubleClicked,&d,&QDialog::accept);
    finishButtons(d,layout,"Edit selected day");
    if(d.exec() && table->currentItem()) editEvent(table->currentItem()->text(0));
}

void MainWindow::languageSettings() {
    QDialog d(this);d.setWindowTitle("Languages by component");
    auto* form=new QFormLayout(&d);
    form->addRow(new QLabel("Use Language and numerals for the month heading and date digits."));
    auto choice=[&](QString name,const std::string& key){
        auto* box=new QComboBox;
        box->addItem("Follow month language","");
        for(auto tag:{"en","mni-Mtei","mni-Beng","hi-Deva"})box->addItem(tag,tag);
        if(doc_.calendarSettings.contains(key)) box->setCurrentIndex(std::max(0,box->findData(qs(doc_.calendarSettings.at(key).asStringOr()))));
        form->addRow(name,box);
        return box;
    };
    auto* weekdays=choice("Weekday headings","weekdayLocale");
    auto* holidays=choice("Holiday names","holidayLocale");
    auto* lunar=new QComboBox;
    lunar->addItems({"Meitei Mayek","Bengali","English"});
    lunar->setCurrentIndex(calThabanScript_->currentIndex());
    form->addRow("Thaban",lunar);
    form->addRow(new QLabel("Missing holiday translations fall back to the source language."));
    finishButtons(d,form,"Apply");
    if(!d.exec())return;
    updateCalendar("Component languages",false,true,[&]{
        doc_.calendarSettings["weekdayLocale"]=weekdays->currentData().toString().toStdString();
        doc_.calendarSettings["holidayLocale"]=holidays->currentData().toString().toStdString();
        QSignalBlocker block(calThabanScript_);
        calThabanScript_->setCurrentIndex(lunar->currentIndex());
    });
}

void MainWindow::updatePhotos() {
    if(!photosAction_)return;
    int missing=0;
    protectDates_=false;
    for(const auto& page:doc_.pages)for(const auto& o:page.objects) {
        missing+=emptyFrame(o);
        if(o.metadata.count("studioLock"))protectDates_=true;
    }
    photosAction_->setText(missing?QString("Photos · %1 empty").arg(missing):"Photos");
}
namespace {
class AssetTray final : public QListWidget {
public:
    using QListWidget::QListWidget;
    void startDrag(Qt::DropActions) override {
        if (!currentItem()) return;
        QDrag drag(this);
        auto* mime=new QMimeData;
        mime->setData("application/x-omega-vector",currentItem()->data(Qt::UserRole).toString().toUtf8());
        drag.setMimeData(mime);
        drag.setPixmap(currentItem()->icon().pixmap(90,54));
        drag.setHotSpot({45,27});
        drag.exec(Qt::CopyAction);
    }
};
}

void MainWindow::assetLibrary() {
    if (currentPageIndex_ >= doc_.pages.size()) return;
    QDialog dialog(this);
    dialog.setWindowTitle("SVG asset library");
    dialog.resize(670,475);
    auto* layout = new QVBoxLayout(&dialog);
    auto* filters = new QHBoxLayout;
    auto* category = new QComboBox;
    category->addItem("All assets");
    for (const auto& a : document::vectorAssets)
        if (category->findText(a.category)<0) category->addItem(a.category);
    category->setMaxVisibleItems(category->count());
    category->setAccessibleName("Asset category");
    category->addItem("Favourites");
    category->addItem("Recent");
    QSettings preferences;
    auto stars=preferences.value("library/favourites").toStringList();
    const auto recent=preferences.value("library/recent").toStringList();
    auto* star=new QPushButton("Favourite");
    star->setAutoDefault(false);
    star->setMinimumWidth(star->fontMetrics().horizontalAdvance("Unfavourite")+38);
    auto* search = new QLineEdit;
    search->setPlaceholderText("Search assets or industries, e.g. school, ring or car");
    search->setClearButtonEnabled(true);
    filters->addWidget(category);
    filters->addWidget(search);
    filters->addWidget(star);
    layout->addLayout(filters);

    const QMap<QString,QString> aliases{
        {"Education","college university tuition academy coaching"},
        {"Healthcare","health care clinic medical doctor pharmacy"},
        {"Construction","builder contractor building tools"},
        {"Automobiles","cars vehicles motors garage automotive"},
        {"Jewellery","jewelry jeweller ornaments gold silver"},
        {"Fashion","boutique clothing tailoring apparel textile"},
        {"Food and dining","restaurant cafe bakery catering"},
        {"Travel and hotels","tourism hospitality flights"},
        {"Agriculture","farming crops garden"},
        {"Banking and finance","bank insurance accounting money"},
        {"Real estate","property housing rental"},
        {"Technology","computer electronics software IT"}
    };
    auto* list = new QListWidget;
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setGridSize({150,108});
    list->setIconSize({134,76});
    list->setUniformItemSizes(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    layout->addWidget(list);
    for (const auto& a : document::vectorAssets) {
        QPixmap tile(268,152);
        tile.setDevicePixelRatio(2);
        tile.fill(QColor("#f1f5f9"));
        QPainter painter(&tile);
        painter.setRenderHint(QPainter::Antialiasing);
        const double h = std::min(56.,114./a.aspect), w = h*a.aspect;
        painter.fillPath(assetPath(a,{67-w/2,38-h/2,w,h}),QColor(a.colour));
        painter.end();
        auto* item = new QListWidgetItem(QIcon(tile),a.name,list);
        item->setData(Qt::UserRole,a.id);
        item->setData(Qt::UserRole+1,a.category);
        item->setToolTip(QString("%1 · %2").arg(a.category,a.name));
        item->setData(Qt::UserRole+2,item->toolTip()+" "+aliases.value(a.category)
                      +" "+QString(a.id).section('-',1).replace('-', ' '));
    }
    auto* info = new QLabel;
    layout->addWidget(info);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* save = buttons->addButton("Save SVG…",QDialogButtonBox::ActionRole);
    auto* insert = buttons->addButton("Insert on page",QDialogButtonBox::AcceptRole);
    insert->setDefault(true);
    layout->addWidget(buttons);
    auto filter = [&] {
        const auto terms=search->text().simplified().split(' ',Qt::SkipEmptyParts);
        QListWidgetItem* first = nullptr;
        int matches = 0;
        for (int i=0; i<list->count(); ++i) {
            auto* item = list->item(i);
            const auto id=item->data(Qt::UserRole).toString();
            bool show = !category->currentIndex() || item->data(Qt::UserRole+1)==category->currentText()
                      || (category->currentText()=="Favourites" && stars.contains(id))
                      || (category->currentText()=="Recent" && recent.contains(id));
            const QString keywords=item->data(Qt::UserRole+2).toString();
            for (const auto& term:terms) {
                if (!keywords.contains(term,Qt::CaseInsensitive)) {show=false;break;}
            }
            item->setHidden(!show);
            if (show) {
                if (!first) first=item;
                ++matches;
            }
        }
        list->setCurrentItem(first);
        if (first) list->scrollToTop();
        insert->setEnabled(matches>0);
        save->setEnabled(matches>0);
        info->setText(matches ? QString("%1 found · Double-click to insert. Drag to move and use Fill to recolour.").arg(matches)
                              : "No matching assets. Clear the search or choose All assets.");
    };
    auto updateStar=[&] {
        auto* item=list->currentItem();
        star->setEnabled(item);
        star->setText(item && stars.contains(item->data(Qt::UserRole).toString()) ? "Unfavourite" : "Favourite");
    };
    connect(list,&QListWidget::currentItemChanged,&dialog,updateStar);
    connect(star,&QPushButton::clicked,&dialog,[&] {
        if (!list->currentItem()) return;
        auto id=list->currentItem()->data(Qt::UserRole).toString();
        if (!stars.removeAll(id)) stars<<id;
        preferences.setValue("library/favourites",stars);
        if (category->currentText()=="Favourites") filter();
        updateStar();
    });
    auto* pin=buttons->addButton("Drag from panel",QDialogButtonBox::ActionRole);
    connect(pin,&QPushButton::clicked,&dialog,[&] {
        auto* dock=new QDockWidget("Assets · "+category->currentText(),this);
        dock->setAttribute(Qt::WA_DeleteOnClose);
        auto* tray=new AssetTray;
        tray->setDragEnabled(true);
        tray->setDragDropMode(QAbstractItemView::DragOnly);
        tray->setIconSize({74,44});
        for (int i=0;i<list->count();++i) if (!list->item(i)->isHidden()) tray->addItem(list->item(i)->clone());
        if (!tray->count()) {delete tray; delete dock; return;}
        connect(tray,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem* item){
            placeAsset(item->data(Qt::UserRole).toString(),-1,-1);
        });
        dock->setWidget(tray);
        addDockWidget(Qt::LeftDockWidgetArea,dock);
        dock->setFloating(true);
        dock->resize(260,360);
        dock->show();
        dialog.reject();
    });
    connect(category,&QComboBox::currentTextChanged,&dialog,filter);
    connect(search,&QLineEdit::textChanged,&dialog,filter);
    connect(list,&QListWidget::itemDoubleClicked,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    auto selection = [&]() -> const document::VectorAsset* {
        auto* item=list->currentItem();
        return item && !item->isHidden() ? document::findAsset(item->data(Qt::UserRole).toString().toStdString()) : nullptr;
    };
    connect(save,&QPushButton::clicked,&dialog,[&] {
        auto* a=selection();
        if (!a) return;
        QString path=QFileDialog::getSaveFileName(&dialog,"Save SVG",QString(a->id)+".svg","SVG (*.svg)");
        if (path.isEmpty()) return;
        if (!path.endsWith(".svg",Qt::CaseInsensitive)) {
            path+=".svg";
            if (QFile::exists(path) && QMessageBox::question(&dialog,"Overwrite file?","Replace "+path+"?")!=QMessageBox::Yes) return;
        }
        auto bytes=QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 %1 100'>"
                           "<path transform='scale(%2 1)' fill='%3' fill-rule='evenodd' d='%4'/></svg>")
                       .arg(100*a->aspect).arg(a->aspect).arg(a->colour).arg(a->path).toUtf8();
        if (QString(a->id).startsWith("biz-")) {
            QFile notice(":/licenses/Lucide.txt");
            if (!notice.open(QIODevice::ReadOnly)) {
                QMessageBox::warning(&dialog,"Cannot save SVG","Missing icon license. Reinstall the application.");
                return;
            }
            bytes.replace("</svg>",QByteArray("<metadata>")+QString::fromUtf8(notice.readAll()).toHtmlEscaped().toUtf8()+"</metadata></svg>");
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            QMessageBox::warning(&dialog,"Cannot save SVG",file.errorString());
        else info->setText("Saved "+path);
    });
    filter();
    updateStar();
    search->setFocus();
    if (dialog.exec()!=QDialog::Accepted) return;
    auto* a=selection();
    if (a) placeAsset(a->id,-1,-1);
}

void MainWindow::placeAsset(const QString& id,int64_t x,int64_t y) {
    auto* a=document::findAsset(id.toStdString());
    if (!a || currentPageIndex_>=doc_.pages.size()) return;
    const auto box=doc_.pages[currentPageIndex_].boxes.safeBox();
    if (!box.isValid()) return;
    QSettings settings;
    auto recent=settings.value("library/recent").toStringList();
    recent.removeAll(id);
    recent.prepend(id);
    settings.setValue("library/recent",recent.mid(0,24));
    const double fraction = QString(a->category)=="Curves" ? .85 : a->aspect>=2 ? .42 : .16;
    const int64_t w=std::min(box.w*fraction,box.h*.32*a->aspect);
    const int64_t h=w/a->aspect;
    if (x==-1 && y==-1) {x=box.x+box.w/2;y=box.y+box.h/2;}
    insertObject(ObjectKind::Rect,std::clamp(x-w/2,box.x,box.x+box.w-w),
                 std::clamp(y-h/2,box.y,box.y+box.h-h),w,h,a->id);
    statusBar()->showMessage("Drag to move. Resize from the corners or change Fill in Properties.",5500);
}

void MainWindow::photoManager() {
    QDialog d(this);d.setWindowTitle("Photos by page");d.resize(650,465);
    auto* layout=new QVBoxLayout(&d);
    layout->addWidget(new QLabel("Select a page to add or replace its photo. Drop files directly on frames in the canvas."));
    int available=0;
    auto* list=new QListWidget;layout->addWidget(list);
    list->setViewMode(QListWidget::IconMode);
    list->setMovement(QListWidget::Static);
    list->setResizeMode(QListWidget::Adjust);
    list->setIconSize({125,100});list->setGridSize({148,155});
    for(size_t i=0;i<doc_.pages.size();++i){
        const auto& p=doc_.pages[i];
        int count=0;
        const QIcon thumb(renderPageThumbnail(doc_,i,125,100));
        for(auto& o:p.objects) if(o.kind==ObjectKind::Image) {
            if(emptyFrame(o) && !o.locked)++available;
            auto* item=new QListWidgetItem(thumb,
                qs(p.name)+"\n"+QString::number(count+1)+" · "+(emptyFrame(o)?qs(o.name):"Filled"),list);
            item->setToolTip(qs(o.name));
            item->setData(Qt::UserRole,int(i));item->setData(Qt::UserRole+1,qs(o.id));
            item->setData(Qt::UserRole+2,emptyFrame(o));
            if(i==currentPageIndex_)list->setCurrentItem(item);
            ++count;
        }
        if(!count){
            auto* item=new QListWidgetItem(QIcon(renderPageThumbnail(doc_,i,125,100)),qs(p.name)+"\nAdd photo",list);
            item->setData(Qt::UserRole,int(i));
            if(i==currentPageIndex_)list->setCurrentItem(item);
        }
    }
    auto* row=new QHBoxLayout;layout->addLayout(row);
    auto button=[&](QString label,int result){
        auto* b=new QPushButton(label);row->addWidget(b);
        connect(b,&QPushButton::clicked,&d,[&d,result]{d.done(result);});
    };
    if(available>1)button("Fill in filename order…",4);
    button("Fill / replace",1);button("Open page",2);button("Remove empty frame",3);
    auto* skip=new QPushButton("Next empty"); row->addWidget(skip);
    connect(skip,&QPushButton::clicked,&d,[list]{
        for(int i=1;i<=list->count();++i) {
            int index=(list->currentRow()+i)%list->count();
            if(list->item(index)->data(Qt::UserRole+2).toBool()){list->setCurrentRow(index);break;}
        }
    });
    connect(list,&QListWidget::itemDoubleClicked,&d,&QDialog::accept);
    int choice=d.exec();
    if(choice==4){fillEmptyPhotos();return;}
    auto* item=list->currentItem();
    if(!choice || !item)return;
    navigatePage(item->data(Qt::UserRole).toInt()-int(currentPageIndex_));
    auto id=item->data(Qt::UserRole+1).toString();
    auto& page=doc_.pages[currentPageIndex_];
    if(choice==1){
        if(id.isEmpty()){
            auto safe=page.boxes.safeBox();
            insertImageFromDisk(safe.x,safe.y,safe.w,safe.h/3);
        }else replaceImageById(id);
    }else if(choice==3 && item->data(Qt::UserRole+2).toBool()){
        auto before=DocumentLayoutSnapshot::capture(doc_);
        std::erase_if(page.objects,[&](const auto& o){return qs(o.id)==id && !o.locked && emptyFrame(o);});
        doc_.invalidateApproval();pushDocMutation("Remove frame",std::move(before));refreshCanvas();refreshPagesList();
    }else if(!id.isEmpty())selectObjectById(id);
}

void MainWindow::designLibrary() {
    QSettings settings;
    auto colours=settings.value("studio/colours",QStringList{"#152C4B","#B02536","#278174","#CB842A","#744799"}).toStringList();
    QDialog d(this);d.setWindowTitle("Saved colours");
    auto* layout=new QVBoxLayout(&d);auto* list=new QListWidget;layout->addWidget(list);
    auto add=[&](QString hex){
        QPixmap chip(56,22);chip.fill(QColor(hex));new QListWidgetItem(QIcon(chip),hex,list);
    };
    for(auto colour:colours)add(colour);
    auto* save=new QPushButton("Save a colour…");layout->addWidget(save);
    connect(save,&QPushButton::clicked,&d,[&]{
        QColor c=QColorDialog::getColor(Qt::black,&d);
        if(!c.isValid() || colours.contains(c.name()))return;
        colours<<c.name();settings.setValue("studio/colours",colours);add(c.name());list->setCurrentRow(list->count()-1);
    });
    finishButtons(d,layout,"Apply to selection");
    if(!d.exec() || !list->currentItem()) return;
    QColor c(list->currentItem()->text());
    document::Color fill;fill.space=document::ColorSpace::RGB;fill.r=c.red();fill.g=c.green();fill.b=c.blue();
    applyFillColorToSelected(fill);
}

void MainWindow::changeBackground() {
    if(currentPageIndex_>=doc_.pages.size())return;
    auto color=QColorDialog::getColor(Qt::white,this,"Choose page background");
    if(!color.isValid())return;
    auto choice=QMessageBox::question(this,"Page background","Apply this background to every month?",
        QMessageBox::Yes|QMessageBox::No|QMessageBox::Cancel);
    if(choice==QMessageBox::Cancel)return;
    auto before=DocumentLayoutSnapshot::capture(doc_);
    for(size_t i=0;i<doc_.pages.size();++i) {
        auto& p=doc_.pages[i];
        if(choice==QMessageBox::Yes?p.role!="month":i!=currentPageIndex_)continue;
        std::erase_if(p.objects,[](auto& o){return o.metadata.count("studioBackground");});
        DocObject o;
        o.id=p.id+"-paper";o.name="Page background";o.kind=ObjectKind::Rect;
        o.bounds=p.boxes.trimBox;o.zOrder=-100;o.locked=true;o.metadata["studioBackground"]="1";
        o.fill.space=document::ColorSpace::RGB;o.fill.r=color.red();o.fill.g=color.green();o.fill.b=color.blue();
        p.objects.push_back(std::move(o));
    }
    doc_.invalidateApproval();pushDocMutation("Page background",std::move(before));refreshPagesList();refreshCanvas();
}

void MainWindow::pageSelectionExport() {
    QDialog d(this);d.resize(460,440);d.setWindowTitle("Export selected pages");
    auto* layout=new QVBoxLayout(&d);
    layout->addWidget(new QLabel("PDF at finished size, without press marks"));
    auto* list=new QListWidget;layout->addWidget(list);
    for(size_t i=0;i<doc_.pages.size();++i) {
        auto* item=new QListWidgetItem(QString::number(i+1)+"   "+qs(doc_.pages[i].name),list);
        item->setCheckState(i==currentPageIndex_?Qt::Checked:Qt::Unchecked);
    }
    finishButtons(d,layout,"Export PDF…");
    if(!d.exec())return;
    auto output=doc_;output.pages.clear();
    for(int i=0;i<list->count();++i)if(list->item(i)->checkState()==Qt::Checked)output.pages.push_back(doc_.pages[i]);
    if(output.pages.empty()) {statusBar()->showMessage("No pages selected.",4000);return;}
    auto report=preflight::PreflightService::check(output,calendar_);
    for(auto& f:report.findings)if(f.severity==preflight::FindingSeverity::Error) {
        QMessageBox::warning(this,"Check selected pages",qs(f.message));jumpToIssue(qs(f.location),qs(f.code),false);return;
    }
    auto file=QFileDialog::getSaveFileName(this,"Selected pages",projectName(doc_)+" selected.pdf","PDF (*.pdf)");
    if(file.isEmpty())return;
    export_engine::SvgExportOptions opts;
    opts.includeBleed=opts.includeCropMarks=opts.includeRegistrationMarks=false;
    opts.includeColorBar=opts.includeFoldLines=opts.includeBindingMarks=false;
    opts.primaryDict=dict_;opts.numeralScript=numeralScript_;opts.thabanScript=thabanScript_;
    opts.showHolidays=showHolidays_;opts.showThaban=showThaban_;opts.showIsoWeeks=showIsoWeeks_;
    opts.showAdjacentDates=showAdjacentDates_;opts.secondaryWeekdayLocale=secondaryWeekdayLocale_;
    opts.bilingualWeekdays=bilingualWeekdays_;
    QString error;
    if(!export_engine::PdfExporter::exportDocumentPdf(file,output,calendar_,opts,error))QMessageBox::warning(this,"Export failed",error);
    else statusBar()->showMessage("Saved "+file,5000);
}

void MainWindow::reviewCalendar() {
    if(propTextTimer_->isActive())commitPropertyText();
    scene_->commitActiveInlineTextEdit();
    auto report=preflight::PreflightService::check(doc_,calendar_);
    QDialog d(this);d.resize(790,550);d.setWindowTitle("Final calendar check");
    auto* layout=new QVBoxLayout(&d);
    std::set<std::string> printed;
    int expected=0;
    for(auto& p:doc_.pages)for(auto& o:p.objects)if(field(o,"calRole")=="dateNum" && field(o,"isContext")!="1")
        printed.insert(field(o,"isoDate"));
    for(auto& m:calendar_.months)expected+=calendar::daysInMonth(m.year,m.month);
    layout->addWidget(new QLabel(QString("%1 unique dates · %2 expected · %3 errors · %4 warnings")
        .arg(printed.size()).arg(expected).arg(report.errorCount()).arg(report.warningCount())));
    auto* pages=new QListWidget;pages->setViewMode(QListWidget::IconMode);pages->setIconSize({125,104});
    pages->setGridSize({145,133});pages->setMovement(QListWidget::Static);layout->addWidget(pages,2);
    for(size_t i=0;i<doc_.pages.size();++i)
        new QListWidgetItem(QIcon(renderPageThumbnail(doc_,i,125,104)),qs(doc_.pages[i].name),pages);
    auto* issues=new QTreeWidget;issues->setHeaderLabels({"Issue","Action"});issues->setColumnWidth(0,385);
    issues->setRootIsDecorated(false);issues->setWordWrap(true);layout->addWidget(issues,1);
    for(auto& f:report.findings) {
        auto* item=new QTreeWidgetItem(issues,{qs(f.message),qs(f.remediation)});
        item->setToolTip(0,qs(f.location));item->setToolTip(1,qs(f.remediation));
    }
    for(auto label:{"I checked the date order and page count","I verified holiday and Thaban records with my source",
                    "I reviewed names, photos and type at print size"}) layout->addWidget(new QCheckBox(label));
    auto* controls=new QHBoxLayout;layout->addLayout(controls);
    auto command=[&](QString text,int id){
        auto* b=new QPushButton(text);
        if(id==1 || id==2) b->setEnabled(!report.findings.empty());
        controls->addWidget(b);
        connect(b,&QPushButton::clicked,&d,[&d,id]{d.done(id);});
    };
    command("Show issue",1);command("Repair selected",2);command("Print preview",3);command("Close",0);
    connect(pages,&QListWidget::itemDoubleClicked,&d,[&]{d.done(4);});
    if(issues->topLevelItemCount())issues->setCurrentItem(issues->topLevelItem(0));
    int action=d.exec();
    if(action==3){openPrintProofDialog();return;}
    if(action==4){navigatePage(pages->currentRow()-int(currentPageIndex_));return;}
    if(action && issues->currentItem()) {
        auto f=report.findings.at(issues->indexOfTopLevelItem(issues->currentItem()));
        jumpToIssue(qs(f.location),qs(f.code),action==2);
    }
}
} // namespace omega::ui
