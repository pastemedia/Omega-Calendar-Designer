#include "ui/main_window.hpp"
#include "ui/typing.hpp"
#include "export/pdf_exporter.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QGraphicsView>
#include <QFrame>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <iostream>

using namespace omega;
#define VERIFY(expr) do { if (!(expr)) { std::cerr<<"Typing regression at "<<__LINE__<<" " #expr<<std::endl;return 1;} }while(false)

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QTemporaryDir dir;
    VERIFY(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
    QCoreApplication::setOrganizationName("OmegaTest");
    using ui::KeyboardScript;
    VERIFY(ui::phoneticInput(u"meitei mayek",KeyboardScript::Mayek)=="ꯃꯩꯇꯩ ꯃꯌꯦꯛ");
    VERIFY(ui::phoneticInput(u"baanglaa 2027",KeyboardScript::Bengali)=="বাংলা ২০২৭");
    VERIFY(ui::phoneticInput(u"BAnglA",KeyboardScript::Bengali)=="বাংলা");
    VERIFY(ui::phoneticInput(u"namaste hindii 2027",KeyboardScript::Hindi)=="नमस्ते हिन्दी २०२७");
    ui::MainWindow w;
    w.resize(1024,650);w.show();app.processEvents();
    QAction* keyboard=nullptr;
    for(auto* action:w.findChildren<QAction*>()) if(action->text()=="Keyboard")keyboard=action;
    VERIFY(keyboard);
    QTimer::singleShot(0,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        auto* language=d->findChild<QComboBox*>("typingScript");
        auto* roman=d->findChild<QLineEdit*>("romanInput");
        auto* edit=d->findChild<QPlainTextEdit*>("typingText");
        language->setCurrentIndex(0);
        roman->setText("meitei mayek ");
        roman->returnPressed();
        language->setCurrentIndex(1);
        roman->setText("baanglaa ");
        roman->returnPressed();
        language->setCurrentIndex(2);
        for(auto* key:d->findChildren<QToolButton*>()) if(key->text()=="क")key->click();
        for(auto* key:d->findChildren<QToolButton*>()) if(key->accessibleName()=="ि")key->click();
        edit->insertPlainText(" ");
        roman->setText("namaste");
        d->accept();
    });
    keyboard->trigger();
    const std::string expected="ꯃꯩꯇꯩ ꯃꯌꯦꯛ বাংলা कि नमस्ते";
    auto last=[&]{return w.document().pages.front().objects.back();};
    VERIFY(last().text==expected);
    auto id=QString::fromStdString(last().id);
    w.selectObjectById(id);
    QTimer::singleShot(0,[]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        d->findChild<QPlainTextEdit*>("typingText")->clear();
        d->reject();
    });
    keyboard->trigger();
    VERIFY(last().text==expected);
    QTimer::singleShot(0,[]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        d->findChild<QPlainTextEdit*>("typingText")->insertPlainText(" २०२७");
        d->accept();
    });
    keyboard->trigger();
    VERIFY(last().text==expected+" २०२७");
    QAction* type=nullptr;
    for (auto* action:w.findChildren<QAction*>()) if(action->text()=="Type") type=action;
    VERIFY(type);
    w.activateWindow();app.processEvents();
    w.fitPage();
    const auto pageScale=w.canvasView()->transform().m11();
    type->trigger();
    app.processEvents();
    auto* strip=w.findChild<QFrame*>("canvasTyping");
    VERIFY(strip && strip->isVisible() && w.canvasView()->hasFocus() && !app.activeModalWidget());
    auto choose=[&](QString label) {
        for(auto* button:strip->findChildren<QToolButton*>()) if(button->text()==label) {
            button->click();
            return true;
        }
        return false;
    };
    auto key=[&](int code,QString value={},Qt::KeyboardModifiers mods={}) {
        for(auto kind:{QEvent::KeyPress,QEvent::KeyRelease}){
            QKeyEvent event(kind,code,mods,value);
            QApplication::sendEvent(w.canvasView(),&event);
        }
    };
    auto enter=[&](QString value){
        for(auto ch:value) key(ch.toUpper().unicode(),QString(ch));
    };
    auto live=[&]{
        QString oid,content;
        int pos=0,len=0;
        w.scene()->activeInlineSelection(oid,pos,len,content);
        return content;
    };
    VERIFY(w.canvasView()->transform().m11()>pageScale);
    VERIFY(choose("Meitei Mayek"));
    enter("meitei mayek ");
    VERIFY(live()=="ꯃꯩꯇꯩ ꯃꯌꯦꯛ ");
    key(Qt::Key_Space," ",Qt::ControlModifier);
    VERIFY(w.scene()->typingMode()==2);
    enter("baanglaa ");
    VERIFY(choose("Hindi"));
    enter("ki namastx");
    key(Qt::Key_Backspace);
    enter("e");
    VERIFY(live()==QString::fromStdString(expected));
    VERIFY(w.findChild<QPlainTextEdit*>()->toPlainText()==live());
    VERIFY(choose("ABC"));
    enter(" 2027");
    VERIFY(choose("Done"));
    app.processEvents();
    app.processEvents();
    VERIFY(qAbs(w.canvasView()->transform().m11()-pageScale)<0.04);
    VERIFY(last().text==expected+" 2027" && !strip->isVisible());
    VERIFY(w.scene()->beginInlineTextEdit(id));
    enter("Cancel this");
    key(Qt::Key_Escape);
    VERIFY(last().text==expected+" 2027");
    VERIFY(w.scene()->beginInlineTextEdit(id));
    VERIFY(choose("Hindi"));
    QInputMethodEvent native;
    native.setCommitString(QString::fromStdString(expected+" २०२७"));
    QApplication::sendEvent(w.canvasView(),&native);
    key(Qt::Key_Return,{},Qt::ControlModifier);
    VERIFY(last().text==expected+" २०२७");
    auto path=dir.filePath("typing.ocal");
    VERIFY(w.saveOcal(path) && w.loadOcal(path));
    VERIFY(last().text==expected+" २०२७");
    QString error;
    VERIFY(export_engine::PdfExporter::exportDocumentPdf(dir.filePath("typing.pdf"),w.document(),w.calendar(),{},error));
    std::cout<<"Typing scenarios passed\n";
}
