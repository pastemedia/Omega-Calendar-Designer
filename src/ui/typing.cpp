#include "ui/typing.hpp"
#include "localization/mayek_script.hpp"
#include "ui/icons.hpp"
#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>

namespace omega::ui {
namespace {
// Longest spellings first. A consonant followed by another takes a virama.
// An explicit 'a' retains the inherent vowel.
struct Letter { QString roman, bn, hi, bnSign, hiSign; };
const Letter letters[] = {
    {"A","আ","आ","া","ा"},{"I","ঈ","ई","ী","ी"},{"U","ঊ","ऊ","ূ","ू"},
    {"aa","আ","आ","া","ा"},{"ii","ঈ","ई","ী","ी"},{"ee","ঈ","ई","ী","ी"},
    {"uu","ঊ","ऊ","ূ","ू"},{"oo","ঊ","ऊ","ূ","ू"},{"ai","ঐ","ऐ","ৈ","ै"},
    {"au","ঔ","औ","ৌ","ौ"},{"a","অ","अ","",""},{"i","ই","इ","ি","ि"},
    {"u","উ","उ","ু","ु"},{"e","এ","ए","ে","े"},{"o","ও","ओ","ো","ो"},
    {"chh","ছ","छ",{},{}},{"kh","খ","ख",{},{}},{"gh","ঘ","घ",{},{}},
    {"ch","চ","च",{},{}},{"jh","ঝ","झ",{},{}},{"Th","ঠ","ठ",{},{}},
    {"Dh","ঢ","ढ",{},{}},{"th","থ","थ",{},{}},{"dh","ধ","ध",{},{}},
    {"ph","ফ","फ",{},{}},{"bh","ভ","भ",{},{}},{"sh","শ","श",{},{}},
    {"Sh","ষ","ष",{},{}},{"ny","ঞ","ञ",{},{}},{"k","ক","क",{},{}},
    {"g","গ","ग",{},{}},{"c","চ","च",{},{}},{"j","জ","ज",{},{}},
    {"T","ট","ट",{},{}},{"D","ড","ड",{},{}},{"N","ণ","ण",{},{}},
    {"t","ত","त",{},{}},{"d","দ","द",{},{}},{"n","ন","न",{},{}},
    {"p","প","प",{},{}},{"f","ফ","फ़",{},{}},{"b","ব","ब",{},{}},
    {"m","ম","म",{},{}},{"y","য","य",{},{}},{"r","র","र",{},{}},
    {"l","ল","ल",{},{}},{"v","ভ","व",{},{}},{"w","ৱ","व",{},{}},
    {"s","স","स",{},{}},{"h","হ","ह",{},{}}
};
struct Layout {
    QString name, font, example, keys;
};
const Layout layouts[] = {
    {"Meitei Mayek · ꯃꯩꯇꯩ ꯃꯌꯦꯛ","Noto Sans Meetei Mayek","meitei",
     "ꯀꯁꯂꯃꯄꯅꯆꯇꯈꯉꯊꯋꯌꯍꯎꯏꯐꯑꯒꯓꯔꯕꯖꯗꯘꯙꯚ ꯛꯜꯝꯞꯟꯠꯡꯢ ꯣꯤꯥꯦꯧꯨꯩꯪ꯫꯬꯭ ꯰꯱꯲꯳꯴꯵꯶꯷꯸꯹"},
    {"Bengali · বাংলা","Noto Sans Bengali","baanglaa",
     "অআইঈউঊঋএঐওঔ কখগঘঙচছজঝঞটঠডঢণতথদধনপফবভমযরলশষসহড়ঢ়য়ৎৰৱ ািীুূৃেৈোৌ্ংঃঁ়। ০১২৩৪৫৬৭৮৯"},
    {"Hindi · हिन्दी","Noto Sans Devanagari","namaste",
     "अआइईउऊऋएऐओऔऑ कखगघङचछजझञटठडढणतथदधनपफबभमयरलवशषसहळ ािीुूृेैोौॉ्ंःँ़। ०१२३४५६७८९"}
};
}

QString phoneticInput(QStringView roman, KeyboardScript script) {
    if (script==KeyboardScript::Mayek)
        return QString::fromStdString(localization::latinToMayek(roman.toString().toStdString()));
    const bool bn=script==KeyboardScript::Bengali;
    QString result;
    bool consonant=false;
    while (!roman.isEmpty()) {
        const QChar ch=roman.front();
        if ((bn && roman.startsWith(u"ng")) || ch=='M') {
            result+=bn?"ং":"ं";
            roman=roman.sliced(ch=='M'?1:2);
            consonant=false;
            continue;
        }
        const Letter* match=nullptr;
        for (const auto& l:letters) if (roman.startsWith(l.roman)) {match=&l;break;}
        if (!match && ch.isUpper()) {
            for (const auto& l:letters)
                if (!l.roman.front().isUpper() && roman.startsWith(l.roman,Qt::CaseInsensitive)) {
                    match=&l;
                    break;
                }
        }
        if (!match) {
            if (ch>='0' && ch<='9') result+=QChar((bn?0x09E6:0x0966)+ch.digitValue());
            else result+=ch;
            consonant=false;
            roman=roman.sliced(1);
            continue;
        }
        const bool vowel=!match->hiSign.isNull();
        if (consonant && !vowel) result+=bn?"্":"्";
        if (vowel && consonant) result+=bn?match->bnSign:match->hiSign;
        else result+=bn?match->bn:match->hi;
        consonant=!vowel;
        roman=roman.sliced(match->roman.size());
    }
    return result;
}

std::optional<QString> composeText(QWidget* parent,const QString& initial,bool singleLine) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Keyboard");
    dialog.setStyleSheet(R"(
        QToolButton { font-size: 21px; font-weight: 400; padding: 0;
            background: #32363e; color: #f9fafb; border: 1px solid #49505c; border-radius: 5px; }
        QToolButton[mark="true"] { background: #203d55; color: #bfe4ff; }
        QToolButton:hover, QToolButton:focus { background: #2254aa; border-color: #86bbff; }
        QToolButton:pressed { background: #173677; }
        QPlainTextEdit, QLabel#conversion { font-size: 21px; font-weight: 400; }
        QComboBox { font-size: 15px; min-height: 30px; }
        QLineEdit { font-size: 14px; min-height: 27px; }
        QPushButton { padding: 5px 12px; }
        QDialogButtonBox QPushButton { background: #353a44; color: white; }
        QDialogButtonBox QPushButton:hover { background: #495464; }
        QDialogButtonBox QPushButton#apply { background: #215bcc; }
    )");
    auto* root=new QVBoxLayout(&dialog);
    root->setSpacing(8);
    auto* language=new QComboBox;
    language->setObjectName("typingScript");
    for (const auto& l:layouts) language->addItem(l.name);
    language->setCurrentIndex(std::clamp(QSettings().value("typing/script",0).toInt(),0,2));
    root->addWidget(language);
    auto* text=new QPlainTextEdit(initial);
    text->setAccessibleName("Calendar text");
    text->setObjectName("typingText");
    text->setPlaceholderText("Type, paste or use the keys below");
    text->setTabChangesFocus(true);
    text->setFixedHeight(singleLine?58:84);
    text->moveCursor(QTextCursor::End);
    root->addWidget(text);
    auto* row=new QHBoxLayout;
    auto* roman=new QLineEdit;
    roman->setAccessibleName("Roman typing");
    roman->setObjectName("romanInput");
    auto* preview=new QLabel;
    preview->setObjectName("conversion");
    preview->setTextFormat(Qt::PlainText);
    preview->setAccessibleName("Roman typing preview");
    preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto* insert=new QPushButton("Insert");
    insert->setAutoDefault(false);
    row->addWidget(roman,3);row->addWidget(preview,3);row->addWidget(insert);
    root->addLayout(row);
    auto* tip=new QLabel;
    tip->setWordWrap(true);
    root->addWidget(tip);
    auto* grid=new QGridLayout;
    grid->setSpacing(4);
    root->addLayout(grid);
    auto updatePreview=[&]{
        auto value=phoneticInput(roman->text(),static_cast<KeyboardScript>(language->currentIndex()));
        preview->setText(value);
        preview->setToolTip(value);
        insert->setEnabled(!value.isEmpty());
    };
    auto flush=[&]{
        if (!roman->text().isEmpty()) {
            text->insertPlainText(preview->text());
            roman->clear();
        }
    };
    auto refresh=[&]{
        const auto& l=layouts[language->currentIndex()];
        QFont font(l.font);font.setPixelSize(21);
        text->setFont(font);preview->setFont(font);
        roman->setPlaceholderText("Roman typing · try "+l.example);
        tip->setText(language->currentIndex()==0?"Enter inserts the preview. Use the final letters for syllable endings.":
            "Enter inserts the preview. Try aa, ii, uu, kh, sh, T, D or M. Type a between consonants to separate them.");
        while (auto* item=grid->takeAt(0)) {delete item->widget();delete item;}
        int index=0;
        for (auto ch:l.keys) {
            if (ch==' ') {
                index=((index+15)/16)*16;
                continue;
            }
            const QString value(ch);
            auto* key=new QToolButton;
            key->setText(ch.isMark()?QString("◌")+value:value);
            key->setAccessibleName(value);
            key->setToolTip(value+"   U+"+QString::number(ch.unicode(),16).rightJustified(4,'0').toUpper());
            key->setProperty("mark",ch.isMark());
            key->setFont(font);
            key->setFixedSize(37,37);
            key->setFocusPolicy(Qt::TabFocus);
            grid->addWidget(key,index/16,index%16);
            ++index;
            QObject::connect(key,&QToolButton::clicked,&dialog,[&,value]{
                flush();text->insertPlainText(value);text->setFocus();
            });
        }
        updatePreview();
    };
    QObject::connect(language,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(roman,&QLineEdit::textChanged,&dialog,updatePreview);
    QObject::connect(roman,&QLineEdit::returnPressed,&dialog,flush);
    QObject::connect(insert,&QPushButton::clicked,&dialog,flush);
    // Keep edit controls together even when the platform reorders dialog buttons.
    auto* footer=new QHBoxLayout;
    root->addLayout(footer);
    auto* actions=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    auto* ok=actions->button(QDialogButtonBox::Ok);
    ok->setText("Apply");
    ok->setObjectName("apply");
    auto action=[&](QString label,auto fn){
        auto* b=new QPushButton(label);
        b->setObjectName("secondaryBtn");
        b->setAutoDefault(false);
        footer->addWidget(b);
        QObject::connect(b,&QPushButton::clicked,&dialog,fn);
    };
    action("Space",[&]{flush();text->insertPlainText(" ");text->setFocus();});
    action("Backspace",[&]{
        if (!roman->text().isEmpty()) roman->backspace();
        else {auto cursor=text->textCursor();cursor.deletePreviousChar();text->setTextCursor(cursor);}
    });
    action("Undo",[&]{text->undo();});
    action("Redo",[&]{text->redo();});
    for (auto* button:actions->buttons()) static_cast<QPushButton*>(button)->setAutoDefault(false);
    footer->addStretch();
    footer->addWidget(actions);
    QObject::connect(actions,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(actions,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    refresh();
    dialog.resize(686,522);
    text->setFocus();
    if (!dialog.exec()) return std::nullopt;
    flush();
    QSettings().setValue("typing/script",language->currentIndex());
    QString value=text->toPlainText();
    if (singleLine) value.replace('\n',' ');
    return value;
}

void enableKeyboard(QLineEdit* field) {
    auto* action=field->addAction(makeIcon("keyboard",field->palette().color(QPalette::Text),18),
                                  QLineEdit::TrailingPosition);
    action->setText("Keyboard");
    action->setToolTip("Type in Meitei Mayek, Bengali or Hindi");
    QObject::connect(action,&QAction::triggered,field,[field]{
        if (auto result=composeText(field,field->text(),true)) field->setText(*result);
    });
}
}
