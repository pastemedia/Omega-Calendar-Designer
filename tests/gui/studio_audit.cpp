#include "ui/vector_path.hpp"
#include <QListWidget>
#include <QDialogButtonBox>
#include <QAction>
#include "ui/main_window.hpp"
#include "ui/dialogs.hpp"
#include "preflight/preflight_service.hpp"
#include "export/pdf_exporter.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QLineEdit>
#include <QGraphicsView>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QTabWidget>
#include <QToolButton>
#include <QWizard>
#include <iostream>

using namespace omega;
#define VERIFY(expr) do { if (!(expr)) { std::cerr<<"Audit regression at "<<__LINE__<<" " #expr<<std::endl;return 1;} }while(false)
int main(int argc,char** argv) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    for (const auto& a : document::vectorAssets) {
        const auto path=ui::assetPath(a,QRectF(0,0,100,100));
        VERIFY(!path.isEmpty() && path.boundingRect().width()>75 && path.boundingRect().height()>60);
    }
    QTemporaryDir dir;
    VERIFY(dir.isValid());
    ui::NewProjectDialog setup;
    QString error;
    std::string csv="Date,Day,Holiday_Name\n2027-01-01,Friday,New Year\n";
    VERIFY(setup.loadHolidayCsvBytes(csv,"one.csv",&error));
    VERIFY(!setup.loadHolidayCsvBytes(csv+"2027-02-31,Friday,Impossible\n","bad.csv",&error));
    VERIFY(error.contains("Row") && setup.customHolidayReport().rawCsv==csv);
    ui::MainWindow w;
    w.resize(1024,650);w.show();app.processEvents();
    auto run=[&](const QString& name) {
        for(auto* a:w.findChildren<QAction*>())if(a->text()==name){a->trigger();app.processEvents();return true;}
        return false;
    };
    auto check=[&](std::string code) {
        auto report=preflight::PreflightService::check(w.document(),w.calendar());
        for(auto& f:report.findings)if(f.code==code)return true;
        return false;
    };
    auto date=[&](const std::string& iso)->const document::DocObject& {
        for(auto& o:w.document().pages.front().objects)if(o.metadata.count("calRole") &&
            o.metadata.at("calRole")=="dateNum" && o.metadata.at("isoDate")==iso)return o;
        throw std::runtime_error("No date "+iso);
    };
    auto select=[&]{w.selectObjectById(QString::fromStdString(date("2027-01-05").id));};
    select();
    const auto fit=w.canvasView()->transform().m11();
    VERIFY(run("Zoom to selection") && w.canvasView()->transform().m11()>fit);
    auto* x=w.findChild<QDoubleSpinBox*>("selectionX");
    VERIFY(x);
    x->setValue(document::umToMm(date("2027-01-06").bounds.x));
    VERIFY(check("DATE_POSITION"));
    VERIFY(!export_engine::PdfExporter::exportDocumentPdf(dir.filePath("wrong.pdf"),w.document(),w.calendar(),{},error));
    VERIFY(run("Fit misplaced dates into cells") && !check("DATE_POSITION"));
    select();
    x->setValue(x->value()+0.65);
    auto pos=date("2027-01-05").bounds.x;
    auto* holidays=w.findChild<QCheckBox*>("calendarHolidays");
    VERIFY(holidays);
    holidays->click();
    VERIFY(date("2027-01-05").bounds.x==pos);
    holidays->click();
    select();
    QTimer::singleShot(0,[]{
        auto* d=QApplication::activeModalWidget();
        d->findChild<QLineEdit*>("eventName")->setText("Birthday");
        d->findChild<QCheckBox*>("annualEvent")->setChecked(true);
        d->findChild<QDateEdit*>()->setDate({2027,1,6});
        static_cast<QDialog*>(d)->accept();
    });
    VERIFY(run("Add event"));
    VERIFY(w.document().dateStyleOverrides.at("2027-01-06").at("personal")=="Birthday");
    QSpinBox* months=nullptr;
    for(auto* spin:w.findChildren<QSpinBox*>())if(spin->maximum()==240 && spin->minimum()==1)months=spin;
    VERIFY(months);
    for(int count:{6,18,12}) {
        QTimer::singleShot(0,[]{
            if(auto* m=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))m->defaultButton()->click();
        });
        months->setValue(count);
        VERIFY(int(w.document().pages.size())==count && w.calendar().range.monthCount==count);
        if(count==18) {
            bool birthday=false;
            for(auto& o:w.document().pages.at(12).objects)if(o.text=="Birthday")birthday=true;
            VERIFY(birthday && check("THABAN_GAP"));
        }
    }
    VERIFY(!check("THABAN_GAP"));
    auto* add=w.findChild<QPushButton*>("quickText");
    auto* editor=w.findChild<QPlainTextEdit*>();
    VERIFY(add && editor);
    add->click();app.processEvents();
    w.scene()->commitActiveInlineTextEdit();
    auto& first=w.document().pages.front();
    w.selectObjectById(QString::fromStdString(first.objects.back().id));
    editor->setPlainText("Alpha");
    VERIFY(w.saveOcal(dir.filePath("first.ocal")));
    auto apply=[&]{
        QTimer::singleShot(0,[]{static_cast<QDialog*>(QApplication::activeModalWidget())->accept();});
        return run("Apply design");
    };
    VERIFY(apply());
    w.findChild<QToolButton*>("next")->click();
    for(auto& o:w.document().pages.at(1).objects) if(o.text=="Alpha"){w.selectObjectById(QString::fromStdString(o.id));break;}
    editor->setPlainText("Bravo");
    VERIFY(w.saveOcal(dir.filePath("second.ocal")));
    VERIFY(apply());
    for(auto& p:w.document().pages){
        int copies=0;
        for(auto& o:p.objects){VERIFY(o.text!="Alpha");if(o.text=="Bravo")++copies;}
        VERIFY(copies==1);
    }
    VERIFY(!check("TEXT_COLLISION"));
    for(auto* b:w.findChildren<QPushButton*>())if(b->toolTip()=="Duplicate current page"){b->click();break;}
    VERIFY(check("REPEATED_MONTH"));
    VERIFY(w.saveOcal(dir.filePath("copies.ocal")));
    auto* mode=w.findChild<QComboBox*>("workspaceMode");
    mode->setCurrentIndex(0);
    QTimer::singleShot(0,[]{
        auto* wiz=qobject_cast<QWizard*>(QApplication::activeModalWidget());
        for(auto* b:wiz->findChildren<QToolButton*>())if(b->text().startsWith("Photo"))b->click();
        wiz->next();wiz->button(QWizard::FinishButton)->click();
    });
    VERIFY(run("New calendar…"));
    auto path=dir.filePath("input.png");
    QImage photo(800,600,QImage::Format_RGB32);photo.fill(Qt::darkGreen);
    VERIFY(photo.save(path));
    auto choose=[](QString file){
        QTimer::singleShot(0,[file]{
            auto* d=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!d){static_cast<QDialog*>(QApplication::activeModalWidget())->reject();return;}
            d->selectFile(file);static_cast<QDialog*>(d)->accept();
        });
    };
    choose(path);w.findChild<QPushButton*>("quickPhoto")->click();
    VERIFY(check("MISSING_ASSET"));
    auto out=dir.filePath("one.png");
    QTimer::singleShot(0,[&]{static_cast<QDialog*>(QApplication::activeModalWidget())->done(3);choose(out);});
    VERIFY(run("Export"));
    VERIFY(QImage(out).height()==2048 && check("MISSING_ASSET"));
    VERIFY(w.saveOcal(dir.filePath("photo.ocal")));
    QTimer::singleShot(0,[]{
        auto* wiz=qobject_cast<QWizard*>(QApplication::activeModalWidget());
        wiz->next();
        for(auto* combo:wiz->findChildren<QComboBox*>()){
            int index=combo->findText("A1 year poster",Qt::MatchStartsWith);
            if(index>=0)combo->setCurrentIndex(index);
        }
        wiz->button(QWizard::FinishButton)->click();
    });
    VERIFY(run("New calendar…") && w.document().pages.size()==1);
    int keys=0;
    for(auto& o:w.document().pages.front().objects)
        if(o.metadata.count("calRole") && o.metadata.at("calRole")=="legendItem")++keys;
    VERIFY(keys==65);
    VERIFY(w.saveOcal(dir.filePath("poster.ocal")));
    QTimer::singleShot(0,[&]{
        auto* wizard=qobject_cast<QWizard*>(QApplication::activeModalWidget());
        auto* tabs=wizard->findChild<QTabWidget*>("templateCategories");
        tabs->setCurrentIndex(1);
        for(auto* b:wizard->findChildren<QToolButton*>())
            if(b->text().startsWith("Exhibit")) b->click();
        wizard->next();
        wizard->findChild<QLineEdit*>("printSubtitle")->setText("Studio");
        wizard->findChild<QLineEdit*>("printFooter")->setText("Office");
        wizard->findChild<QLineEdit*>("printContact")->setText("Imphal");
        choose(path);
        wizard->findChild<QPushButton*>("headerLogo")->click();
        wizard->button(QWizard::FinishButton)->click();
    });
    VERIFY(run("New calendar…"));
    VERIFY(w.document().pages.size()==1);
    auto countImages=[&](bool filled){
        int n=0;
        for(auto& o:w.document().pages.front().objects)
            if(o.kind==document::ObjectKind::Image && o.assetPath.empty()!=filled) ++n;
        return n;
    };
    VERIFY(countImages(false)==5 && countImages(true)==1);
    QTimer::singleShot(0,[&]{
        static_cast<QDialog*>(QApplication::activeModalWidget())->done(4);
        choose(path);
    });
    VERIFY(run("Photos · 5 empty"));
    VERIFY(countImages(false)==4 && countImages(true)==2);
    VERIFY(w.saveOcal(dir.filePath("exhibit.ocal")));
    VERIFY(w.loadOcal(dir.filePath("exhibit.ocal")));
    VERIFY(countImages(false)==4 && countImages(true)==2);
    bool browsed=false;
    QTimer::singleShot(0,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* list=dialog->findChild<QListWidget*>();
        auto* search=dialog->findChild<QLineEdit*>();
        auto* category=dialog->findChild<QComboBox*>();
        auto* buttons=dialog->findChild<QDialogButtonBox*>();
        if (!list || !search || !category || !buttons) {dialog->reject();return;}
        auto visible=[&] {
            int n=0;
            for (int i=0;i<list->count();++i) if (!list->item(i)->isHidden()) ++n;
            return n;
        };
        bool groups=category->count()>=16 && QFile::exists(":/licenses/Lucide.txt");
        for (int i=4;i<category->count();++i) {
            category->setCurrentIndex(i);
            groups=groups && visible()>=12;
        }
        category->setCurrentIndex(0);
        search->setText("Health care");
        groups=groups && visible()==12;
        search->setText("jewelry ring");
        groups=groups && visible()>=1;
        category->setCurrentText("Icons");
        search->setText("missing-asset");
        bool empty=!list->currentItem();
        search->setText("moon");
        browsed=groups && empty && list->count()>=180 && list->currentItem() &&
                list->currentItem()->data(Qt::UserRole).toString()=="moon";
        category->setCurrentText("Jewellery");
        search->setText("diamond ring");
        dialog->accept();
    });
    VERIFY(run("Asset library…") && browsed);
    VERIFY(w.document().pages.front().objects.back().metadata.at("shapeVariant")=="biz-solitaire");
    VERIFY(w.document().pages.front().objects.back().fill.r==0x90);
    auto* width=w.findChild<QDoubleSpinBox*>("selectionWidth");
    VERIFY(width);
    width->setValue(35);
    VERIFY(w.document().pages.front().objects.back().bounds.w==35000);
    for (auto* chip:w.findChildren<QPushButton*>("swatchChip"))
        if (chip->toolTip()=="Crimson") {chip->click();break;}
    VERIFY(w.document().pages.front().objects.back().fill.r==192);
    VERIFY(w.saveOcal(dir.filePath("assets.ocal")));
    VERIFY(w.loadOcal(dir.filePath("assets.ocal")));
    VERIFY(w.document().pages.front().objects.back().metadata.at("shapeVariant")=="biz-solitaire");
    VERIFY(w.document().pages.front().objects.back().bounds.w==35000);
    VERIFY(w.document().pages.front().objects.back().fill.r==192);
    std::cout<<"Studio audit scenarios passed\n";
}
