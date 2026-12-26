#include "ui/main_window.hpp"
#include "ui/press_output.hpp"
#include "document/ocal_archive.hpp"
#include "export/pdf_exporter.hpp"
#include "export/svg_exporter.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QStandardPaths>
#include <QWizard>
#include <iostream>

using namespace omega;
#define VERIFY(x) do {if (!(x)) {std::cerr<<"Studio 3 failure "<<__LINE__<<" " #x<<std::endl;return 1;}} while(false)
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QTemporaryDir dir;
    VERIFY(dir.isValid());
    QStandardPaths::setTestModeEnabled(true);
#ifndef Q_OS_WIN
    qputenv("HOME",dir.path().toUtf8());
#endif
    app.setOrganizationName("StudioTests");
    app.setApplicationName(QFileInfo(dir.path()).fileName());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
    ui::MainWindow w;
    w.resize(1040,680);w.show();app.processEvents();
    auto run=[&](QString name){
        for (auto* a:w.findChildren<QAction*>()) if (a->text()==name) {a->trigger();app.processEvents();return true;}
        return false;
    };
    auto modal=[](){return qobject_cast<QDialog*>(QApplication::activeModalWidget());};
    auto screenshot=[&](QWidget* widget,QString name){
        if (argc>1) widget->grab().save(QString(argv[1])+"/"+name+".png");
    };
    bool ready=false;
    QTimer::singleShot(0,[&]{
        auto* setup=qobject_cast<QWizard*>(modal());
        if (!setup) return;
        setup->next();app.processEvents();
        auto* industry=setup->findChild<QComboBox*>("businessCategory");
        auto* lang=setup->findChild<QComboBox*>("setupLanguage");
        if (!industry || !industry->isVisible() || !lang) {setup->reject();return;}
        industry->setCurrentText("Jewellery");lang->setCurrentIndex(2);
        setup->findChild<QLineEdit*>("title")->setText("Studio");
        setup->findChild<QLineEdit*>("printContact")->setText("Imphal");
        for (auto* b:setup->findChildren<QCheckBox*>()) if (b->text().contains("Save kit")) b->setChecked(true);
        screenshot(setup,"setup");
        ready=true;setup->button(QWizard::FinishButton)->click();
    });
    VERIFY(run("Business calendars…") && ready);
    auto objects=[&]() -> const auto& {return w.document().pages.front().objects;};
    VERIFY(w.document().pages.size()==1);
    QStringList ids;
    int frames=0;
    for (auto& o:objects()) {
        if (o.metadata.count("shapeVariant") && o.metadata.at("shapeVariant").starts_with("biz-")) ids<<QString::fromStdString(o.id);
        if (o.kind==document::ObjectKind::Image) ++frames;
    }
    VERIFY(ids.size()==4 && frames==1);
    VERIFY(!QSettings().value("library/recent").isValid());
    QSettings kits;kits.beginGroup("brandKits3");VERIFY(kits.childGroups().size()==1);
    const auto path=dir.filePath("copy.ocal");
    VERIFY(w.saveOcal(path));
    w.scene()->selectObjectsByIds(ids.mid(0,2));w.groupSelectedObjects();
    w.scene()->selectObjectsByIds(ids);w.groupSelectedObjects();
    w.scene()->selectObjectsByIds(ids);w.ungroupSelectedObjects();
    int grouped=0;
    for (auto& o:objects()) if (ids.contains(QString::fromStdString(o.id)) && o.metadata.count("groupId")) ++grouped;
    VERIFY(grouped==2);
    static_cast<canvas::CanvasView*>(w.canvasView())->assetDropped("swell",80000,50000);
    VERIFY(objects().back().metadata.at("shapeVariant")=="swell");
    QTimer::singleShot(0,[&]{if(auto* d=modal()){screenshot(d,"curve");d->accept();}});
    VERIFY(run("Edit curve nodes…"));
    VERIFY(objects().back().metadata.at("shapeVariant").starts_with("curve:"));
    auto* recovery=w.findChild<QTimer*>("projectRecovery");
    VERIFY(recovery && QMetaObject::invokeMethod(recovery,"timeout",Qt::DirectConnection));
    QDir snapshots(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/Recovery");
    qInfo()<<"Recovery path"<<snapshots.absolutePath()<<snapshots.exists();
    auto saved=snapshots.entryList({"*.ocal"},QDir::Files);
    VERIFY(saved.size()==1);
    document::Document recovered;std::string loadError;
    VERIFY(document::OcalArchive::load(snapshots.filePath(saved.first()).toStdString(),recovered,loadError));
    VERIFY(recovered.pages.front().objects.back().metadata.at("shapeVariant").starts_with("curve:"));
    VERIFY(w.saveOcal(path));
    VERIFY(!QFile::exists(snapshots.filePath(saved.first())));
    VERIFY(QDir(path+".versions").entryList({"*.ocal"},QDir::Files).size()==1);
    VERIFY(w.loadOcal(path));
    VERIFY(objects().back().metadata.at("shapeVariant").starts_with("curve:"));
    QTimer::singleShot(0,[&] {
        if (auto* d=modal()) {
            auto* list=d->findChild<QListWidget*>();
            for (auto* b:d->findChildren<QPushButton*>()) if (b->text()=="Favourite") b->click();
            auto* c=d->findChild<QComboBox*>();c->setCurrentText("Favourites");
            ready=list->currentItem() && list->currentItem()->data(Qt::UserRole).toString()=="swell";
            screenshot(d,"assets");d->reject();
        }
    });
    ready=false;VERIFY(run("Asset library…") && ready);
    for (auto name:{"Brand kits…","Replace colour…","Grid presets…","Production checks…"}) {
        QTimer::singleShot(0,[&]{if(auto* d=modal()){screenshot(d,d->windowTitle().split(" ").first());d->reject();}});
        VERIFY(run(name));
    }
    // The same image name may already refer to different bytes in a second project.
    auto first=w.document();
    auto& pic=first.pages[0].objects.back();
    pic.kind=document::ObjectKind::Image;pic.assetPath="assets/photo.png";pic.metadata.clear();
    pic.imagePixelW=pic.imagePixelH=1000;
    QImage img(1000,1000,QImage::Format_RGB32);img.fill(Qt::darkGreen);
    const auto png=dir.filePath("sample.png");VERIFY(img.save(png));
    QFile f(png);VERIFY(f.open(QIODevice::ReadOnly));
    const auto pixels=f.readAll().toStdString();first.assets[pic.assetPath]=pixels;
    std::string err;
    auto one=dir.filePath("one.ocal"),two=dir.filePath("two.ocal");
    VERIFY(document::OcalArchive::save(one.toStdString(),first,err));
    first.assets[pic.assetPath]="different";first.pages[0].objects.pop_back();
    VERIFY(document::OcalArchive::save(two.toStdString(),first,err));
    VERIFY(w.loadOcal(one));w.selectObjectById(QString::fromStdString(objects().back().id));
    VERIFY(run("Copy\tCtrl+C"));
    VERIFY(w.loadOcal(two));VERIFY(run("Paste\tCtrl+V"));
    VERIFY(w.document().assets.at(objects().back().assetPath)==pixels);
    VERIFY(w.document().assets.at("assets/photo.png")=="different");
    if (argc>2) {
        QTemporaryDir scratch;
        export_engine::SvgExportOptions opts;
        opts.includeBleed=opts.includeCropMarks=opts.includeRegistrationMarks=false;
        opts.includeColorBar=opts.includeBindingMarks=opts.includeFoldLines=false;
        QString error;
        auto proof=w.document();
        for (auto& o:proof.pages.front().objects)
            if (o.kind==document::ObjectKind::Image) {o.assetPath=objects().back().assetPath;o.imagePixelW=o.imagePixelH=1000;}
        VERIFY(export_engine::PdfExporter::exportDocumentPdf(scratch.filePath("source.pdf"),proof,w.calendar(),opts,error));
        error=ui::convertPressPdf(&w,"gs",argv[2],scratch.path(),QString(argv[1])+"/proof.pdf",true,1);
        if (!error.isEmpty()) std::cerr<<error.toStdString()<<std::endl;
        VERIFY(error.isEmpty());
    }
    std::cout<<"Studio 3 scenarios passed\n";
}
