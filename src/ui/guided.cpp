#include <QScreen>
#include <array>
#include "document/vector_assets.hpp"
#include <QColorDialog>
#include <QInputDialog>
#include "core/sha256.hpp"
#include <QFile>
#include <QFileInfo>
#include "ui/typing.hpp"
#include "ui/data_coverage.hpp"
#include <QLabel>
#include "document/ocal_archive.hpp"
#include "ui/main_window.hpp"
#include "ui/icons.hpp"
#include "ui/project_files.hpp"
#include "preflight/preflight_service.hpp"
#include "export/pdf_exporter.hpp"
#include <QApplication>
#include <QGraphicsTextItem>
#include <QTextDocument>
#include <QSignalBlocker>
#include <QHBoxLayout>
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
#include <QTabWidget>
#include <QListWidget>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QMenu>
#include <QScreen>
#include <QTreeWidget>
#include <QScrollArea>
#include <sstream>
#include <QSpinBox>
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
    return !o.metadata.count("studioBackground") && o.kind!=ObjectKind::DateCell && o.kind!=ObjectKind::CalendarGrid && o.kind!=ObjectKind::Legend && o.kind!=ObjectKind::Guide && o.kind!=ObjectKind::FinishingMark && meta(o,"tableId").empty() && meta(o,"calRole").empty();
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
    auto* keyboard=menu->addAction("Keyboard",QKeySequence("Ctrl+Alt+K"),this,&MainWindow::openKeyboard);
    keyboard->setIcon(makeIcon("keyboard"));
    keyboard->setToolTip("Type in Meitei Mayek, Bengali or Hindi (Ctrl+Alt+K)");
    tool("Type",[this]{
        if(currentPageIndex_>=doc_.pages.size())return;
        view_->setFocus();
        if (auto* obj=findSelectedObject(); obj && !obj->locked &&
            scene_->beginInlineTextEdit(str(obj->id))) return;
        const auto trim=doc_.pages[currentPageIndex_].boxes.trimBox;
        insertObject(document::ObjectKind::Text,trim.w/12,trim.h/12,trim.w*5/6,16000);
    });
    addAction(keyboard);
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
    setupStudioActions(menu);
    setupCanvasTyping();
    mode->setCurrentIndex(QSettings().value("workspace/pro",false).toBool()?1:0);
    setBeginner(mode->currentIndex()==0);
    if (qApp->property("studioUpdates").toBool())
        QTimer::singleShot(0,this,&MainWindow::welcome);
}

void MainWindow::setupCanvasTyping() {
    auto* strip=new QFrame(view_->viewport());
    strip->setObjectName("canvasTyping");
    strip->setStyleSheet(R"(
        QFrame#canvasTyping { background: #202532; border: 1px solid #495567; border-radius: 8px; }
        QToolButton { padding: 5px 7px; color: #ecf1fa; font-size: 12px; border-radius: 5px; }
        QToolButton:checked { background: #245ed4; color: white; }
        QToolButton:hover { border: 1px solid #92bcff; }
        QToolButton#finishTyping { color: #90ebcc; }
    )");
    strip->hide();
    auto* layout=new QHBoxLayout(strip);
    layout->setContentsMargins(4,4,4,4);
    layout->setSpacing(2);
    auto* modes=new QButtonGroup(strip);
    const QStringList names={"ABC","Meitei Mayek","Bengali","Hindi"};
    const QStringList hints={"English or your system keyboard","meitei → ꯃꯩꯇꯩ","baanglaa → বাংলা","namaste → नमस्ते"};
    for (int i=0;i<4;++i) {
        auto* b=new QToolButton;
        b->setText(names[i]);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(hints[i]+"   ·   Ctrl+Space to switch");
        modes->addButton(b,i);
        layout->addWidget(b);
    }
    auto* done=new QToolButton;
    done->setObjectName("finishTyping");
    done->setText("Done");
    done->setFocusPolicy(Qt::NoFocus);
    done->setToolTip("Ctrl+Enter to finish · Esc to cancel");
    layout->addWidget(done);
    connect(done,&QToolButton::clicked,scene_,&canvas::CalendarScene::commitActiveInlineTextEdit);
    connect(modes,&QButtonGroup::idClicked,scene_,&canvas::CalendarScene::setTypingMode);
    connect(scene_,&canvas::CalendarScene::typingModeChanged,strip,[this,modes,hints](int mode) {
        modes->button(mode)->setChecked(true);
        QSettings().setValue("typing/canvas",mode);
        statusBar()->showMessage(hints[mode]+"   ·   Ctrl+Space to switch   ·   Ctrl+Enter to finish",6000);
    });
    modes->button(0)->setChecked(true);
    scene_->setTypingMode(QSettings().value("typing/canvas",0).toInt());
    auto position=[this,strip] {
        auto* item=dynamic_cast<QGraphicsTextItem*>(scene_->focusItem());
        if (!item || !(item->textInteractionFlags() & Qt::TextEditable)) {strip->hide();return;}
        if (floatingTools_)floatingTools_->hide();
        strip->adjustSize();
        const auto area=view_->viewport()->rect();
        const auto box=view_->mapFromScene(item->sceneBoundingRect()).boundingRect();
        const int y=box.center().y()<area.center().y()?area.height()-strip->height()-8:8;
        strip->move(std::max(0,(area.width()-strip->width())/2),std::max(0,y));
        strip->show();strip->raise();
    };
    // Mirror the live text without triggering a second property edit or
    // rebuilding the scene while the user is composing a word.
    connect(scene_,&QGraphicsScene::focusItemChanged,strip,
            [this,strip,mirror=QMetaObject::Connection{}](QGraphicsItem* item) mutable {
        QObject::disconnect(mirror);
        auto* text=dynamic_cast<QGraphicsTextItem*>(item);
        if (!text || !(text->textInteractionFlags() & Qt::TextEditable)) return;
        mirror=connect(text->document(),&QTextDocument::contentsChanged,strip,[this,text]{
            const QSignalBlocker block(propText_);
            propText_->setPlainText(text->toPlainText());
        });
    });
    connect(scene_,&QGraphicsScene::focusItemChanged,strip,position);
    connect(view_,&canvas::CanvasView::viewportTransformed,strip,position);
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
    add("Business calendar · photo and industry icons",[this]{businessTemplate();});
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
    using document::ProductType;
    using document::PrintLayout;
    struct Template {
        QString name;
        double w,h;
        ProductType type;
        int sheets;
        PrintLayout layout;
        QString hint;
    };
    const Template presets[] = {
        {"Wall · A4",210,297,ProductType::Wall,12,PrintLayout::Standard,"Open space for your own artwork"},
        {"Photo · A3",297,420,ProductType::Wall,12,PrintLayout::Standard,"One wide photo per month"},
        {"Desk · 203 × 152 mm",203,152,ProductType::Desk,12,PrintLayout::Standard,"Landscape monthly grid"},
        {"Year · 457 × 584 mm",457,584,ProductType::Annual,1,PrintLayout::Standard,"Four months across"},
        {"Journal · Annual",492.76,736.6,ProductType::Annual,1,PrintLayout::Journal,"Three months across with a custom masthead"},
        {"Gallery · Annual",482.6,736.6,ProductType::Annual,1,PrintLayout::Mount,"One wide and two detail photos above the year"},
        {"Lunar · Quarterly",241.3,495.3,ProductType::Quarterly,4,PrintLayout::Lunar,"Three months stacked on each slim sheet"},
        {"Campus · Tabletop",242.57,165.1,ProductType::Desk,12,PrintLayout::Campus,"Photo on the left and dates on the right"},
        {"Panorama · Monthly",297,420,ProductType::Wall,12,PrintLayout::Panorama,"One wide picture above each month"},
        {"Triptych · Monthly",297,420,ProductType::Wall,12,PrintLayout::Triptych,"One feature photo and two stacked details"},
        {"Portrait · Monthly",420,297,ProductType::Wall,12,PrintLayout::Portrait,"Tall portrait beside the monthly grid"},
        {"Mosaic · Monthly",420,297,ProductType::Wall,12,PrintLayout::Mosaic,"Four photographs beside each month"},
        {"Seasons · 2 months",457,584,ProductType::Wall,6,PrintLayout::Seasons,"A full-width photograph above a central title band"},
        {"Horizon · Quarterly",594,420,ProductType::Quarterly,4,PrintLayout::Horizon,"One panoramic image above three months"},
        {"Exhibit · Annual",594,841,ProductType::Annual,1,PrintLayout::Exhibit,"Five photographs, a central masthead and the full year"},
        {"Filmstrip · Monthly",420,297,ProductType::Wall,12,PrintLayout::Filmstrip,"Three pictures beneath the calendar"}
    };
    QWizard wiz(this);
    wiz.setWindowTitle("New calendar");
    wiz.setMinimumSize(760,528);
    wiz.resize(800,std::clamp(wiz.screen()->availableGeometry().height()-110,528,700));
    wiz.setStyleSheet("QWizard QPushButton:disabled { color: #9097a3; background: #454950; }");
    wiz.setButtonText(QWizard::FinishButton,"Create calendar");
    auto* first = new QWizardPage;
    first->setTitle("Choose a layout");
    first->setSubTitle(property("businessWizard").toBool()
        ? "Exhibit is selected. Choose Next to select your industry, add your logo and set the dates."
        : "Choose a format, then personalise the printed text and calendar dates.");
    first->setStyleSheet("QToolButton {background:#30343b;color:white;padding:6px;border:2px solid transparent;}"
                         "QToolButton:hover {border-color:#90b6ed;} QToolButton:checked {background:#213e64;border-color:#65a6ff;}");
    auto* firstLayout=new QVBoxLayout(first);
    auto* tabs=new QTabWidget;
    tabs->setObjectName("templateCategories");
    firstLayout->addWidget(tabs);
    auto* basic=new QWidget;
    auto* photos=new QWidget;
    tabs->addTab(basic,"Classic && print");
    tabs->addTab(photos,"Photo layouts");
    auto* grid=new QGridLayout(basic);
    auto* photoGrid=new QGridLayout(photos);
    QButtonGroup choices;
    auto options = [&](int i) {
        document::BlankDocumentOptions bo;
        bo.trimWidthMm = presets[i].w;
        bo.trimHeightMm = presets[i].h;
        bo.productType = presets[i].type;
        bo.printLayout=presets[i].layout;
        bo.calendarPages=presets[i].sheets;
        bo.title="Manipur";
        if (bo.printLayout==PrintLayout::Campus) bo.safeMarginMm=6;
        bo.tableOptions.monthCount = 12/bo.calendarPages;
        return bo;
    };
    auto sample = calendar::CalendarService::generate({2027,1,12},{});
    calendar::CalendarService::attachDatasets(sample,holidays_,"","",thaban_,"","");
    auto* detail=new QLabel;
    detail->setAlignment(Qt::AlignCenter);
    for (int i=0;i<int(std::size(presets));++i) {
        auto previewOptions=options(i);
        if (document::isPhotoLayout(previewOptions.printLayout)) {
            previewOptions.subtitle="A year in pictures";
            previewOptions.footer="Manipur";
            previewOptions.contact="Imphal";
        }
        auto doc = document::CalendarTableGenerator::createBlankDocument(previewOptions,sample);
        if (i==1) {
            auto& page=doc.pages.front();
            auto area=page.boxes.safeBox();
            document::DocObject frame;
            frame.kind=document::ObjectKind::Image;
            frame.bounds={area.x,area.y,area.w,page.boxes.trimBox.h*36/100-area.y};
            frame.metadata["placeholder"]="1";
            page.objects.push_back(std::move(frame));
        }
        auto preview=renderPageThumbnail(doc,0,158,126);
        auto* b = new QToolButton;
        b->setIcon(preview);
        b->setIconSize({158,126});
        b->setToolTip(presets[i].hint);
        b->setText(presets[i].name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        choices.addButton(b,i);
        auto* target=document::isPhotoLayout(presets[i].layout)?photoGrid:grid;
        target->addWidget(b,(i/4)%2,i%4);
        connect(b,&QToolButton::toggled,first,[&,i](bool checked){
            if (!checked) return;
            const auto& t=presets[i];
            detail->setText(QString("%1 × %2 mm   ·   %3   ·   %4")
                            .arg(t.w).arg(t.h).arg(t.sheets==1?"1 sheet":QString::number(t.sheets)+" sheets").arg(t.hint));
        });
    }
    firstLayout->addWidget(detail);
    connect(tabs,&QTabWidget::currentChanged,first,[&choices,selected=std::array<int,2>{0,8}](int index) mutable {
        if(index<0 || index>1)return;
        selected[1-index]=choices.checkedId();
        choices.button(selected[index])->setChecked(true);
    });
    choices.button(0)->setChecked(true);
    if (property("businessWizard").toBool()) {
        tabs->setCurrentIndex(1);
        choices.button(14)->setChecked(true);
    }
    wiz.addPage(first);
    auto* second = new QWizardPage;
    second->setTitle("Dates and calendar information");
    auto* holder=new QVBoxLayout(second);
    auto* scroll=new QScrollArea;
    scroll->setObjectName("propsScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* fields=new QWidget;
    auto* form = new QFormLayout(fields);
    scroll->setWidget(fields);
    holder->addWidget(scroll);
    auto* title = new QLineEdit("My calendar");
    enableKeyboard(title);
    auto field=[](QString id,QString hint){
        auto* edit=new QLineEdit;
        edit->setObjectName(id);edit->setPlaceholderText(hint);
        enableKeyboard(edit);
        return edit;
    };
    auto* subtitle=field("printSubtitle","Optional tagline or collection title");
    auto* footer=field("printFooter","Address, photo credit or message");
    auto* contact=field("printContact","Phone, email or website");
    auto* logo=new QPushButton("Choose logo…");
    logo->setObjectName("headerLogo");
    QByteArray logoData;
    QSize logoSize;
    QString logoExtension;
    connect(logo,&QPushButton::clicked,second,[&]{
        if(!logoData.isEmpty()){
            logoData.clear();logo->setIcon({});logo->setText("Choose logo…");
            return;
        }
        const auto path=QFileDialog::getOpenFileName(&wiz,"Choose header logo",{},"Logo (*.png *.jpg *.jpeg *.webp)");
        if(path.isEmpty())return;
        QFile source(path);
        if(source.open(QIODevice::ReadOnly))logoData=source.readAll();
        const auto image=QImage::fromData(logoData);
        if(image.isNull()){
            logoData.clear();
            QMessageBox::warning(&wiz,"Header logo","The image could not be opened.");
            return;
        }
        logoSize=image.size();
        logoExtension=QFileInfo(path).suffix().toLower();
        logo->setIcon(QPixmap::fromImage(image.scaled(48,32,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
        logo->setText("Remove logo");
    });
    auto* start = new QDateEdit(QDate(2027,1,1));
    start->setDateRange({1900,1,1},{2099,12,1});
    start->setDisplayFormat("MMMM yyyy");
    auto* week = new QComboBox;
    week->addItems({"Sunday","Monday"});
    auto* style=new QComboBox;
    style->addItems({"Classic grid","Open · borderless","Ledger · ruled rows","Holiday key · list below grid","Large print · four quarterly sheets","A1 year poster · 594 × 841 mm with holiday key"});
    form->addRow("Style",style);
    auto* industry=new QComboBox;
    industry->setObjectName("businessCategory");
    industry->addItem("Photo collage · five pictures");
    for (const auto& a:document::vectorAssets) {
        if (QString(a.id).startsWith("biz-") && industry->findText(a.category)<0)
            industry->addItem(a.category,a.colour);
    }
    if (property("businessWizard").toBool()) industry->setCurrentIndex(1);
    form->addRow("Business",industry);
    industry->setToolTip("Keep one wide photo and add four editable industry icons.");
    auto* language=new QComboBox;
    language->addItems({"Current language","English","Meitei Mayek","Bengali script (Manipuri)","Hindi"});
    language->setObjectName("setupLanguage");
    form->addRow("Language",language);
    auto* kit=new QComboBox;
    kit->addItem("Enter new details");
    QSettings prefs;
    prefs.beginGroup("brandKits3");
    for (auto key:prefs.childGroups()) kit->addItem(prefs.value(key+"/title").toString(),key);
    auto* remember=new QCheckBox("Save kit locally");
    remember->setToolTip("Keep the heading, contact details and logo in this user account. The same heading replaces a saved kit.");
    auto* kits=new QHBoxLayout;
    kits->addWidget(kit,1);kits->addWidget(remember);
    form->addRow("Brand kit",kits);
    connect(kit,&QComboBox::activated,second,[&](int index) {
        const QString prefix=kit->currentData().toString()+"/";
        for (auto* edit:{title,subtitle,footer,contact})
            edit->setText(index?prefs.value(prefix+edit->objectName()).toString():QString{});
        logoData=index?prefs.value(prefix+"logo").toByteArray():QByteArray{};
        logoExtension=prefs.value(prefix+"ext").toString();
        const auto image=QImage::fromData(logoData);
        logoSize=image.size();
        logo->setIcon(image.isNull()?QIcon{}:QIcon(QPixmap::fromImage(image.scaled(48,32,Qt::KeepAspectRatio))));
        logo->setText(image.isNull()?"Choose logo…":"Remove logo");
    });
    title->setObjectName("title");
    auto* choosePhotos=new QCheckBox("Choose photos immediately after creating the calendar");
    connect(&choices,&QButtonGroup::idToggled,second,[style](int i,bool checked){
        if(!checked)return;
        if(i>=4 && style->currentIndex()>=4) style->setCurrentIndex(0);
        for(int row=4;row<=5;++row) style->setItemData(row,i>=4?QVariant(0):QVariant(),Qt::UserRole-1);
    });
    auto* hol = new QCheckBox("Include public holidays");
    auto* lunar = new QCheckBox("Include Thaban (lunar dates)");
    hol->setChecked(true); lunar->setChecked(true);
    auto* info = new QLabel;
    info->setMinimumHeight(92);
    info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    form->addRow("Title",title);
    form->labelForField(title)->setMinimumWidth(86);
    form->addRow("Header logo",logo);
    form->addRow("Subtitle",subtitle);
    form->addRow("Footer left",footer);
    form->addRow("Footer right",contact);
    auto* dates=new QHBoxLayout;
    dates->addWidget(start,1);dates->addWidget(new QLabel("Week starts"));dates->addWidget(week);
    form->addRow("First month",dates);
    form->addRow(choosePhotos);
    auto* dataRow=new QHBoxLayout;dataRow->addWidget(hol);dataRow->addWidget(lunar);dataRow->addStretch();
    form->addRow(dataRow); form->addRow(info);
    wiz.addPage(second);
    auto refresh = [&]{
        auto a = start->date();
        const auto& preset=presets[choices.checkedId()];
        const bool branded=preset.layout!=PrintLayout::Standard;
        const bool pictures=document::isPhotoLayout(preset.layout);
        form->setRowVisible(industry,preset.layout==PrintLayout::Exhibit);
        form->setRowVisible(kits,pictures);
        form->setRowVisible(choosePhotos,pictures);
        form->setRowVisible(logo,pictures);
        for(auto* field:{subtitle,footer,contact})
            form->setRowVisible(field,document::isPhotoLayout(preset.layout));
        if (auto* label=qobject_cast<QLabel*>(form->labelForField(title)))
            label->setText(branded?"Heading":"Title");
        const auto infoData=coverage(a,12,holidays_,thaban_,hol->isChecked(),lunar->isChecked());
        auto missing=infoData.missing;
        bool ok = missing.empty();
        info->setText(span(a,12) + QString(" · %1 page(s)\n").arg(style->currentIndex()==4?4:style->currentIndex()==5?1:options(choices.checkedId()).calendarPages)
            + (preset.layout==PrintLayout::Exhibit && industry->currentIndex() ? "One wide photo and four editable icons\n" : branded?preset.hint+"\n":QString{}) + infoData.holidays+"\n"+infoData.lunar+"\n"
            + (ok ? "Double-click a date to add a birthday or event." :
            "Missing records — " + missing.join(", ") + ". Uncheck missing layers or use Advanced setup to load CSV files."));
        wiz.button(QWizard::FinishButton)->setEnabled(ok);
    };
    connect(&wiz,&QWizard::currentIdChanged,&wiz,refresh);
    connect(style,&QComboBox::currentIndexChanged,&wiz,refresh);
    connect(industry,&QComboBox::currentIndexChanged,&wiz,refresh);
    connect(start,&QDateEdit::dateChanged,&wiz,refresh);
    connect(hol,&QCheckBox::toggled,&wiz,refresh);
    connect(lunar,&QCheckBox::toggled,&wiz,refresh);
    if (!wiz.exec() || !confirmReplacement()) return;
    auto bo = options(choices.checkedId());
    if (language->currentIndex()) {
        int index=language->currentIndex()-1;
        const QStringList tags{"en","mni-Mtei","mni-Beng","hi-Deva"};
        QFile f(":/dictionaries/"+tags[index]+".json");
        localization::Dictionary fresh;
        std::string error;
        if (!f.open(QIODevice::ReadOnly) || !fresh.loadFromJsonString(f.readAll().toStdString(),error)) {
            QMessageBox::warning(this,"Language","Cannot load the selected dictionary.");return;
        }
        dict_=std::move(fresh);
        bo.tableOptions.numeralScript=static_cast<localization::NumeralScript>(index);
        if (index==1 || index==2) bo.tableOptions.thabanScript=static_cast<localization::LocaleId>(index);
        if (index!=0) bo.tableOptions.secondaryWeekdayLocale=localization::LocaleId::En;
    }
    bo.title = title->text().trimmed().toStdString();
    if (document::isPhotoLayout(bo.printLayout)) {
        if(!logoData.isEmpty()){
            bo.logoData=logoData.toStdString();
            bo.logoWidth=logoSize.width();bo.logoHeight=logoSize.height();
            bo.logoPath="assets/"+core::sha256Hex(bo.logoData).substr(0,16)+"."+logoExtension.toStdString();
        }
        if (remember->isChecked() && !title->text().trimmed().isEmpty()) {
            auto key=QString::fromStdString(core::sha256Hex(bo.title))+"/";
            for (auto* edit:{title,subtitle,footer,contact}) prefs.setValue(key+edit->objectName(),edit->text());
            prefs.setValue(key+"logo",logoData);
            prefs.setValue(key+"ext",logoExtension);
            prefs.sync();
            if (prefs.status()!=QSettings::NoError) QMessageBox::warning(this,"Brand kit","Could not save the kit locally.");
        }
        if (bo.printLayout==PrintLayout::Exhibit && industry->currentIndex() && subtitle->text().trimmed().isEmpty())
            subtitle->setText(industry->currentText().toUpper());
        bo.subtitle=subtitle->text().trimmed().toStdString();
        bo.footer=footer->text().trimmed().toStdString();
        bo.contact=contact->text().trimmed().toStdString();
    }
    if (style->currentIndex()==1) bo.tableOptions.gridMode=document::TableGridMode::Borderless;
    if (style->currentIndex()==2) bo.tableOptions.gridMode=document::TableGridMode::HorizontalLines;
    if (style->currentIndex()==3 && hol->isChecked()) bo.tableOptions.includeLegend=true;
    if (style->currentIndex()==4) {
        bo.calendarPages=4;bo.tableOptions.monthCount=3;bo.trimWidthMm=584;bo.trimHeightMm=457;
        bo.productType=document::ProductType::Quarterly;
    }
    if (style->currentIndex()==5) {
        bo.calendarPages=1;
        bo.tableOptions.monthCount=12;
        bo.trimWidthMm=594;
        bo.trimHeightMm=841;
        bo.productType=document::ProductType::Annual;
        bo.tableOptions.includeLegend=hol->isChecked();
    }
    bo.tableOptions.includeHolidays = hol->isChecked();
    bo.tableOptions.includeThaban = lunar->isChecked();
    calendar::WeekRules rules;
    if (week->currentIndex()) rules.firstWeekday=calendar::WeekStart::Monday;
    createProject(bo,rules,start->date().year(),start->date().month(),choices.checkedId()==1 && style->currentIndex()<4);
    if (bo.printLayout==PrintLayout::Exhibit && industry->currentIndex()) {
        auto& objects=doc_.pages.front().objects;
        std::vector<const document::VectorAsset*> icons;
        for (const auto& a:document::vectorAssets)
            if (industry->currentText()==a.category) icons.push_back(&a);
        const QColor accent(industry->currentData().toString());
        auto tint=[](DocObject& o,QColor c) {
            o.fill={document::ColorSpace::RGB,0,0,0,0,"",uint8_t(c.red()),uint8_t(c.green()),uint8_t(c.blue()),1.0};
        };
        std::vector<DocObject> artwork;
        for (auto& o:objects) {
            if (o.name=="Header band" || o.name=="Footer band") tint(o,accent.darker(140));
            if (o.name=="Year panel") tint(o,accent);
            if (o.kind!=ObjectKind::Image || o.name!="Photo" || artwork.size()>=4 || artwork.size()>=icons.size()) continue;
            o.kind=ObjectKind::Rect;
            o.metadata.erase("placeholder");
            o.name="Icon panel";
            tint(o,QColor(230+accent.red()/11,230+accent.green()/11,230+accent.blue()/11));
            auto icon=o;
            size_t index=artwork.size();
            if (industry->currentText()=="Jewellery") index=std::array<size_t,4>{0,4,6,8}[index];
            if (industry->currentText()=="Fashion") index=std::array<size_t,4>{0,6,7,8}[index];
            if (index>=icons.size()) continue;
            const auto& a=*icons[index];
            icon.id+="-symbol";icon.name=a.name;icon.metadata["shapeVariant"]=a.id;
            icon.zOrder+=1;tint(icon,accent);
            auto& r=icon.bounds;
            int64_t h=std::min(r.h*.56,r.w*.60/a.aspect),w=h*a.aspect;
            r={r.x+(r.w-w)/2,r.y+(r.h-h)/2,w,h};
            artwork.push_back(icon);
        }
        objects.insert(objects.end(),artwork.begin(),artwork.end());
        pageThumbCache_.clear();refreshPagesList();refreshCanvas();
    }
    if (document::isPhotoLayout(bo.printLayout) && choosePhotos->isChecked()) fillEmptyPhotos();
}

void MainWindow::openKeyboard() {
    if (currentPageIndex_>=doc_.pages.size()) return;
    scene_->commitActiveInlineTextEdit();
    if (propTextTimer_->isActive()) commitPropertyText();
    auto* obj=findSelectedObject();
    if (obj && meta(*obj,"calRole")=="dateNum") {
        editEvent(str(meta(*obj,"isoDate")));
        return;
    }
    if (obj && (obj->kind==document::ObjectKind::Text || obj->kind==document::ObjectKind::VariableText)) {
        if (obj->locked || scene_->selectedObjectIds().size()!=1) {
            statusBar()->showMessage("Select one unlocked text layer to type.",4500);
            return;
        }
        const auto id=str(obj->id);
        const auto old=str(obj->text);
        auto value=composeText(this,old=="Type here"?QString{}:old);
        if (!value || *value==old) return;
        selectObjectById(id);
        propText_->setPlainText(*value);
        commitPropertyText();
        selectObjectById(id);
        return;
    }
    auto value=composeText(this,{});
    if (!value || value->trimmed().isEmpty()) return;
    const auto trim=doc_.pages[currentPageIndex_].boxes.trimBox;
    insertObject(document::ObjectKind::Text,trim.w/12,trim.h/12,trim.w*5/6,16000,*value);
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
    enableKeyboard(personal);
    enableKeyboard(holiday);
    personal->setObjectName("eventName");
    personal->setPlaceholderText("Birthday, anniversary or other event");
    f->addRow("Date",date);
    f->addRow("Holiday name",holiday);
    f->addRow("Personal event",personal);
    auto* repeat=new QCheckBox("Repeat every year on this day");
    repeat->setObjectName("annualEvent");
    f->addRow(repeat);
    f->addRow(new QLabel("Clear a field to restore its default. Imported records stay unchanged."));
    auto load=[&]{
        auto key=date->date().toString(Qt::ISODate).toStdString();
        holiday->clear(); personal->clear();repeat->setChecked(false);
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
            repeat->setChecked(values.count("annual")!=0);
        }
    };
    load();
    QString draftName=personal->text(),draftCaption=holiday->text();
    bool draftRepeat=repeat->isChecked();
    auto dirty=[&]{return personal->text()!=draftName || holiday->text()!=draftCaption || repeat->isChecked()!=draftRepeat;};
    connect(date,&QDateEdit::dateChanged,&dlg,[&]{
        if (dirty()) return;
        load();
        draftName=personal->text();draftCaption=holiday->text();draftRepeat=repeat->isChecked();
    });
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    f->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if (!dlg.exec()) return;
    auto key=date->date().toString(Qt::ISODate).toStdString();
    if (key!=iso.toStdString() && doc_.dateStyleOverrides.count(key) && dirty() &&
        QMessageBox::question(this,"Existing event","Replace the event on "+str(key)+"?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
    bool full=repeat->isChecked() || (doc_.dateStyleOverrides.count(key) && doc_.dateStyleOverrides.at(key).count("annual"));
    updateCalendar("Edit event",false,false,[&]{
        auto& attrs=doc_.dateStyleOverrides[key];
        auto set=[&](std::string field,QString value) {
            if (value.trimmed().isEmpty()) attrs.erase(field);
            else attrs[field]=value.trimmed().toStdString();
        };
        set("caption",holiday->text());
        set("personal",personal->text());
        if (attrs.count("personal") && repeat->isChecked()) attrs["annual"]="1";
        else attrs.erase("annual");
        if (attrs.empty()) doc_.dateStyleOverrides.erase(key);
    },full ? std::string{} : key);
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

void MainWindow::adjustLayout(int requestedMonths) {
    const int per=currentTableTabOptions().monthCount;
    auto r=calendar_.range;
    QDate start(r.startYear,r.startMonth,1);
    const int oldMonths=r.monthCount;
    if (requestedMonths) r.monthCount=requestedMonths;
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
    if (!count) {
        if (requestedMonths) applyCalendarDataTabToAllPages("Change data range",false);
        return;
    }
    if (propTextTimer_->isActive()) commitPropertyText();
    scene_->commitActiveInlineTextEdit();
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
    if (requestedMonths) {
        msg.setText("Change printed range from "+span(start,oldMonths)+" to "+span(start,r.monthCount)+"?");
        dates->setText(QString("Resize to %1 sheets").arg(needed));
        sheets->hide();
        msg.setInformativeText(!simple ? "Custom tables must be resized individually." :
            displaced ? "Save an original copy to protect artwork on removed sheets." : "Artwork on retained sheets will stay in place.");
    }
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
        calendar_.range.monthCount=keep ? r.monthCount : count*per;
        if (!keep) return;
        int n=0;
        std::erase_if(doc_.pages,[&](const document::Page& p){
            return std::any_of(p.objects.begin(),p.objects.end(),[](auto& o){return !meta(o,"tableId").empty();}) && ++n>needed;
        });
        while (count++<needed) {
            auto p=doc_.pages[last];
            p.id=QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
            std::erase_if(p.objects,[](const auto& o){return meta(o,"tableId").empty();});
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
    if (propTextTimer_->isActive()) commitPropertyText();
    scene_->commitActiveInlineTextEdit();
    dlg.setWindowTitle("Apply shared design");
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
    auto* master=add("Link shared text as a master • update all linked copies when edited",false);
    auto* targets=new QListWidget;
    targets->setObjectName("designPages");
    targets->setMaximumHeight(154);
    for (size_t i=0;i<doc_.pages.size();++i) {
        if (i==currentPageIndex_ || doc_.pages[i].role!="month") continue;
        auto* item=new QListWidgetItem(str(doc_.pages[i].name),targets);
        item->setData(Qt::UserRole,int(i));
        item->setCheckState(Qt::Checked);
    }
    box->addWidget(new QLabel("Update these months. Uncheck a month to keep local edits."));
    box->addWidget(targets);
    auto* clear=new QPushButton("Select none / all");
    box->addWidget(clear);
    connect(clear,&QPushButton::clicked,&dlg,[targets]{
        bool any=false;
        for(int i=0;i<targets->count();++i) any|=targets->item(i)->checkState()==Qt::Checked;
        for(int i=0;i<targets->count();++i) targets->item(i)->setCheckState(any?Qt::Unchecked:Qt::Checked);
    });
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel);
    box->addWidget(buttons);
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dlg,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if (!dlg.exec()) return;
    auto before=DocumentLayoutSnapshot::capture(doc_);
    auto& source=doc_.pages[currentPageIndex_];
    for (int t=0;t<targets->count();++t) {
        if(targets->item(t)->checkState()!=Qt::Checked) continue;
        auto& page=doc_.pages[targets->item(t)->data(Qt::UserRole).toInt()];
        if (&page==&source || page.role!="month") continue;
        int imageIndex=0;
        for (auto& o:source.objects) {
            if (!artwork(o)) continue;
            bool image=o.kind==ObjectKind::Image;
            bool text=o.kind==ObjectKind::Text || o.kind==ObjectKind::VariableText;
            if (image ? !frames->isChecked() && !photos->isChecked() : !(text?headings:shapes)->isChecked()) continue;
            auto key=meta(o,"designSource");
            if (key.empty()) key=source.id+"/"+o.id;
            o.metadata["designSource"]=key;
            if(text && master->isChecked())o.metadata["masterText"]="1";
            int index=0;
            auto it=std::find_if(page.objects.begin(),page.objects.end(),[&](const auto& other){
                return image ? artwork(other) && other.kind==ObjectKind::Image && index++==imageIndex :
                    meta(other,"designSource")==key || page.id+"/"+other.id==key;
            });
            if (image) ++imageIndex;
            if (it!=page.objects.end() && (it->locked || it->metadata.count("localText"))) continue;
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
            if (fix && code=="MISSING_ASSET") {replaceImageById(str(obj.id));return;}
            if (fix && code=="DATE_POSITION") {fixDatePositions();return;}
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
    add("Selected pages · PDF",5);
    add("Production checks and ICC output…",6);
    int choice=dlg.exec();
    if(choice==5){pageSelectionExport();return;}
    if(choice==6){productionCheck();return;}
    if (!choice) return;
    if (choice==4) {openPrintStudio();return;}
    bool png=choice==3;
    auto report=preflight::PreflightService::check(doc_,calendar_,{},png ? int(currentPageIndex_) : -1);
    if (report.hasBlockingErrors()) {
        if(png) {
            for (const auto& issue:report.findings) if(issue.severity==preflight::FindingSeverity::Error) {
                QMessageBox::warning(this,"Page needs attention",str(issue.message));
                jumpToIssue(str(issue.location),str(issue.code),false);return;
            }
        }
        openPrintStudio();return;
    }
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
