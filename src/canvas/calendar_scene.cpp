#include "document/heading_fit.hpp"
#include "ui/vector_path.hpp"
#include "canvas/calendar_scene.hpp"

#include "core/rich_text.hpp"
#include "ui/typing.hpp"
#include <QInputMethodEvent>
#include "export/svg_exporter.hpp"
#include "typography/text_shaper.hpp"

#include <QApplication>
#include <QCursor>
#include <QGraphicsEllipseItem>
#include <QGraphicsItem>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsPixmapItem>
#include <QGraphicsRectItem>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QImage>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QAbstractTextDocumentLayout>
#include <QStyle>
#include <QStyleOptionGraphicsItem>
#include <QSvgRenderer>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <algorithm>
#include <cmath>

namespace omega::canvas {
namespace {

constexpr int kObjIdRole = 0x1001;
constexpr int kIsImageSlotRole = 0x1002;
constexpr int kIsTextRole = 0x1003;
constexpr int kSubPartRole = 0x1004;
constexpr int kSubPartRectRole = 0x1005;
constexpr int kSubPartPrioRole = 0x1006;
constexpr double kHandleSize = 9.0;

const color::Fogra39Lut* gActiveProofLut = nullptr;

struct ScopedProofGuard {
    const color::Fogra39Lut* prev;
    explicit ScopedProofGuard(const color::Fogra39Lut* lut) : prev(gActiveProofLut) { gActiveProofLut = lut; }
    ~ScopedProofGuard() { gActiveProofLut = prev; }
};

QColor proofIfActive(const QColor& c) {
    if (!gActiveProofLut || !gActiveProofLut->isLoaded() || !c.isValid()) return c;
    color::RgbColor pr = gActiveProofLut->softProofRgb({
        static_cast<uint8_t>(c.red()),
        static_cast<uint8_t>(c.green()),
        static_cast<uint8_t>(c.blue())
    });
    return QColor(pr.r, pr.g, pr.b, c.alpha());
}

QColor toQColor(const document::Color& c) {
    return proofIfActive(QColor(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(c))));
}

QColor hexOrDefault(const std::string& hex, const QColor& def) {
    if (hex.empty()) return proofIfActive(def);
    QColor c(QString::fromStdString(hex));
    return proofIfActive(c.isValid() ? c : def);
}

void tagSubPart(QGraphicsItem* item, const QString& partKey, const QRectF& localRect, int prio) {
    if (!item) return;
    item->setData(kSubPartRole, partKey);
    item->setData(kSubPartRectRole, localRect);
    item->setData(kSubPartPrioRole, prio);
}

QString subPartDisplayName(const QString& key) {
    if (key == "monthTitle")  return "Month Title";
    if (key == "subMonth")    return "Bilingual Month";
    if (key == "weekday")     return "Weekday Headers";
    if (key == "dateNum")     return "Date Numbers";
    if (key == "thaban")      return "Thaban Lunar";
    if (key == "holidayCell") return "Cell Holidays";
    if (key == "legendTitle") return "Legend Heading";
    if (key == "legendBody")  return "Legend Items";
    return key;
}

bool buildShapePath(QPainterPath& sp, double w, double h, const std::string& variant) {
    document::VectorAsset custom{};
    if (auto* a = document::resolveVector(variant,custom)) {
        sp = ui::assetPath(*a, QRectF(0,0,w,h));
        return true;
    }
    if (variant == "wave-bottom") {
        sp.moveTo(0, 0); sp.lineTo(w, 0); sp.lineTo(w, h * 0.90);
        sp.cubicTo(w * 0.68, h * 0.72, w * 0.32, h * 1.12, 0, h * 0.86);
        sp.closeSubpath();
        return true;
    }
    if (variant == "wave-top") {
        sp.moveTo(0, h * 0.22);
        sp.cubicTo(w * 0.32, -h * 0.14, w * 0.68, h * 0.38, w, h * 0.08);
        sp.lineTo(w, h); sp.lineTo(0, h);
        sp.closeSubpath();
        return true;
    }
    if (variant == "ribbon-left") {
        double sl = std::min(w * 0.20, h * 0.48);
        sp.moveTo(0, 0); sp.lineTo(w, 0); sp.lineTo(w - sl, h); sp.lineTo(0, h);
        sp.closeSubpath();
        return true;
    }
    if (variant == "ribbon-right") {
        double sl = std::min(w * 0.20, h * 0.48);
        sp.moveTo(sl, 0); sp.lineTo(w, 0); sp.lineTo(w, h); sp.lineTo(0, h);
        sp.closeSubpath();
        return true;
    }
    if (variant == "diagonal-tl") {
        sp.moveTo(0, 0); sp.lineTo(w, 0); sp.lineTo(w * 0.58, h); sp.lineTo(0, h);
        sp.closeSubpath();
        return true;
    }
    if (variant == "diagonal-br") {
        sp.moveTo(w * 0.42, 0); sp.lineTo(w, 0); sp.lineTo(w, h); sp.lineTo(0, h);
        sp.closeSubpath();
        return true;
    }
    return false;
}

bool buildClipPath(QPainterPath& cp, double w, double h, const std::string& clipShape) {
    if (clipShape == "circle") {
        cp.addEllipse(0, 0, w, h);
        return true;
    }
    if (clipShape == "rounded") {
        double r = std::min(w, h) * 0.08;
        cp.addRoundedRect(0, 0, w, h, r, r);
        return true;
    }
    if (clipShape == "slant-right") {
        cp.moveTo(0, 0); cp.lineTo(w, 0); cp.lineTo(w * 0.87, h); cp.lineTo(0, h);
        cp.closeSubpath();
        return true;
    }
    if (clipShape == "slant-left") {
        cp.moveTo(w * 0.13, 0); cp.lineTo(w, 0); cp.lineTo(w, h); cp.lineTo(0, h);
        cp.closeSubpath();
        return true;
    }
    if (clipShape == "chevron") {
        cp.moveTo(w * 0.07, 0); cp.lineTo(w, 0); cp.lineTo(w * 0.93, h); cp.lineTo(0, h);
        cp.closeSubpath();
        return true;
    }
    if (clipShape == "arch") {
        double r = std::min(w * 0.5, h * 0.42);
        cp.moveTo(0, h); cp.lineTo(0, r);
        cp.quadTo(0, 0, w * 0.5, 0);
        cp.quadTo(w, 0, w, r);
        cp.lineTo(w, h);
        cp.closeSubpath();
        return true;
    }
    return false;
}

class InlineEditableTextItem : public QGraphicsTextItem {
public:
    InlineEditableTextItem(const QString& objId, const QString& rawText, const QString& displayText,
                           QGraphicsItem* parent,
                           std::function<void(const QString&, const QString&)> onCommitted)
        : QGraphicsTextItem(displayText, parent), objId_(objId), rawText_(rawText),
          onCommitted_(std::move(onCommitted)) {
        setFlag(QGraphicsItem::ItemIsFocusable, false);
        setAcceptedMouseButtons(Qt::NoButton);
        setTextInteractionFlags(Qt::NoTextInteraction);
    }

    bool isEditing() const { return editing_; }

    void setRichSpans(std::vector<richtext::TextSpan> spans) { spans_ = std::move(spans); }

    void applySpansToDocument() const {
        if (spans_.empty()) return;
        int docLen = document()->characterCount() - 1;
        if (docLen <= 0) return;
        for (const auto& sp : spans_) {
            int s0 = std::clamp(sp.start, 0, docLen);
            int s1 = std::clamp(sp.start + sp.len, s0, docLen);
            if (s1 <= s0) continue;
            QTextCursor cur(document());
            cur.setPosition(s0);
            cur.setPosition(s1, QTextCursor::KeepAnchor);
            QTextCharFormat fmt;
            if (!sp.colorHex.empty()) {
                QColor c(QString::fromStdString(sp.colorHex));
                if (c.isValid()) fmt.setForeground(proofIfActive(c));
            }
            if (sp.sizePt > 0.5 || !sp.fontFamily.empty() || sp.superSub > 0 || sp.smallCaps >= 0) {
                QFont rf = font();
                if (!sp.fontFamily.empty()) rf.setFamily(QString::fromStdString(sp.fontFamily));
                if (sp.sizePt > 0.5) {
                    double px = std::max(5.0, sp.sizePt * (25.4 / 72.0) * CalendarScene::kPxPerMm);
                    rf.setPixelSize(static_cast<int>(std::lround(px)));
                }
                if (sp.superSub == 1 || sp.superSub == 2) {
                    rf.setPixelSize(std::max(4, static_cast<int>(std::lround(rf.pixelSize() * 0.68))));
                }
                if (sp.bold >= 0) rf.setBold(sp.bold != 0);
                if (sp.italic >= 0) rf.setItalic(sp.italic != 0);
                if (sp.underline >= 0) rf.setUnderline(sp.underline != 0);
                if (sp.smallCaps >= 0) rf.setCapitalization(sp.smallCaps ? QFont::SmallCaps : QFont::MixedCase);
                fmt.setFont(rf, QTextCharFormat::FontPropertiesSpecifiedOnly);
            } else {
                if (sp.bold >= 0) fmt.setFontWeight(sp.bold ? QFont::Bold : QFont::Normal);
                if (sp.italic >= 0) fmt.setFontItalic(sp.italic != 0);
                if (sp.underline >= 0) fmt.setFontUnderline(sp.underline != 0);
            }
            if (sp.superSub == 1) fmt.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
            else if (sp.superSub == 2) fmt.setVerticalAlignment(QTextCharFormat::AlignSubScript);
            else if (sp.superSub == 0) fmt.setVerticalAlignment(QTextCharFormat::AlignNormal);
            else if (sp.baselineShiftPt > 0.5) fmt.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
            else if (sp.baselineShiftPt < -0.5) fmt.setVerticalAlignment(QTextCharFormat::AlignSubScript);
            cur.mergeCharFormat(fmt);
        }
    }

    bool activeSelection(int& selStartOut, int& selLenOut, QString& liveTextOut) const {
        if (!editing_) return false;
        QTextCursor cur = textCursor();
        selStartOut = std::min(cur.selectionStart(), cur.selectionEnd());
        selLenOut = std::abs(cur.selectionEnd() - cur.selectionStart());
        liveTextOut = toPlainText();
        return true;
    }

    void startEditing(const QPointF* clickScenePos = nullptr, int selStart = -1, int selLen = -1) {
        if (property("dateProtected").toBool()) return;
        if (editing_) {
            if (selStart >= 0 && selLen > 0) {
                int maxPos = std::max(0, document()->characterCount() - 1);
                QTextCursor cur = textCursor();
                cur.setPosition(std::clamp(selStart, 0, maxPos));
                cur.setPosition(std::clamp(selStart + selLen, 0, maxPos), QTextCursor::KeepAnchor);
                setTextCursor(cur);
            }
            return;
        }
        finishWord();
        editing_ = true;
        setOpacity(1.0);
        originalText_ = rawText_;
        // Show raw (non-uppercased) text while editing
        if (toPlainText() != rawText_) {
            setPlainText(rawText_);
            applySpansToDocument();
        }
        setFlag(QGraphicsItem::ItemIsFocusable, true);
        setAcceptedMouseButtons(Qt::AllButtons);
        setTextInteractionFlags(Qt::TextEditorInteraction);
        setFocus(Qt::MouseFocusReason);
        QTextCursor cur = textCursor();
        if (selStart >= 0 && selLen >= 0) {
            int maxPos = std::max(0, document()->characterCount() - 1);
            cur.setPosition(std::clamp(selStart, 0, maxPos));
            if (selLen > 0) cur.setPosition(std::clamp(selStart + selLen, 0, maxPos), QTextCursor::KeepAnchor);
        } else if (clickScenePos) {
            QPointF lp = mapFromScene(*clickScenePos);
            int pos = document()->documentLayout()->hitTest(lp, Qt::FuzzyHit);
            if (pos >= 0) cur.setPosition(pos);
            else cur.movePosition(QTextCursor::End);
        } else {
            cur.select(QTextCursor::Document);
        }
        setTextCursor(cur);
    }

    void finishWord() { roman_.clear(); }

    QString commitEditing() {
        if (!editing_) return QString();
        editing_ = false;
        QString updated = toPlainText();
        setTextInteractionFlags(Qt::NoTextInteraction);
        setAcceptedMouseButtons(Qt::NoButton);
        setFlag(QGraphicsItem::ItemIsFocusable, false);
        if (updated != originalText_) {
            rawText_ = updated;
            if (onCommitted_) onCommitted_(objId_, updated);
            return updated;
        }
        return QString();
    }

protected:
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        startEditing();
        event->accept();
    }

    void focusOutEvent(QFocusEvent* event) override {
        QGraphicsTextItem::focusOutEvent(event);
        if (editing_) {
            commitEditing();
        }
    }

    void mousePressEvent(QGraphicsSceneMouseEvent* event) override {
        finishWord();
        QGraphicsTextItem::mousePressEvent(event);
    }

    void inputMethodEvent(QInputMethodEvent* event) override {
        finishWord();
        QGraphicsTextItem::inputMethodEvent(event);
    }

    void keyPressEvent(QKeyEvent* event) override {
        auto* canvas=qobject_cast<CalendarScene*>(scene());
        if (editing_ && canvas && event->key()==Qt::Key_Space && event->modifiers()==Qt::ControlModifier) {
            canvas->setTypingMode((canvas->typingMode()+1)%4);
            event->accept();
            return;
        }
        if (editing_ && canvas && canvas->typingMode() && typePhonetic(event,canvas->typingMode())) {
            event->accept();
            return;
        }
        if (event->key()!=Qt::Key_Shift) finishWord();
        if (editing_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            event->modifiers().testFlag(Qt::ControlModifier)) {
            event->accept();
            commitEditing();
            return;
        }
        if (editing_ && event->key() == Qt::Key_Escape) {
            setPlainText(originalText_);
            applySpansToDocument();
            editing_ = false;
            setTextInteractionFlags(Qt::NoTextInteraction);
            setAcceptedMouseButtons(Qt::NoButton);
            setFlag(QGraphicsItem::ItemIsFocusable, false);
            clearFocus();
            event->accept();
            return;
        }
        QGraphicsTextItem::keyPressEvent(event);
    }

private:
    // Recompose only the active Roman word so kh, vowel signs and final
    // consonants can change as the user types. Never reprocess pasted text.
    QString roman_;
    int wordStart_=0;
    int wordEnd_=0;
    bool typePhonetic(QKeyEvent* event,int mode) {
        if (event->modifiers() & (Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier)) return false;
        auto cur=textCursor();
        if (cur.hasSelection() || cur.position()!=wordEnd_ || roman_.size()>=128) finishWord();
        const auto input=event->text();
        const bool erase=event->key()==Qt::Key_Backspace && !roman_.isEmpty();
        if (!erase && (input.size()!=1 || input.front().unicode()>127 || !input.front().isLetterOrNumber()))
            return false;
        const bool continuing=!roman_.isEmpty();
        if (continuing) cur.setPosition(wordStart_,QTextCursor::KeepAnchor);
        else wordStart_=cur.selectionStart();
        if (erase) roman_.chop(1);
        else roman_+=input;
        if (continuing) cur.joinPreviousEditBlock();
        else cur.beginEditBlock();
        if (roman_.isEmpty()) cur.removeSelectedText();
        else cur.insertText(ui::phoneticInput(roman_,static_cast<ui::KeyboardScript>(mode-1)));
        cur.endEditBlock();
        wordEnd_=cur.position();
        setTextCursor(cur);
        return true;
    }

    QString objId_;
    QString rawText_;
    QString originalText_;
    bool editing_ = false;
    std::vector<richtext::TextSpan> spans_;
    std::function<void(const QString&, const QString&)> onCommitted_;
};

class MovableDocItem : public QGraphicsRectItem {
public:
    MovableDocItem(const QString& id, bool locked, double snapPx,
                   std::function<QPointF(const QString&, const QRectF&, bool)> onSnapMove = nullptr,
                   std::function<void(const QString&)> onDoubleClick = nullptr,
                   std::function<void(const QString&, bool)> onHover = nullptr)
        : objId_(id), snapPx_(snapPx),
          onSnapMove_(std::move(onSnapMove)),
          onDoubleClick_(std::move(onDoubleClick)),
          onHover_(std::move(onHover)) {
        setData(kObjIdRole, id);
        setFlag(QGraphicsItem::ItemIsSelectable, !locked);
        setFlag(QGraphicsItem::ItemIsMovable, !locked);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, !locked);
        setAcceptHoverEvents(true);
        setPen(Qt::NoPen);
        setBrush(Qt::NoBrush);
    }

    void setDragOrigin(const QPointF& origin) { dragOrigin_ = origin; hasDragOrigin_ = true; }
    void clearDragOrigin() { hasDragOrigin_ = false; }
    void setSuppressSnap(bool v) { suppressSnap_ = v; }
    void setHollowBorderHit(bool v) { hollowBorderHit_ = v; }

    QPainterPath shape() const override {
        QRectF r = rect();
        if (hollowBorderHit_ && r.width() > 36.0 && r.height() > 36.0) {
            QPainterPath outer;
            outer.addRect(r.adjusted(-3.0, -3.0, 3.0, 3.0));
            QPainterPath inner;
            inner.addRect(r.adjusted(10.0, 10.0, -10.0, -10.0));
            return outer.subtracted(inner);
        }
        QPainterPath p;
        p.addRect(r);
        return p;
    }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override {
        QStyleOptionGraphicsItem opt(*option);
        opt.state &= ~QStyle::State_Selected;
        QGraphicsRectItem::paint(painter, &opt, widget);
        if (isSelected() && scene() && scene()->selectedItems().size() > 1) {
            painter->save();
            QPen mp(QColor(96, 165, 250, 185), 1.0);
            mp.setCosmetic(true);
            painter->setPen(mp);
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(rect());
            painter->restore();
        }
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override {
        if (change == ItemPositionChange && scene() && !suppressSnap_) {
            QPointF p = value.toPointF();
            auto mods = QApplication::keyboardModifiers();
            bool disableSnap = (mods & Qt::AltModifier) != 0;
            bool lockAxis = (mods & Qt::ShiftModifier) != 0;
            if (lockAxis && hasDragOrigin_) {
                double dx = std::abs(p.x() - dragOrigin_.x());
                double dy = std::abs(p.y() - dragOrigin_.y());
                if (dx >= dy) p.setY(dragOrigin_.y());
                else p.setX(dragOrigin_.x());
            }
            bool multiSel = scene()->selectedItems().size() > 1;
            if (!multiSel && onSnapMove_ && isSelected() && QApplication::mouseButtons() == Qt::LeftButton) {
                QRectF cand(p, rect().size());
                return onSnapMove_(objId_, cand, disableSnap);
            }
            if (multiSel && lockAxis && hasDragOrigin_) {
                return p;
            }
            if (!multiSel && snapPx_ > 0.5 && !disableSnap) {
                p.setX(std::round(p.x() / snapPx_) * snapPx_);
                p.setY(std::round(p.y() / snapPx_) * snapPx_);
                return p;
            }
            return p;
        }
        return QGraphicsRectItem::itemChange(change, value);
    }

    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override {
        if (onHover_) onHover_(objId_, true);
        QGraphicsRectItem::hoverEnterEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override {
        if (onHover_) onHover_(objId_, false);
        QGraphicsRectItem::hoverLeaveEvent(event);
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        if (onDoubleClick_) {
            onDoubleClick_(objId_);
            event->accept();
            return;
        }
        QGraphicsRectItem::mouseDoubleClickEvent(event);
    }

private:
    QString objId_;
    double snapPx_;
    QPointF dragOrigin_;
    bool hasDragOrigin_ = false;
    bool suppressSnap_ = false;
    bool hollowBorderHit_ = false;
    std::function<QPointF(const QString&, const QRectF&, bool)> onSnapMove_;
    std::function<void(const QString&)> onDoubleClick_;
    std::function<void(const QString&, bool)> onHover_;
};

} // namespace

CalendarScene::CalendarScene(QObject* parent) : QGraphicsScene(parent) {
    setBackgroundBrush(QColor("#23262e"));
    connect(this, &QGraphicsScene::selectionChanged, this, [this]() {
        if (rebuilding_ || marqueeSelecting_) return;
        auto sel = selectedItems();
        selectedObjectIds_.clear();
        for (auto* it : sel) {
            QString oid = it->data(kObjIdRole).toString();
            if (!oid.isEmpty() && !selectedObjectIds_.contains(oid)) {
                selectedObjectIds_.push_back(oid);
            }
        }
        // Auto-expand user-created groupId on plain click (Alt/Ctrl allows direct member selection)
        auto mods = QApplication::keyboardModifiers();
        bool bypassGroup = (mods & (Qt::AltModifier | Qt::ControlModifier)) != 0;
        if (!bypassGroup && !selectedObjectIds_.isEmpty()) {
            QStringList expanded = selectedObjectIds_;
            bool added = false;
            for (const auto& oid : selectedObjectIds_) {
                QString gid = objectGroups_.value(oid);
                if (gid.isEmpty()) continue;
                for (auto git = objectGroups_.cbegin(); git != objectGroups_.cend(); ++git) {
                    if (git.value() == gid && !expanded.contains(git.key())) {
                        if (auto* mItem = findItemById(git.key())) {
                            if (mItem->flags() & QGraphicsItem::ItemIsSelectable) {
                                expanded.push_back(git.key());
                                added = true;
                            }
                        }
                    }
                }
            }
            if (added) {
                rebuilding_ = true;
                for (const auto& eid : expanded) {
                    if (auto* mItem = findItemById(eid)) {
                        if (mItem->flags() & QGraphicsItem::ItemIsSelectable) {
                            mItem->setSelected(true);
                        }
                    }
                }
                selectedObjectIds_ = expanded;
                rebuilding_ = false;
            }
        }
        selectedObjectId_ = selectedObjectIds_.isEmpty() ? QString() : selectedObjectIds_.first();
        updateSelectionOverlay();
        emit objectSelected(selectedObjectId_);
    });
}

CalendarScene::~CalendarScene() {
    rebuilding_ = true;
    disconnect(this, &QGraphicsScene::selectionChanged, this, nullptr);
    blockSignals(true);
}

namespace {

struct SceneGridStyle {
    bool isMini = false;
    bool monthBadge = false;
    QString weekdayBg;
    QString sunHeaderBg;

    // Individual typography overrides
    QString monthFont;
    double monthSizePt = 0.0;
    bool monthBold = true;
    bool monthItalic = false;
    QColor monthColor = Qt::white;
    std::string monthAlign;
    double monthOffsetXMm = 0.0, monthOffsetYMm = 0.0, monthRotDeg = 0.0;

    QString subMonthFont;
    double subMonthSizePt = 0.0;
    bool subMonthItalic = false;
    QColor subMonthColor = QColor(255, 255, 255, 235);
    std::string subMonthAlign;
    double subMonthOffsetXMm = 0.0, subMonthOffsetYMm = 0.0, subMonthRotDeg = 0.0;

    QString weekdayFont;
    double weekdaySizePt = 0.0;
    bool weekdayBold = true;
    bool weekdayItalic = false;
    QColor weekdayColor = QColor("#1e293b");
    QColor sunColor = QColor("#c00000");
    std::string weekdayAlign;
    double weekdayOffsetXMm = 0.0, weekdayOffsetYMm = 0.0, weekdayRotDeg = 0.0;

    QString dateFont;
    double dateSizePt = 0.0;
    bool dateBold = true;
    bool dateItalic = false;
    QColor dateColor = QColor("#0f172a");
    QColor dateSunColor = QColor("#b91c1c");
    std::string dateAlign;
    double dateOffsetXMm = 0.0, dateOffsetYMm = 0.0, dateRotDeg = 0.0;

    QString thabanFont;
    double thabanSizePt = 0.0;
    QColor thabanColor = QColor("#475569");
    std::string thabanAlign;
    double thabanOffsetXMm = 0.0, thabanOffsetYMm = 0.0, thabanRotDeg = 0.0;

    QString holidayFont;
    double holidaySizePt = 0.0;
    bool holidayBold = true;
    QColor holidayColor = QColor("#c00000");
    std::string holidayAlign;
    double holidayOffsetXMm = 0.0, holidayOffsetYMm = 0.0, holidayRotDeg = 0.0;
};

double ptToScenePx(double pt, double autoPx) {
    if (pt > 0.5) return std::max(5.0, pt * (25.4 / 72.0) * CalendarScene::kPxPerMm);
    return autoPx;
}

int sceneMetaInt(const document::DocObject& obj, const std::string& key, int fallback) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return fallback;
    try { return std::stoi(it->second); } catch (...) { return fallback; }
}

double sceneMetaDouble(const document::DocObject& obj, const std::string& key, double fallback) {
    auto it = obj.metadata.find(key);
    if (it == obj.metadata.end() || it->second.empty()) return fallback;
    try { return std::stod(it->second); } catch (...) { return fallback; }
}

std::string sceneMetaStr(const document::DocObject& obj, const std::string& key, const std::string& fallback = "") {
    auto it = obj.metadata.find(key);
    return (it != obj.metadata.end() && !it->second.empty()) ? it->second : fallback;
}

void drawSingleMonthGrid(
    QGraphicsItem* wrap,
    double ox, double oy, double ow, double oh,
    const calendar::MonthGrid& month,
    const QColor& accent,
    const CanvasRenderOptions& opts,
    const SceneGridStyle& style
) {
    double headerH = style.isMini ? std::max(10.0, oh * 0.145) : std::max(18.0, oh * 0.14);
    double dowH = style.isMini
                      ? std::max(opts.bilingualWeekdays ? 10.5 : 8.0, oh * (opts.bilingualWeekdays ? 0.12 : 0.09))
                      : std::max(opts.bilingualWeekdays ? 20.0 : 14.0, oh * (opts.bilingualWeekdays ? 0.12 : 0.09));
    double bodyY = oy + headerH + dowH;
    double bodyH = std::max(1.0, oh - headerH - dowH);
    double weekColW = (opts.showIsoWeeks && !style.isMini) ? ow * 0.08 : 0.0;
    double cellW = (ow - weekColW) / 7.0;
    double cellH = bodyH / static_cast<double>(std::max(1, month.rows));

    QRectF hdrRect(ox, oy, ow, headerH);
    QRectF dowRect(ox, oy + headerH, ow, dowH);
    QRectF bodyRect(ox, bodyY, ow, bodyH);

    auto* hdr = new QGraphicsRectItem(ox, oy, ow, headerH, wrap);
    hdr->setBrush(accent);
    hdr->setPen(Qt::NoPen);
    tagSubPart(hdr, "monthTitle", hdrRect, 1);

    double badgeW = style.monthBadge ? std::max(headerH * 1.15, std::min(ow * 0.16, 40.0)) : 0.0;
    if (style.monthBadge) {
        auto* bRect = new QGraphicsRectItem(ox, oy, badgeW, headerH, wrap);
        bRect->setBrush(QColor(0, 0, 0, 56));
        bRect->setPen(Qt::NoPen);
        tagSubPart(bRect, "monthTitle", hdrRect, 1);
        auto* bLbl = new QGraphicsSimpleTextItem(QString("%1").arg(month.month, 2, 10, QChar('0')), wrap);
        double bPx = ptToScenePx(style.monthSizePt, std::max(6.5, headerH * 0.54));
        QFont bf = typography::TextShaper::makeBilingualFont(
            style.monthFont.isEmpty() ? QStringLiteral("Noto Sans") : style.monthFont, bPx, style.monthBold, style.monthItalic);
        bLbl->setFont(bf);
        bLbl->setBrush(style.monthColor);
        bLbl->setPos(ox + (badgeW - bLbl->boundingRect().width()) * 0.5,
                     oy + (headerH - bLbl->boundingRect().height()) * 0.5);
        tagSubPart(bLbl, "monthTitle", hdrRect, 3);
    }

    static constexpr const char* kMNames[12] = {
        "January","February","March","April","May","June",
        "July","August","September","October","November","December"
    };
    static constexpr const char* kMNamesBeng[12] = {
        "জানুয়ারী","ফেব্রুয়ারী","মার্চ","এপ্রিল","মে","জুন",
        "জুলাই","আগস্ট","সেপ্টেম্বর","অক্টোবর","নভেম্বর","ডিসেম্বর"
    };
    static constexpr const char* kMNamesMtei[12] = {
        "ꯖꯥꯅꯨꯋꯥꯔꯤ","ꯐꯦꯕ꯭ꯔꯨꯋꯥꯔꯤ","ꯃꯥꯔ꯭ꯆ","ꯑꯦꯄ꯭ꯔꯤꯜ","ꯃꯦ","ꯖꯨꯟ",
        "ꯖꯨꯂꯥꯏ","ꯑꯣꯒꯁ꯭ꯠ","ꯁꯦꯞꯇꯦꯝꯕꯔ","ꯑꯣꯛꯇꯣꯕꯔ","ꯅꯚꯦꯝꯕꯔ","ꯗꯤꯁꯦꯝꯕꯔ"
    };
    std::string mKey = "month." + std::to_string(month.month);
    std::string mTxt = opts.primaryDict.lookup(
        mKey, (month.month >= 1 && month.month <= 12) ? kMNames[month.month - 1] : "Month");
    std::string yTxt = localization::formatInt(month.year, opts.numeralScript);
    bool useMtei = (opts.secondaryWeekdayLocale == localization::LocaleId::MniMtei);

    QString hdrMain = style.isMini ? QString::fromStdString(mTxt)
                                   : QString::fromStdString(mTxt + " " + yTxt);
    double mPx = ptToScenePx(style.monthSizePt, std::max(style.isMini ? 7.0 : 11.0, headerH * 0.56));
    QFont mf = typography::TextShaper::makeBilingualFont(
        style.monthFont.isEmpty() ? QStringLiteral("Noto Sans") : style.monthFont,
        mPx, style.monthBold, style.monthItalic);
    auto applySubRot = [](QGraphicsItem* it, double rotDeg) {
        if (std::abs(rotDeg) > 0.05) {
            QRectF br = it->boundingRect();
            it->setTransformOriginPoint(br.width() * 0.5, br.height() * 0.5);
            it->setRotation(rotDeg);
        }
    };
    auto alignXInBox = [](double boxX, double boxW, double itemW, double pad,
                          const std::string& align, const std::string& defAlign) -> double {
        const std::string& a = align.empty() ? defAlign : align;
        if (a == "center") return boxX + (boxW - itemW) * 0.5;
        if (a == "right") return boxX + boxW - itemW - pad;
        return boxX + pad;
    };

    auto* mLbl = new QGraphicsSimpleTextItem(hdrMain, wrap);
    mLbl->setFont(mf);
    mLbl->setBrush(style.monthColor);
    double mPad = style.isMini ? 4.0 : 8.0;
    double mX = alignXInBox(ox + badgeW, ow - badgeW, mLbl->boundingRect().width(), mPad, style.monthAlign, "left") +
                style.monthOffsetXMm * CalendarScene::kPxPerMm;
    double mY = oy + (headerH - mLbl->boundingRect().height()) * 0.5 +
                style.monthOffsetYMm * CalendarScene::kPxPerMm;
    mLbl->setPos(mX, mY);
    applySubRot(mLbl, style.monthRotDeg);
    QRectF mTagRect(mX - 3.0, std::min(oy + style.monthOffsetYMm * CalendarScene::kPxPerMm, mY - 1.0),
                    mLbl->boundingRect().width() + 6.0,
                    std::max(headerH, mLbl->boundingRect().height() + 2.0));
    tagSubPart(mLbl, "monthTitle", mTagRect, 3);

    if (opts.bilingualWeekdays && month.month >= 1 && month.month <= 12 && !style.isMini) {
        QStringList lunarMonths;
        if (opts.showThaban) {
            for (const auto& cell : month.cells) {
                if (cell.isContext || cell.thaban.empty()) continue;
                const auto& te = cell.thaban[0];
                QString lm = QString::fromStdString(
                    useMtei ? (!te.lunarMonthMtei.empty() ? te.lunarMonthMtei : te.lunarMonthBeng)
                            : (!te.lunarMonthBeng.empty() ? te.lunarMonthBeng : te.lunarMonthMtei));
                if (!lm.isEmpty() && !lunarMonths.contains(lm)) lunarMonths.push_back(lm);
            }
        }
        QString secMonth = QString::fromUtf8(useMtei ? kMNamesMtei[month.month - 1]
                                                     : kMNamesBeng[month.month - 1]);
        if (!lunarMonths.isEmpty()) secMonth += "  •  " + lunarMonths.join(" / ");
        double smAuto = std::max(8.0, headerH * 0.34);
        double smPx = ptToScenePx(style.subMonthSizePt, smAuto);
        QFont sfBase = typography::TextShaper::makeBilingualFont(
            style.subMonthFont.isEmpty()
                ? (QStringLiteral("Noto Sans ") + (useMtei ? "Meetei Mayek" : "Bengali"))
                : style.subMonthFont,
            smPx, false, style.subMonthItalic);
        double maxRightW = std::max(30.0, ow - badgeW - mLbl->boundingRect().width() - 26.0);
        QFont sf = (style.subMonthSizePt > 0.5)
                       ? sfBase
                       : typography::TextShaper::fitFontToWidth(secMonth, sfBase, maxRightW, 7.0);
        auto* secLbl = new QGraphicsSimpleTextItem(secMonth, wrap);
        secLbl->setFont(sf);
        secLbl->setBrush(style.subMonthColor);
        double sX = alignXInBox(ox + badgeW, ow - badgeW, secLbl->boundingRect().width(), 10.0, style.subMonthAlign, "right") +
                    style.subMonthOffsetXMm * CalendarScene::kPxPerMm;
        double sY = oy + (headerH - secLbl->boundingRect().height()) * 0.5 +
                    style.subMonthOffsetYMm * CalendarScene::kPxPerMm;
        secLbl->setPos(sX, sY);
        applySubRot(secLbl, style.subMonthRotDeg);
        tagSubPart(secLbl, "subMonth",
                   QRectF(sX - 3.0, sY - 2.0,
                          secLbl->boundingRect().width() + 6.0,
                          secLbl->boundingRect().height() + 4.0),
                   4);
    }

    QColor wdBg = style.weekdayBg.isEmpty() ? QColor("#f1f5f9") : QColor(style.weekdayBg);
    if (!wdBg.isValid()) wdBg = QColor("#f1f5f9");
    auto* dBar = new QGraphicsRectItem(ox, oy + headerH, ow, dowH, wrap);
    dBar->setBrush(wdBg);
    dBar->setPen(Qt::NoPen);
    tagSubPart(dBar, "weekday", dowRect, 1);

    bool hasSunBg = !style.sunHeaderBg.isEmpty();
    QColor sunBg = hasSunBg ? QColor(style.sunHeaderBg) : QColor();
    if (hasSunBg && !sunBg.isValid()) hasSunBg = false;

    static constexpr const char* kWNames[7] = {"SUN","MON","TUE","WED","THU","FRI","SAT"};
    static constexpr const char* kBengDow[7] = {
        "নোংমাইজিং", "নিংথৌকাবা", "লৈপাকপোকপা", "য়ুমশকৈশা", "শগোলশেল", "ইরাই", "থাংজ"
    };
    static constexpr const char* kMteiDow[7] = {
        "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "ꯅꯤꯡꯊꯧꯀꯥꯕ", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "ꯌꯨꯝꯁꯀꯩꯁ", "ꯁꯒꯣꯜꯁꯦꯜ", "ꯏꯔꯥꯏ", "ꯊꯥꯡꯖ"
    };
    int startDow = static_cast<int>(month.firstWeekday);
    double wAuto = std::max(style.isMini ? 4.8 : 7.0, dowH * (opts.bilingualWeekdays ? 0.36 : 0.48));
    double wPx = ptToScenePx(style.weekdaySizePt, wAuto);
    QString wdFam = style.weekdayFont.isEmpty() ? QStringLiteral("Noto Sans") : style.weekdayFont;
    for (int c = 0; c < 7; ++c) {
        int wd = (startDow + c) % 7;
        bool isSun = (wd == 0);
        if (isSun && hasSunBg) {
            auto* sr = new QGraphicsRectItem(ox + weekColW + c * cellW, oy + headerH, cellW, dowH, wrap);
            sr->setBrush(sunBg);
            sr->setPen(Qt::NoPen);
            tagSubPart(sr, "weekday", dowRect, 1);
        }
        std::string wk = "weekday." + std::to_string(wd) + ".short";
        QString wText = QString::fromStdString(opts.primaryDict.lookup(wk, kWNames[wd]));
        QFont wf = typography::TextShaper::makeBilingualFont(wdFam, wPx, style.weekdayBold, style.weekdayItalic);
        auto* wt = new QGraphicsSimpleTextItem(wText, wrap);
        wt->setFont(wf);
        wt->setBrush((isSun && hasSunBg) ? Qt::white : (isSun ? style.sunColor : style.weekdayColor));
        if (opts.bilingualWeekdays && !style.isMini) {
            wt->setPos(alignXInBox(ox + weekColW + c * cellW, cellW, wt->boundingRect().width(), 2.0, style.weekdayAlign, "center") +
                           style.weekdayOffsetXMm * CalendarScene::kPxPerMm,
                       oy + headerH + (dowH * 0.48 - wt->boundingRect().height()) * 0.5 +
                           style.weekdayOffsetYMm * CalendarScene::kPxPerMm);
            applySubRot(wt, style.weekdayRotDeg);
            QString sText = QString::fromUtf8(useMtei ? kMteiDow[wd] : kBengDow[wd]);
            double sAuto = std::max(6.0, std::min(dowH * 0.30, cellW * 0.16));
            double sPx = (style.weekdaySizePt > 0.5) ? std::max(5.0, wPx * 0.78) : sAuto;
            QFont sfBase = typography::TextShaper::makeBilingualFont(
                style.weekdayFont.isEmpty()
                    ? (useMtei ? "Noto Sans Meetei Mayek" : "Noto Sans Bengali")
                    : style.weekdayFont,
                sPx, false, style.weekdayItalic);
            QFont sf = (style.weekdaySizePt > 0.5)
                           ? sfBase
                           : typography::TextShaper::fitFontToWidth(sText, sfBase, std::max(10.0, cellW - 4.0), 5.5);
            auto* st = new QGraphicsSimpleTextItem(sText, wrap);
            st->setFont(sf);
            st->setBrush((isSun && hasSunBg) ? Qt::white : (isSun ? style.sunColor : style.weekdayColor));
            st->setPos(alignXInBox(ox + weekColW + c * cellW, cellW, st->boundingRect().width(), 2.0, style.weekdayAlign, "center") +
                           style.weekdayOffsetXMm * CalendarScene::kPxPerMm,
                       oy + headerH + dowH * 0.48 + (dowH * 0.50 - st->boundingRect().height()) * 0.5 +
                           style.weekdayOffsetYMm * CalendarScene::kPxPerMm);
            applySubRot(st, style.weekdayRotDeg);
            tagSubPart(st, "weekday", dowRect, 3);
        } else {
            wt->setPos(alignXInBox(ox + weekColW + c * cellW, cellW, wt->boundingRect().width(), 2.0, style.weekdayAlign, "center") +
                           style.weekdayOffsetXMm * CalendarScene::kPxPerMm,
                       oy + headerH + (dowH - wt->boundingRect().height()) * 0.5 +
                           style.weekdayOffsetYMm * CalendarScene::kPxPerMm);
            applySubRot(wt, style.weekdayRotDeg);
        }
        tagSubPart(wt, "weekday", dowRect, 3);
    }

    QPen cellPen(QColor("#cbd5e1"), style.isMini ? 0.4 : 0.6);
    double dAuto = std::max(style.isMini ? 5.0 : 8.0,
                            std::min(cellH * (style.isMini ? 0.52 : 0.42),
                                     cellW * (style.isMini ? 0.40 : 0.34)));
    double dPx = ptToScenePx(style.dateSizePt, dAuto);
    QString dFam = style.dateFont.isEmpty() ? QStringLiteral("Noto Sans") : style.dateFont;

    for (const auto& cell : month.cells) {
        double cx = ox + weekColW + cell.col * cellW;
        double cy = bodyY + cell.row * cellH;
        int wd = calendar::weekdaySundayZero(cell.date);
        bool isSun = (wd == 0);
        bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

        auto* cr = new QGraphicsRectItem(cx, cy, cellW, cellH, wrap);
        cr->setPen(cellPen);
        if (cell.isContext) {
            cr->setBrush(opts.showAdjacentDates ? QColor("#f8fafc") : Qt::white);
        } else if (hasHol) {
            cr->setBrush(QColor("#fef2f2"));
        } else if (isSun) {
            cr->setBrush(QColor("#fff7ed"));
        } else {
            cr->setBrush(Qt::white);
        }
        tagSubPart(cr, "dateNum", bodyRect, 1);

        if (cell.isContext && !opts.showAdjacentDates) {
            continue;
        }

        std::string numStr = localization::formatInt(cell.date.day, opts.numeralScript);
        auto* nt = new QGraphicsSimpleTextItem(QString::fromStdString(numStr), wrap);
        QFont nf = typography::TextShaper::makeBilingualFont(
            dFam, dPx, style.dateBold && !cell.isContext, style.dateItalic);
        nt->setFont(nf);
        nt->setBrush(cell.isContext ? QColor("#94a3b8")
                                    : ((isSun || hasHol) ? style.dateSunColor : style.dateColor));
        if (style.isMini) {
            nt->setPos(alignXInBox(cx, cellW, nt->boundingRect().width(), 2.0, style.dateAlign, "center") +
                           style.dateOffsetXMm * CalendarScene::kPxPerMm,
                       cy + (cellH - nt->boundingRect().height()) * 0.5 +
                           style.dateOffsetYMm * CalendarScene::kPxPerMm);
        } else {
            nt->setPos(alignXInBox(cx, cellW, nt->boundingRect().width(), 3.0, style.dateAlign, "left") +
                           style.dateOffsetXMm * CalendarScene::kPxPerMm,
                       cy + 1.0 + style.dateOffsetYMm * CalendarScene::kPxPerMm);
        }
        applySubRot(nt, style.dateRotDeg);
        tagSubPart(nt, "dateNum", bodyRect, 3);

        if (opts.showThaban && !cell.thaban.empty() && !cell.isContext) {
            const auto& te = cell.thaban[0];
            if (!style.isMini) {
                std::string tl;
                if (opts.thabanScript == localization::LocaleId::MniMtei && !te.displayMtei.empty()) tl = te.displayMtei;
                else if (opts.thabanScript == localization::LocaleId::MniBeng && !te.displayBeng.empty()) tl = te.displayBeng;
                else tl = !te.rawLabel.empty() ? te.rawLabel : (!te.displayMtei.empty() ? te.displayMtei : te.displayBeng);

                auto* tt = new QGraphicsSimpleTextItem(QString::fromStdString(tl), wrap);
                QString thFam = style.thabanFont;
                if (thFam.isEmpty()) {
                    if (opts.thabanScript == localization::LocaleId::MniBeng) thFam = "Noto Sans Bengali";
                    else if (opts.thabanScript == localization::LocaleId::En) thFam = "Noto Sans";
                    else thFam = "Noto Sans Meetei Mayek";
                }
                double thPx = ptToScenePx(style.thabanSizePt, std::max(6.0, cellH * 0.145));
                QFont tf = typography::TextShaper::makeBilingualFont(thFam, thPx, false, false);
                tt->setFont(tf);
                tt->setBrush(style.thabanColor);
                double yOff = hasHol ? (cellH - tt->boundingRect().height() - 10) : (cellH - tt->boundingRect().height() - 1);
                double tx = alignXInBox(cx, cellW, tt->boundingRect().width(), 2.0, style.thabanAlign, "right") +
                            style.thabanOffsetXMm * CalendarScene::kPxPerMm;
                double ty = cy + yOff + style.thabanOffsetYMm * CalendarScene::kPxPerMm;
                tt->setPos(tx, ty);
                applySubRot(tt, style.thabanRotDeg);
                tagSubPart(tt, "thaban",
                           QRectF(tx - 2.0, ty - 1.0,
                                  tt->boundingRect().width() + 4.0,
                                  tt->boundingRect().height() + 2.0),
                           4);
            }
            if (!te.phase.empty()) {
                bool isFull = te.phase.find("Purnima") != std::string::npos || te.phase.find("Full") != std::string::npos;
                bool isNew = te.phase.find("Thashi") != std::string::npos || te.phase.find("New") != std::string::npos;
                bool isEkadashi = te.phase.find("Ekadashi") != std::string::npos;
                double dSize = style.isMini ? std::min(4.2, cellH * 0.22) : 6.5;
                if (isFull || isNew) {
                    auto* md = new QGraphicsEllipseItem(cx + cellW - dSize - 2.0, cy + 2.0, dSize, dSize, wrap);
                    md->setBrush(isNew ? QColor("#0f172a") : QColor("#ffffff"));
                    md->setPen(QPen(QColor("#0f172a"), style.isMini ? 0.5 : 0.9));
                } else if (isEkadashi) {
                    QPainterPath cp;
                    double ex = cx + cellW - (style.isMini ? 4.2 : 7.0);
                    double ey = cy + (style.isMini ? 4.2 : 7.5);
                    double ew = style.isMini ? 2.4 : 4.0;
                    cp.moveTo(ex - ew, ey);
                    cp.quadTo(ex, ey - ew * 1.1, ex + ew, ey);
                    cp.quadTo(ex, ey - ew * 0.35, ex - ew, ey);
                    cp.closeSubpath();
                    auto* ek = new QGraphicsPathItem(cp, wrap);
                    ek->setBrush(QColor("#0f766e"));
                    ek->setPen(Qt::NoPen);
                }
            }
        }
        if (hasHol && !style.isMini) {
            std::string hName = !cell.holidays[0].nameEn.empty()
                                    ? cell.holidays[0].nameEn
                                    : cell.holidays[0].nameHi;
            auto* ht = new QGraphicsSimpleTextItem(QString::fromStdString(hName).left(18), wrap);
            double hPx = ptToScenePx(style.holidaySizePt, std::max(6.0, cellH * 0.14));
            QFont hf = typography::TextShaper::makeBilingualFont(
                style.holidayFont.isEmpty() ? QStringLiteral("Noto Sans") : style.holidayFont,
                hPx, style.holidayBold, false);
            ht->setFont(hf);
            QColor hCol = style.holidayColor;
            if (!cell.holidays[0].color.empty() && style.holidaySizePt <= 0.5 && style.holidayColor == QColor("#c00000")) {
                QColor custom(QString::fromStdString(cell.holidays[0].color));
                if (custom.isValid()) hCol = custom;
            }
            ht->setBrush(hCol);
            double hx = alignXInBox(cx, cellW, ht->boundingRect().width(), 2.0, style.holidayAlign, "left") +
                        style.holidayOffsetXMm * CalendarScene::kPxPerMm;
            double hy = cy + cellH - ht->boundingRect().height() - 1 +
                        style.holidayOffsetYMm * CalendarScene::kPxPerMm;
            ht->setPos(hx, hy);
            applySubRot(ht, style.holidayRotDeg);
            tagSubPart(ht, "holidayCell",
                       QRectF(hx - 2.0, hy - 1.0,
                              ht->boundingRect().width() + 4.0,
                              ht->boundingRect().height() + 2.0),
                       4);
        }
    }
}

} // namespace

void CalendarScene::renderPage(
    const document::Document& doc,
    size_t pageIndex,
    const calendar::MonthGrid* month,
    const CanvasRenderOptions& opts,
    const calendar::CalendarModel* fullCalendar
) {
    rebuilding_ = true;
    clear();
    itemById_.clear();
    rubberBand_ = nullptr;
    draggingCreate_ = false;
    marqueeBox_ = nullptr;
    marqueeSelecting_ = false;
    marqueeBaseIds_.clear();
    selBox_ = nullptr;
    hoverBox_ = nullptr;
    hoveredObjectId_.clear();
    subPartBox_ = nullptr;
    subPartBadgeBg_ = nullptr;
    subPartBadgeTxt_ = nullptr;
    dropTargetBox_ = nullptr;
    dropTargetLbl_ = nullptr;
    dropTargetId_.clear();
    rotStem_ = nullptr;
    rotHandle_ = nullptr;
    cropBox_ = nullptr;
    cropThirdsLines_.clear();
    ScopedProofGuard proofGuard((opts.softProofCmyk && opts.fograLut && opts.fograLut->isLoaded()) ? opts.fograLut : nullptr);
    resizeTarget_ = nullptr;
    hudBg_ = nullptr;
    hudText_ = nullptr;
    smartGuideLines_.clear();
    snapXTargets_.clear();
    snapYTargets_.clear();
    centerXTargets_.clear();
    centerYTargets_.clear();
    imageCrops_.clear();
    imageHasAsset_.clear();
    objectRotations_.clear();
    objectGroups_.clear();
    proportional_.clear();
    objectTextModes_.clear();
    objectTextPadsMm_.clear();
    objectTextVAligns_.clear();
    objectIsSubLabel_.clear();
    multiResizeStartRects_.clear();
    moveStartPositions_.clear();
    moveTracking_ = false;
    altCloning_ = false;
    cropDragging_ = false;
    handles_.clear();
    activeHandle_ = HandleId::None;
    resizing_ = false;
    rotating_ = false;
    snapPx_ = opts.showGrid
                  ? (std::max(1.0, opts.gridStepMm) * kPxPerMm)
                  : (opts.snapMm * kPxPerMm);

    if (pageIndex >= doc.pages.size()) {
        rebuilding_ = false;
        return;
    }

    const auto& page = doc.pages[pageIndex];
    double w = document::umToMm(page.boxes.trimBox.w) * kPxPerMm;
    double h = document::umToMm(page.boxes.trimBox.h) * kPxPerMm;
    double bleed = document::umToMm(page.boxes.bleedUm) * kPxPerMm;
    double safe = document::umToMm(page.boxes.safeUm) * kPxPerMm;

    snapXTargets_ = {0.0, safe, w - safe, w};
    snapYTargets_ = {0.0, safe, h - safe, h};
    centerXTargets_ = {w * 0.5};
    centerYTargets_ = {h * 0.5};

    // Subtle drop shadow under paper
    auto* shadow = addRect(6 - bleed, 8 - bleed, w + 2 * bleed, h + 2 * bleed,
                           Qt::NoPen, QBrush(QColor(0, 0, 0, 95)));
    shadow->setZValue(-100);
    shadow->setAcceptedMouseButtons(Qt::NoButton);

    // Bleed sheet (paper background)
    auto* paper = addRect(opts.showBleed ? -bleed : 0,
                          opts.showBleed ? -bleed : 0,
                          opts.showBleed ? (w + 2 * bleed) : w,
                          opts.showBleed ? (h + 2 * bleed) : h,
                          QPen(opts.showBleed ? QColor("#ef4444") : QColor("#111111"), 1.0,
                               opts.showBleed ? Qt::DashLine : Qt::SolidLine),
                          QBrush(Qt::white));
    paper->setZValue(-50);
    paper->setAcceptedMouseButtons(Qt::NoButton);

    // Optional snap grid & layout guides overlay (never intercept clicks)
    if (opts.showGrid && opts.gridStepMm >= 1.0) {
        QPen gp(QColor(100, 116, 139, 55), 0.5);
        double step = opts.gridStepMm * kPxPerMm;
        for (double gx = 0; gx <= w; gx += step) {
            auto* l = addLine(gx, 0, gx, h, gp);
            l->setZValue(-10);
            l->setAcceptedMouseButtons(Qt::NoButton);
        }
        for (double gy = 0; gy <= h; gy += step) {
            auto* l = addLine(0, gy, w, gy, gp);
            l->setZValue(-10);
            l->setAcceptedMouseButtons(Qt::NoButton);
        }
    }
    if (opts.guideColumns > 1) {
        double innerW = w - 2 * safe;
        double gutter = opts.guideGutterMm * kPxPerMm;
        double colW = (innerW - gutter * (opts.guideColumns - 1)) / opts.guideColumns;
        QPen cp(QColor(6, 182, 212, 175), 0.9, Qt::DashLine);
        for (int c = 0; c < opts.guideColumns; ++c) {
            double cx = safe + c * (colW + gutter);
            auto* g = addRect(cx, safe, colW, h - 2 * safe, cp, QBrush(QColor(6, 182, 212, 14)));
            g->setZValue(198);
            g->setAcceptedMouseButtons(Qt::NoButton);
        }
    }
    if (opts.guideRows > 1) {
        double innerH = h - 2 * safe;
        double gutter = opts.guideGutterMm * kPxPerMm;
        double rowH = (innerH - gutter * (opts.guideRows - 1)) / opts.guideRows;
        QPen rp(QColor(6, 182, 212, 175), 0.9, Qt::DashLine);
        for (int r = 0; r < opts.guideRows; ++r) {
            double ry = safe + r * (rowH + gutter);
            auto* l1 = addLine(safe, ry, w - safe, ry, rp);
            l1->setZValue(198);
            l1->setAcceptedMouseButtons(Qt::NoButton);
            auto* l2 = addLine(safe, ry + rowH, w - safe, ry + rowH, rp);
            l2->setZValue(198);
            l2->setAcceptedMouseButtons(Qt::NoButton);
        }
    }
    if (opts.showCenterGuides) {
        QPen mp(QColor(236, 72, 153, 180), 0.9, Qt::DashDotLine);
        auto* ml1 = addLine(w / 2.0, 0, w / 2.0, h, mp);
        ml1->setZValue(199);
        ml1->setAcceptedMouseButtons(Qt::NoButton);
        auto* ml2 = addLine(0, h / 2.0, w, h / 2.0, mp);
        ml2->setZValue(199);
        ml2->setAcceptedMouseButtons(Qt::NoButton);
    }

    // Sort visible objects by zOrder
    std::vector<const document::DocObject*> sorted;
    for (const auto& o : page.objects) {
        if (o.visible && o.kind != document::ObjectKind::DateCell) sorted.push_back(&o);
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const document::DocObject* a, const document::DocObject* b) {
                  return a->zOrder < b->zOrder;
              });

    auto onSnapMove = [this](const QString& id, const QRectF& cand, bool disableSnap) {
        return computeSmartMoveSnap(id, cand, disableSnap);
    };
    auto onHover = [this](const QString& id, bool entered) {
        if (rebuilding_ || resizing_ || rotating_ || moveTracking_ || marqueeSelecting_) return;
        if (entered) updateHoverOverlay(id);
        else if (hoveredObjectId_ == id) clearHoverOverlay();
    };

    for (const auto* obj : sorted) {
        if (obj->kind == document::ObjectKind::FinishingMark && !opts.showBinding) continue;

        double ox = document::umToMm(obj->bounds.x) * kPxPerMm;
        double oy = document::umToMm(obj->bounds.y) * kPxPerMm;
        double ow = std::max(4.0, document::umToMm(obj->bounds.w) * kPxPerMm);
        double oh = std::max(4.0, document::umToMm(obj->bounds.h) * kPxPerMm);

        QString idStr = QString::fromStdString(obj->id);
        std::function<void(const QString&)> onDbl = nullptr;
        if (obj->kind == document::ObjectKind::Image) {
            onDbl = [this](const QString& oid) {
                if (imageHasAsset_.value(oid, false)) {
                    enterCropMode(oid);
                } else {
                    emit imageEditRequested(oid);
                }
            };
        } else if (obj->metadata.count("calRole") && obj->metadata.at("calRole") == "dateNum" &&
                   obj->metadata.count("isoDate")) {
            onDbl = [this, date = QString::fromStdString(obj->metadata.at("isoDate"))](const QString&) {
                emit eventRequested(date);
            };
        } else if (obj->kind == document::ObjectKind::Text ||
                   obj->kind == document::ObjectKind::VariableText) {
            onDbl = [this](const QString& oid) {
                beginInlineTextEdit(oid);
            };
        }
        auto* wrap = new MovableDocItem(idStr, obj->locked, snapPx_, onSnapMove, onDbl, onHover);
        wrap->setData(kIsImageSlotRole, obj->kind == document::ObjectKind::Image);
        bool isTextObj = (obj->kind == document::ObjectKind::Text ||
                          obj->kind == document::ObjectKind::VariableText);
        wrap->setData(kIsTextRole, isTextObj);
        if (obj->kind == document::ObjectKind::FinishingMark) {
            wrap->setAcceptedMouseButtons(Qt::NoButton);
        }
        if ((obj->kind == document::ObjectKind::Rect || obj->kind == document::ObjectKind::Ellipse) &&
            sceneMetaStr(*obj, "noFill", "0") == "1" && ow > 150.0 && oh > 150.0) {
            wrap->setHollowBorderHit(true);
        }
        wrap->setRect(0, 0, ow, oh);
        wrap->setPos(ox, oy);
        wrap->setZValue(obj->zOrder);
        wrap->setOpacity(obj->opacity);

        double rotDeg = 0.0;
        if (auto itR = obj->metadata.find("rotationDeg"); itR != obj->metadata.end() && !itR->second.empty()) {
            try { rotDeg = std::stod(itR->second); } catch (...) {}
        }
        objectRotations_.insert(idStr, rotDeg);
        if (obj->kind==document::ObjectKind::Image ||
            sceneMetaStr(*obj,"shapeVariant").starts_with("biz-")) proportional_.insert(idStr);
        if (auto itG = obj->metadata.find("groupId"); itG != obj->metadata.end() && !itG->second.empty()) {
            objectGroups_.insert(idStr, QString::fromStdString(itG->second));
        }
        if (isTextObj) {
            objectTextModes_.insert(idStr, QString::fromStdString(sceneMetaStr(*obj, "textMode", "paragraph")));
            objectTextPadsMm_.insert(idStr, std::clamp(sceneMetaDouble(*obj, "textPadMm", 0.0), 0.0, 20.0));
            objectTextVAligns_.insert(idStr, QString::fromStdString(sceneMetaStr(*obj, "textVAlign", "middle")));
        }
        std::string calRole = sceneMetaStr(*obj, "calRole");
        if (calRole == "thaban" || calRole == "holidayText" || calRole == "dowText" ||
            calRole == "isoWeek" || calRole == "dateNum") {
            objectIsSubLabel_.insert(idStr, true);
        }
        wrap->setTransformOriginPoint(ow * 0.5, oh * 0.5);
        if (std::abs(rotDeg) > 0.05) {
            wrap->setRotation(rotDeg);
        }
        addItem(wrap);
        itemById_.insert(idStr, wrap);

        if (idStr == selectedObjectId_ || selectedObjectIds_.contains(idStr)) {
            wrap->setSelected(true);
        }

        switch (obj->kind) {
            case document::ObjectKind::Rect: {
                std::string sv = sceneMetaStr(*obj, "shapeVariant");
                bool noFill = (sceneMetaStr(*obj, "noFill", "0") == "1");
                QBrush rBrush = noFill ? Qt::NoBrush : QBrush(toQColor(obj->fill));
                QPen rPen = obj->stroke ? QPen(toQColor(*obj->stroke),
                                               std::max(0.5, document::umToMm(obj->strokeWidthUm) * kPxPerMm))
                                        : Qt::NoPen;
                QPainterPath sp;
                if (!sv.empty() && buildShapePath(sp, ow, oh, sv)) {
                    auto* pItem = new QGraphicsPathItem(sp, wrap);
                    pItem->setBrush(rBrush);
                    pItem->setPen(rPen);
                } else {
                    double radPx = sceneMetaDouble(*obj, "cornerRadiusMm", 0.0) * kPxPerMm;
                    if (radPx > 0.5) {
                        QPainterPath rp;
                        rp.addRoundedRect(0, 0, ow, oh, radPx, radPx);
                        auto* pItem = new QGraphicsPathItem(rp, wrap);
                        pItem->setBrush(rBrush);
                        pItem->setPen(rPen);
                    } else {
                        auto* r = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                        r->setBrush(rBrush);
                        r->setPen(rPen);
                    }
                }
                break;
            }
            case document::ObjectKind::Ellipse: {
                bool noFill = (sceneMetaStr(*obj, "noFill", "0") == "1");
                auto* e = new QGraphicsEllipseItem(0, 0, ow, oh, wrap);
                e->setBrush(noFill ? Qt::NoBrush : QBrush(toQColor(obj->fill)));
                e->setPen(obj->stroke ? QPen(toQColor(*obj->stroke),
                                             std::max(0.5, document::umToMm(obj->strokeWidthUm) * kPxPerMm))
                                      : Qt::NoPen);
                break;
            }
            case document::ObjectKind::Text:
            case document::ObjectKind::VariableText: {
                auto metaGet = [&](const std::string& k, const std::string& def) {
                    auto itM = obj->metadata.find(k);
                    return (itM != obj->metadata.end() && !itM->second.empty()) ? itM->second : def;
                };
                bool isBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name" &&
                               obj->metadata.find("fontBold") == obj->metadata.end()) ||
                              metaGet("fontBold", "0") == "1";
                bool isItalic = metaGet("fontItalic", "0") == "1";
                bool isUnderline = metaGet("fontUnderline", "0") == "1";
                bool isStrike = metaGet("fontStrike", "0") == "1";
                bool isUpper = metaGet("textUppercase", "0") == "1";
                bool isSmallCaps = metaGet("textSmallCaps", "0") == "1";
                int superSub = static_cast<int>(std::lround(sceneMetaDouble(*obj, "textSuperSub", 0.0)));
                double hScalePct = std::clamp(sceneMetaDouble(*obj, "textHScale", 100.0), 50.0, 200.0);
                double vScalePct = std::clamp(sceneMetaDouble(*obj, "textVScale", 100.0), 50.0, 200.0);
                double baselineShiftPt = std::clamp(sceneMetaDouble(*obj, "baselineShiftPt", 0.0), -40.0, 40.0);
                double padPx = std::clamp(sceneMetaDouble(*obj, "textPadMm", 0.0), 0.0, 20.0) * kPxPerMm;
                std::string warpMode = metaGet("textWarp", "none");
                double warpBend = std::clamp(sceneMetaDouble(*obj, "textWarpBend", 0.0), -60.0, 60.0);
                double tracking = 0.0;
                try { tracking = std::stod(metaGet("letterSpacing", "0")); } catch (...) {}
                double lineHeightPct = std::clamp(sceneMetaDouble(*obj, "lineHeightPct", 120.0), 80.0, 250.0);
                double fontSizePt = 0.0;
                try { fontSizePt = std::stod(metaGet("fontSizePt", "0")); } catch (...) {}
                fontSizePt=document::headingSize(*obj,fontSizePt);
                double pxSize = (fontSizePt > 0.5)
                                    ? std::max(6.0, fontSizePt * (25.4 / 72.0) * kPxPerMm)
                                    : std::max(10.0, oh * 0.56);
                // Layout small generated captions at higher precision, then scale the
                // item back into scene units. Integer rounding otherwise makes a
                // 4 pt holiday look like 7 pt and wrap into the following week.
                const bool precisionCaption=fontSizePt>0.5 && metaGet("textMode","paragraph")=="paragraph"
                    && (metaGet("calRole","")=="holidayText" || obj->metadata.count("masterText"))
                    && metaGet("richRuns","").empty() && metaGet("textShadowColor","").empty()
                    && metaGet("textStrokeColor","").empty() && metaGet("writingMode","horizontal-tb")=="horizontal-tb"
                    && metaGet("textPathMode","none")=="none" && warpMode=="none";
                const double precision=precisionCaption?4.:1.;
                if (precisionCaption) pxSize=fontSizePt*(25.4/72.)*kPxPerMm*precision;
                if (superSub == 1 || superSub == 2) pxSize *= 0.65;
                QFont f = typography::TextShaper::makeBilingualFont(
                    QString::fromStdString(obj->fontFamily),
                    pxSize,
                    isBold,
                    isItalic,
                    tracking
                );
                f.setUnderline(isUnderline);
                f.setStrikeOut(isStrike);
                if (isSmallCaps) f.setCapitalization(QFont::SmallCaps);
                if (std::abs(hScalePct - 100.0) > 0.5) f.setStretch(static_cast<int>(std::lround(hScalePct)));

                std::string bgHex = metaGet("textBgColor", "");
                if (!bgHex.empty()) {
                    QColor bgCol(QString::fromStdString(bgHex));
                    if (bgCol.isValid()) {
                        QPainterPath bp;
                        double pad = std::min(6.0, oh * 0.18);
                        bp.addRoundedRect(0, 0, ow, oh, pad, pad);
                        auto* bgItem = new QGraphicsPathItem(bp, wrap);
                        bgItem->setBrush(bgCol);
                        bgItem->setPen(Qt::NoPen);
                        bgItem->setAcceptedMouseButtons(Qt::NoButton);
                        bgItem->setZValue(-2.0);
                    }
                }

                QString rawText = QString::fromStdString(obj->text);
                QString displayText = isUpper ? rawText.toUpper() : rawText;

                std::string alignStr = metaGet("textAlign", "left");
                std::string vAlignStr = metaGet("textVAlign", "top");
                Qt::Alignment hAlign = Qt::AlignLeft;
                if (alignStr == "center") hAlign = Qt::AlignHCenter;
                else if (alignStr == "right") hAlign = Qt::AlignRight;
                else if (alignStr == "justify") hAlign = Qt::AlignJustify;

                double innerW = std::max(8.0, ow - 2.0 * padPx);
                double innerH = std::max(6.0, oh - 2.0 * padPx);

                auto applyBlockFormat = [&](QTextDocument* td, double widthPx) {
                    td->setDocumentMargin(1.0);
                    td->setTextWidth(widthPx);
                    QTextOption opt = td->defaultTextOption();
                    opt.setAlignment(hAlign);
                    td->setDefaultTextOption(opt);
                    QTextCursor bc(td);
                    bc.select(QTextCursor::Document);
                    QTextBlockFormat bf;
                    bf.setLineHeight(lineHeightPct, QTextBlockFormat::ProportionalHeight);
                    bf.setAlignment(hAlign);
                    bc.mergeBlockFormat(bf);
                };

                std::string shadowHex = metaGet("textShadowColor", "");
                double shadowOffMm = sceneMetaDouble(*obj, "textShadowOffsetMm", 0.0);
                QGraphicsTextItem* shItem = nullptr;
                if (!shadowHex.empty() && shadowOffMm > 0.05) {
                    shItem = new QGraphicsTextItem(displayText, wrap);
                    shItem->setFont(f);
                    shItem->setDefaultTextColor(QColor(QString::fromStdString(shadowHex)));
                    applyBlockFormat(shItem->document(), innerW);
                    shItem->setAcceptedMouseButtons(Qt::NoButton);
                    shItem->setZValue(-1.0);
                }

                std::string textMode = metaGet("textMode", "paragraph");
                std::string writingMode = metaGet("writingMode", "horizontal-tb");
                std::string pathMode = metaGet("textPathMode", "none");
                double pathOffPct = std::clamp(sceneMetaDouble(*obj, "textPathOffsetPct", 0.0), -50.0, 50.0);
                bool isPointText = (textMode == "point" || obj->metadata.count("autoYear"));
                bool useVertical = (writingMode == "vertical-rl");
                bool usePath = (!useVertical && pathMode != "none");

                auto* t = new InlineEditableTextItem(
                    idStr, rawText, displayText, wrap,
                    [this](const QString& oid, const QString& updated) {
                        emit objectTextEdited(oid, updated);
                    });
                t->setProperty("dateProtected", obj->locked || metaGet("calRole", "") == "dateNum");
                t->setDefaultTextColor(toQColor(obj->fill));
                t->setFont(f);
                applyBlockFormat(t->document(), isPointText ? -1.0 : innerW*precision);
                if (precisionCaption) {
                    t->setScale(1./precision);
                    t->document()->setDocumentMargin(0);
                    // Font fallback can add a line even when the estimated fit passed.
                    // Only reduce automatic holiday type, never a custom type size.
                    if (metaGet("calRole","")=="holidayText" &&
                        metaGet("generatedPt","")==metaGet("fontSizePt","")) {
                        const int floorPx=std::max(1,static_cast<int>(std::ceil(f.pixelSize()*0.8)));
                        while (f.pixelSize()>floorPx && t->boundingRect().height()>innerH*precision) {
                            f.setPixelSize(f.pixelSize()-1);
                            t->setFont(f);
                        }
                    }
                }
                if (superSub == 1 || superSub == 2) {
                    QTextCursor sc(t->document());
                    sc.select(QTextCursor::Document);
                    QTextCharFormat cf;
                    cf.setVerticalAlignment(superSub == 1 ? QTextCharFormat::AlignSuperScript
                                                          : QTextCharFormat::AlignSubScript);
                    sc.mergeCharFormat(cf);
                }
                auto richSpans = richtext::parseSpans(metaGet("richRuns", ""));
                if (!richSpans.empty()) {
                    t->setRichSpans(std::move(richSpans));
                    t->applySpansToDocument();
                }

                std::string strokeHex = metaGet("textStrokeColor", "");
                double strokeWMm = sceneMetaDouble(*obj, "textStrokeWidthMm", 0.0);
                if (!strokeHex.empty() && strokeWMm > 0.05) {
                    QTextCursor cur(t->document());
                    cur.select(QTextCursor::Document);
                    QTextCharFormat fmt;
                    QPen outlinePen(QColor(QString::fromStdString(strokeHex)),
                                    std::max(0.6, strokeWMm * kPxPerMm));
                    outlinePen.setJoinStyle(Qt::RoundJoin);
                    fmt.setTextOutline(outlinePen);
                    cur.mergeCharFormat(fmt);
                }

                double bsPx = baselineShiftPt * (25.4 / 72.0) * kPxPerMm;
                double vSc = vScalePct / 100.0;
                if (std::abs(vSc - 1.0) > 0.01) {
                    t->setTransform(QTransform::fromScale(1.0, vSc));
                    if (shItem) shItem->setTransform(QTransform::fromScale(1.0, vSc));
                }
                double tw = t->boundingRect().width()/precision;
                double th = t->boundingRect().height() * vSc/precision;
                double vx = padPx;
                if (isPointText) {
                    if (alignStr == "center") vx = padPx + (innerW - tw) * 0.5;
                    else if (alignStr == "right") vx = ow - padPx - tw;
                }
                double vy = padPx;
                if (vAlignStr == "middle") vy = padPx + (innerH - th) * 0.5;
                else if (vAlignStr == "bottom") vy = padPx + std::max(0.0, innerH - th);
                vy -= bsPx;
                t->setPos(vx, vy);
                if (shItem) {
                    double offPx = shadowOffMm * kPxPerMm;
                    if (isPointText) shItem->setTextWidth(-1);
                    shItem->setPos(vx + offPx, vy + offPx);
                }

                bool hasWarp = (!warpMode.empty() && warpMode != "none" && std::abs(warpBend) > 0.5 && !displayText.contains('\n'));
                // Photoshop-style [+] overflow indicator badge for clipped Paragraph Text
                if (!isPointText && !useVertical && !usePath && !hasWarp &&
                    !displayText.isEmpty() && th > innerH + 2.5) {
                    double bSz = 16.0;
                    double bx = ow - bSz - 16.0;
                    double by = oh - bSz * 0.5;
                    auto* obg = new QGraphicsRectItem(bx, by, bSz, bSz, wrap);
                    obg->setBrush(QColor("#DC2626"));
                    obg->setPen(QPen(QColor("#FFFFFF"), 1.5));
                    obg->setAcceptedMouseButtons(Qt::NoButton);
                    obg->setZValue(90.0);
                    auto* op = new QGraphicsSimpleTextItem("+", obg);
                    QFont pf = op->font();
                    pf.setPixelSize(13);
                    pf.setBold(true);
                    op->setFont(pf);
                    op->setBrush(QColor("#FFFFFF"));
                    QRectF pb = op->boundingRect();
                    op->setPos(bx + (bSz - pb.width()) * 0.5, by + (bSz - pb.height()) * 0.5 - 1.0);
                    op->setAcceptedMouseButtons(Qt::NoButton);
                    op->setZValue(91.0);
                }

                // Vertical writing (vertical-rl) — keeps InlineEditableTextItem live for double-click editing
                if (useVertical) {
                    t->setOpacity(0.001);
                    if (shItem) shItem->setVisible(false);
                    QStringList vLines = displayText.split('\n');
                    double gStep = pxSize * (lineHeightPct / 100.0);
                    double colStep = std::max(pxSize * 1.15, gStep);
                    double startColX = ow - padPx - pxSize * 0.6;
                    QColor fillQc = toQColor(obj->fill);
                    for (int li = 0; li < vLines.size(); ++li) {
                        const QString& ln = vLines[li];
                        double colX = startColX - static_cast<double>(li) * colStep;
                        double totalColH = static_cast<double>(ln.size()) * gStep;
                        double gy = padPx;
                        if (vAlignStr == "middle") gy = padPx + (innerH - totalColH) * 0.5;
                        else if (vAlignStr == "bottom") gy = oh - padPx - totalColH;
                        for (int ci = 0; ci < ln.size(); ++ci) {
                            auto* gi = new QGraphicsSimpleTextItem(ln.mid(ci, 1), wrap);
                            gi->setFont(f);
                            gi->setBrush(fillQc);
                            QRectF gb = gi->boundingRect();
                            gi->setPos(colX - gb.width() * 0.5, gy + static_cast<double>(ci) * gStep - bsPx);
                            gi->setAcceptedMouseButtons(Qt::NoButton);
                        }
                    }
                    break;
                }

                // Curved Text on Path (arc_up / arc_down / circle_top / circle_bottom)
                if (usePath) {
                    t->setOpacity(0.001);
                    if (shItem) shItem->setVisible(false);
                    QString pLine = displayText.section('\n', 0, 0);
                    if (!pLine.isEmpty()) {
                        constexpr double kPi = 3.14159265358979323846;
                        QFontMetricsF pfm(f);
                        std::vector<double> gWidths;
                        double totalLen = 0.0;
                        gWidths.reserve(static_cast<size_t>(pLine.size()));
                        for (int ci = 0; ci < pLine.size(); ++ci) {
                            double gw = pfm.horizontalAdvance(pLine.mid(ci, 1));
                            gWidths.push_back(gw);
                            totalLen += gw;
                        }
                        bool isTop = (pathMode == "arc_up" || pathMode == "circle_top");
                        bool isCircle = (pathMode == "circle_top" || pathMode == "circle_bottom");
                        double cx = ow * 0.5;
                        double cy = oh * 0.5;
                        double r = isCircle ? std::max(10.0, std::min(innerW, innerH) * 0.42)
                                            : std::max(20.0, std::max(innerW * 0.58, innerH * 1.1));
                        double arcCy = isCircle ? cy : (isTop ? (oh - padPx + r - innerH * 0.85)
                                                              : (padPx - r + innerH * 0.85));
                        double totalAng = std::clamp(totalLen / r, 0.05, 1.85 * kPi);
                        double shiftAng = (pathOffPct / 100.0) * kPi;
                        double midAng = isTop ? (-kPi * 0.5 + shiftAng) : (kPi * 0.5 + shiftAng);
                        double startAng = isTop ? (midAng - totalAng * 0.5) : (midAng + totalAng * 0.5);
                        double cursorLen = 0.0;
                        QColor fillQc = toQColor(obj->fill);
                        for (int ci = 0; ci < pLine.size(); ++ci) {
                            double gw = gWidths[static_cast<size_t>(ci)];
                            double frac = (totalLen > 0.5) ? ((cursorLen + gw * 0.5) / totalLen) : 0.5;
                            double ang = isTop ? (startAng + frac * totalAng) : (startAng - frac * totalAng);
                            double gx = cx + r * std::cos(ang);
                            double gy = arcCy + r * std::sin(ang) - bsPx;
                            double rotDeg = isTop ? ((ang + kPi * 0.5) * 180.0 / kPi)
                                                  : ((ang - kPi * 0.5) * 180.0 / kPi);
                            auto* gi = new QGraphicsSimpleTextItem(pLine.mid(ci, 1), wrap);
                            gi->setFont(f);
                            gi->setBrush(fillQc);
                            QRectF gb = gi->boundingRect();
                            gi->setPos(gx - gb.width() * 0.5, gy - gb.height() * 0.78);
                            gi->setTransformOriginPoint(gb.width() * 0.5, gb.height() * 0.78);
                            gi->setRotation(rotDeg);
                            gi->setAcceptedMouseButtons(Qt::NoButton);
                            cursorLen += gw;
                        }
                    }
                    break;
                }

                // Curved Photoshop Text Warp overlay (keeps InlineEditableTextItem live for double-click editing)
                if (hasWarp) {
                    t->setOpacity(0.001);
                    if (shItem) shItem->setVisible(false);
                    QFontMetricsF wfm(f);
                    double totalW = 0.0;
                    std::vector<double> gWidths;
                    gWidths.reserve(static_cast<size_t>(displayText.size()));
                    for (int ci = 0; ci < displayText.size(); ++ci) {
                        double gw = wfm.horizontalAdvance(displayText.mid(ci, 1));
                        gWidths.push_back(gw);
                        totalW += gw;
                    }
                    double startX = padPx;
                    if (alignStr == "center") startX = padPx + (innerW - totalW) * 0.5;
                    else if (alignStr == "right") startX = ow - padPx - totalW;
                    double baseY = padPx + innerH * 0.5 - wfm.height() * 0.5 - bsPx;
                    if (vAlignStr == "top") baseY = padPx - bsPx;
                    else if (vAlignStr == "bottom") baseY = oh - padPx - wfm.height() - bsPx;
                    double amp = std::max(10.0, innerH * 0.85) * (warpBend / 100.0);
                    constexpr double kPi = 3.14159265358979323846;
                    double cursorX = startX;
                    QColor fillQc = toQColor(obj->fill);
                    for (int ci = 0; ci < displayText.size(); ++ci) {
                        double gw = gWidths[static_cast<size_t>(ci)];
                        double uT = (totalW > 0.5) ? ((cursorX + gw * 0.5 - startX) / totalW) : 0.5;
                        double dy = 0.0, slope = 0.0;
                        if (warpMode == "arc" || warpMode == "arch") {
                            double u = uT * 2.0 - 1.0;
                            dy = -amp * (1.0 - u * u);
                            slope = (totalW > 1.0) ? (4.0 * amp * u / totalW) : 0.0;
                        } else if (warpMode == "flag") {
                            dy = -amp * std::sin(uT * 2.0 * kPi);
                            slope = (totalW > 1.0) ? (-amp * 2.0 * kPi * std::cos(uT * 2.0 * kPi) / totalW) : 0.0;
                        } else if (warpMode == "wave") {
                            dy = -amp * 0.7 * std::sin(uT * 3.0 * kPi);
                            slope = (totalW > 1.0) ? (-amp * 0.7 * 3.0 * kPi * std::cos(uT * 3.0 * kPi) / totalW) : 0.0;
                        } else if (warpMode == "rise") {
                            dy = -amp * (uT - 0.5) * 1.4;
                            slope = (totalW > 1.0) ? (-amp * 1.4 / totalW) : 0.0;
                        }
                        double deg = (warpMode == "arch") ? 0.0 : (std::atan(slope) * 180.0 / kPi);
                        auto* gi = new QGraphicsSimpleTextItem(displayText.mid(ci, 1), wrap);
                        gi->setFont(f);
                        gi->setBrush(fillQc);
                        QRectF gb = gi->boundingRect();
                        gi->setPos(cursorX, baseY + dy);
                        gi->setTransformOriginPoint(gb.width() * 0.5, gb.height() * 0.5);
                        gi->setRotation(deg);
                        gi->setAcceptedMouseButtons(Qt::NoButton);
                        cursorX += gw;
                    }
                }
                break;
            }
            case document::ObjectKind::Image: {
                auto metaDouble = [&](const std::string& key, double def) {
                    auto itM = obj->metadata.find(key);
                    if (itM == obj->metadata.end() || itM->second.empty()) return def;
                    try { return std::stod(itM->second); } catch (...) { return def; }
                };
                auto metaStr = [&](const std::string& key, const std::string& def) {
                    auto itM = obj->metadata.find(key);
                    return (itM != obj->metadata.end() && !itM->second.empty()) ? itM->second : def;
                };

                auto it = doc.assets.find(obj->assetPath);
                bool drewImg = false;
                if (!obj->assetPath.empty() && it != doc.assets.end()) {
                    double cL = std::clamp(metaDouble("cropLeft", 0.0), 0.0, 45.0);
                    double cT = std::clamp(metaDouble("cropTop", 0.0), 0.0, 45.0);
                    double cR = std::clamp(metaDouble("cropRight", 0.0), 0.0, 45.0);
                    double cB = std::clamp(metaDouble("cropBottom", 0.0), 0.0, 45.0);
                    double rawBright = std::clamp(metaDouble("brightness", 0.0), -100.0, 100.0);
                    double contrast = std::clamp(metaDouble("contrast", 0.0), -100.0, 100.0);
                    double satPct = std::clamp(metaDouble("saturation", 0.0), -100.0, 100.0);
                    std::string preset = metaStr("photoPreset", "original");
                    bool flipH = (metaStr("flipH", "0") == "1");
                    bool flipV = (metaStr("flipV", "0") == "1");
                    double straightenDeg = std::clamp(metaDouble("straightenDeg", 0.0), -45.0, 45.0);
                    bool gray = (metaStr("grayscale", "0") == "1") || (preset == "bw");
                    bool softProofImg = (opts.softProofCmyk && opts.fograLut && opts.fograLut->isLoaded());
                    std::string gMode = metaStr("gradientMask", "none");
                    double gStr = std::clamp(metaDouble("gradientStrength", 100.0), 0.0, 100.0);

                    int tw = std::max(1, static_cast<int>(ow));
                    int th = std::max(1, static_cast<int>(oh));
                    QString cacheKey = QString("%1|%2x%3|%4,%5,%6,%7|%8,%9,%10,%11|%12:%13:%14:%15|%16:%17|%18|%19")
                        .arg(QString::fromStdString(obj->assetPath)).arg(tw).arg(th)
                        .arg(cL).arg(cT).arg(cR).arg(cB)
                        .arg(rawBright).arg(contrast).arg(satPct).arg(gray ? 1 : 0)
                        .arg(QString::fromStdString(preset))
                        .arg(flipH ? 1 : 0).arg(flipV ? 1 : 0)
                        .arg(straightenDeg, 0, 'f', 1)
                        .arg(QString::fromStdString(gMode)).arg(gStr)
                        .arg(QString::fromStdString(metaStr("clipShape", "rect")))
                        .arg(softProofImg ? 1 : 0);

                    if (const auto* cached=imageCache_.object(cacheKey)) {
                        auto* pix = new QGraphicsPixmapItem(*cached, wrap);
                        pix->setPos(0, 0);
                        drewImg = true;
                    } else {
                        QString decKey = QString::fromStdString(obj->assetPath) + "|" + QString::number(it->second.size());
                        QImage img;
                        if (const auto* cachedImage=decodedImageCache_.object(decKey)) {
                            img = *cachedImage;
                        } else {
                            img.loadFromData(reinterpret_cast<const uchar*>(it->second.data()),
                                             static_cast<int>(it->second.size()));
                            if (!img.isNull()) {
                                decodedImageCache_.insert(decKey,new QImage(img),1+int(img.sizeInBytes()/1024));
                            }
                        }
                        if (!img.isNull()) {
                            // 1. Non-destructive crop (%)
                            int sx = static_cast<int>(img.width() * (cL / 100.0));
                            int sy = static_cast<int>(img.height() * (cT / 100.0));
                            int sw = std::max(1, static_cast<int>(img.width() * (1.0 - (cL + cR) / 100.0)));
                            int sh = std::max(1, static_cast<int>(img.height() * (1.0 - (cT + cB) / 100.0)));
                            img = img.copy(sx, sy, sw, sh);

                            // 1b. Flip H / V
                            if (flipH || flipV) {
                                img = img.mirrored(flipH, flipV);
                            }

                            // 2. Scale to fit target box
                            img = img.scaled(tw, th, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
                                      .convertToFormat(QImage::Format_ARGB32);

                            if (img.width() > tw || img.height() > th) {
                                int oxCrop = std::max(0, (img.width() - tw) / 2);
                                int oyCrop = std::max(0, (img.height() - th) / 2);
                                img = img.copy(oxCrop, oyCrop, std::min(img.width(), tw), std::min(img.height(), th));
                            }

                            // 2b. Straighten (-45..+45 deg) with auto-crop zoom to avoid blank corners
                            if (std::abs(straightenDeg) > 0.05) {
                                double rad = std::abs(straightenDeg) * 3.14159265358979323846 / 180.0;
                                double rw = std::max(1.0, static_cast<double>(img.width()));
                                double rh = std::max(1.0, static_cast<double>(img.height()));
                                double zoom = std::max(std::cos(rad) + (rh / rw) * std::sin(rad),
                                                       std::cos(rad) + (rw / rh) * std::sin(rad));
                                QImage rot(img.size(), QImage::Format_ARGB32);
                                rot.fill(Qt::transparent);
                                QPainter rp(&rot);
                                rp.setRenderHint(QPainter::SmoothPixmapTransform, true);
                                rp.translate(rw * 0.5, rh * 0.5);
                                rp.rotate(straightenDeg);
                                rp.scale(zoom, zoom);
                                rp.translate(-rw * 0.5, -rh * 0.5);
                                rp.drawImage(0, 0, img);
                                rp.end();
                                img = std::move(rot);
                            }

                            // 3. Preset + Brightness, Contrast, Saturation, Grayscale, FOGRA39L Soft Proof
                            double effBright = rawBright;
                            double effContrast = contrast;
                            double effSat = 1.0 + satPct / 100.0;
                            double sepia = 0.0;
                            double rMul = 1.0, gMul = 1.0, bMul = 1.0;
                            if (preset == "vivid") {
                                effContrast += 14.0;
                                effSat *= 1.32;
                            } else if (preset == "warm") {
                                rMul = 1.08; gMul = 1.02; bMul = 0.90;
                                effSat *= 1.12;
                            } else if (preset == "cool") {
                                rMul = 0.92; gMul = 1.00; bMul = 1.10;
                                effSat *= 0.95;
                            } else if (preset == "vintage") {
                                sepia = 0.42;
                                effContrast -= 8.0;
                                rMul = 1.04; bMul = 0.92;
                            } else if (preset == "fade") {
                                effContrast -= 18.0;
                                effBright += 10.0;
                                effSat *= 0.72;
                            }
                            effBright = std::clamp(effBright, -100.0, 100.0);
                            effContrast = std::clamp(effContrast, -100.0, 100.0);
                            effSat = std::max(0.0, effSat);

                            bool needGrade = std::abs(effBright) > 0.5 || std::abs(effContrast) > 0.5 ||
                                             std::abs(effSat - 1.0) > 0.01 || sepia > 0.01 ||
                                             std::abs(rMul - 1.0) > 0.005 || std::abs(bMul - 1.0) > 0.005 ||
                                             gray || softProofImg;
                            if (needGrade) {
                                double bright = effBright * 2.55;
                                double cFactor = (259.0 * (effContrast + 255.0)) / (255.0 * (259.0 - effContrast));
                                uint8_t lut[256];
                                for (int i = 0; i < 256; ++i) {
                                    int v = static_cast<int>(cFactor * (i + bright - 128.0) + 128.0);
                                    lut[i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
                                }
                                for (int py = 0; py < img.height(); ++py) {
                                    QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(py));
                                    for (int px = 0; px < img.width(); ++px) {
                                        double r = lut[qRed(line[px])];
                                        double g = lut[qGreen(line[px])];
                                        double b = lut[qBlue(line[px])];
                                        if (sepia > 0.01) {
                                            double sr = 0.393 * r + 0.769 * g + 0.189 * b;
                                            double sg = 0.349 * r + 0.686 * g + 0.168 * b;
                                            double sb = 0.272 * r + 0.534 * g + 0.131 * b;
                                            r = r * (1.0 - sepia) + sr * sepia;
                                            g = g * (1.0 - sepia) + sg * sepia;
                                            b = b * (1.0 - sepia) + sb * sepia;
                                        }
                                        r *= rMul; g *= gMul; b *= bMul;
                                        if (gray) {
                                            double luma = 0.299 * r + 0.587 * g + 0.114 * b;
                                            r = g = b = luma;
                                        } else if (std::abs(effSat - 1.0) > 0.01) {
                                            double luma = 0.299 * r + 0.587 * g + 0.114 * b;
                                            r = luma + (r - luma) * effSat;
                                            g = luma + (g - luma) * effSat;
                                            b = luma + (b - luma) * effSat;
                                        }
                                        uint8_t rb = static_cast<uint8_t>(std::clamp(static_cast<int>(r), 0, 255));
                                        uint8_t gb = static_cast<uint8_t>(std::clamp(static_cast<int>(g), 0, 255));
                                        uint8_t bb = static_cast<uint8_t>(std::clamp(static_cast<int>(b), 0, 255));
                                        if (softProofImg) {
                                            color::RgbColor pr = opts.fograLut->softProofRgb({rb, gb, bb});
                                            rb = pr.r; gb = pr.g; bb = pr.b;
                                        }
                                        line[px] = qRgba(rb, gb, bb, qAlpha(line[px]));
                                    }
                                }
                            }

                            // 4. Gradient opacity mask (alpha fade)
                            double gFrac = gStr / 100.0;
                            if (gMode != "none" && gFrac > 0.01) {
                                QPainter mp(&img);
                                mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                                QColor opaque(255, 255, 255, 255);
                                QColor faded(255, 255, 255, static_cast<int>((1.0 - gFrac) * 255.0));
                                if (gMode == "top-to-bottom") {
                                    QLinearGradient lg(0, 0, 0, img.height());
                                    lg.setColorAt(0.0, opaque); lg.setColorAt(1.0, faded);
                                    mp.fillRect(img.rect(), lg);
                                } else if (gMode == "bottom-to-top") {
                                    QLinearGradient lg(0, 0, 0, img.height());
                                    lg.setColorAt(0.0, faded); lg.setColorAt(1.0, opaque);
                                    mp.fillRect(img.rect(), lg);
                                } else if (gMode == "left-to-right") {
                                    QLinearGradient lg(0, 0, img.width(), 0);
                                    lg.setColorAt(0.0, opaque); lg.setColorAt(1.0, faded);
                                    mp.fillRect(img.rect(), lg);
                                } else if (gMode == "right-to-left") {
                                    QLinearGradient lg(0, 0, img.width(), 0);
                                    lg.setColorAt(0.0, faded); lg.setColorAt(1.0, opaque);
                                    mp.fillRect(img.rect(), lg);
                                } else if (gMode == "radial-vignette") {
                                    QRadialGradient rg(img.width() / 2.0, img.height() / 2.0,
                                                       std::max(img.width(), img.height()) * 0.58);
                                    rg.setColorAt(0.0, opaque); rg.setColorAt(1.0, faded);
                                    mp.fillRect(img.rect(), rg);
                                }
                                mp.end();
                            }

                            // 5. Optional polygon/ellipse clip mask
                            std::string cs = metaStr("clipShape", "");
                            QPainterPath clipP;
                            if (!cs.empty() && cs != "rect" && buildClipPath(clipP, img.width(), img.height(), cs)) {
                                QImage masked(img.size(), QImage::Format_ARGB32);
                                masked.fill(Qt::transparent);
                                QPainter cp(&masked);
                                cp.setRenderHint(QPainter::Antialiasing, true);
                                cp.setClipPath(clipP);
                                cp.drawImage(0, 0, img);
                                cp.end();
                                img = masked;
                            }

                            QPixmap pm = QPixmap::fromImage(img);
                            imageCache_.insert(cacheKey,new QPixmap(pm),1+int(qint64(pm.width())*pm.height()*4/1024));
                            auto* pix = new QGraphicsPixmapItem(pm, wrap);
                            pix->setPos(0, 0);
                            drewImg = true;
                        }
                    }
                }
                imageHasAsset_.insert(idStr, drewImg);
                if (!drewImg) {
                    std::string cs = metaStr("clipShape", "");
                    QPainterPath phPath;
                    if (!cs.empty() && cs != "rect" && buildClipPath(phPath, ow, oh, cs)) {
                        auto* ph = new QGraphicsPathItem(phPath, wrap);
                        ph->setBrush(QColor("#e2e8f0"));
                        ph->setPen(QPen(QColor("#94a3b8"), 1.0, Qt::DashLine));
                    } else {
                        auto* ph = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                        ph->setBrush(QColor("#e2e8f0"));
                        ph->setPen(QPen(QColor("#94a3b8"), 1.0, Qt::DashLine));
                    }
                    auto* lbl = new QGraphicsSimpleTextItem(
                        QString::fromStdString(obj->name.empty() ? "Drop / Insert Image" : obj->name), wrap);
                    lbl->setBrush(QColor("#64748b"));
                    QFont f; f.setPixelSize(std::clamp(static_cast<int>(std::min(oh * 0.14, ow * 0.11)), 7, 16));
                    lbl->setFont(f);
                    lbl->setPos((ow - lbl->boundingRect().width()) / 2.0,
                                (oh - lbl->boundingRect().height()) / 2.0);
                }
                break;
            }
            case document::ObjectKind::CalendarGrid: {
                QColor accent = toQColor(obj->fill);
                int mpp = sceneMetaInt(*obj, "monthsPerPage", 1);
                int gCols = sceneMetaInt(*obj, "gridCols", 0);
                int gRows = sceneMetaInt(*obj, "gridRows", 0);
                int step = std::max(1, sceneMetaInt(*obj, "monthStep", 1));
                bool hasStartOffset = (obj->metadata.find("startMonthOffset") != obj->metadata.end() &&
                                       !obj->metadata.at("startMonthOffset").empty());
                int startIdx = hasStartOffset
                                   ? sceneMetaInt(*obj, "startMonthOffset", 0)
                                   : (sceneMetaInt(*obj, "sheetIndex", static_cast<int>(pageIndex)) * mpp);

                SceneGridStyle gStyle;
                gStyle.monthBadge = (sceneMetaStr(*obj, "monthBadge", "0") == "1");
                gStyle.weekdayBg = QString::fromStdString(sceneMetaStr(*obj, "weekdayBg"));
                gStyle.sunHeaderBg = QString::fromStdString(sceneMetaStr(*obj, "sunHeaderBg"));

                gStyle.monthFont = QString::fromStdString(sceneMetaStr(*obj, "calMonthFont"));
                gStyle.monthSizePt = sceneMetaDouble(*obj, "calMonthSizePt", 0.0);
                gStyle.monthBold = (sceneMetaStr(*obj, "calMonthBold", "1") == "1");
                gStyle.monthItalic = (sceneMetaStr(*obj, "calMonthItalic", "0") == "1");
                gStyle.monthColor = hexOrDefault(sceneMetaStr(*obj, "calMonthColor"), Qt::white);

                gStyle.subMonthFont = QString::fromStdString(sceneMetaStr(*obj, "calSubMonthFont"));
                gStyle.subMonthSizePt = sceneMetaDouble(*obj, "calSubMonthSizePt", 0.0);
                gStyle.subMonthItalic = (sceneMetaStr(*obj, "calSubMonthItalic", "0") == "1");
                gStyle.subMonthColor = hexOrDefault(sceneMetaStr(*obj, "calSubMonthColor"), QColor(255, 255, 255, 235));

                gStyle.weekdayFont = QString::fromStdString(sceneMetaStr(*obj, "calWeekdayFont"));
                gStyle.weekdaySizePt = sceneMetaDouble(*obj, "calWeekdaySizePt", 0.0);
                gStyle.weekdayBold = (sceneMetaStr(*obj, "calWeekdayBold", "1") == "1");
                gStyle.weekdayItalic = (sceneMetaStr(*obj, "calWeekdayItalic", "0") == "1");
                gStyle.weekdayColor = hexOrDefault(sceneMetaStr(*obj, "calWeekdayColor"), QColor("#1e293b"));
                gStyle.sunColor = hexOrDefault(sceneMetaStr(*obj, "calSunColor"), QColor("#c00000"));

                gStyle.dateFont = QString::fromStdString(sceneMetaStr(*obj, "calDateFont"));
                gStyle.dateSizePt = sceneMetaDouble(*obj, "calDateSizePt", 0.0);
                gStyle.dateBold = (sceneMetaStr(*obj, "calDateBold", "1") == "1");
                gStyle.dateItalic = (sceneMetaStr(*obj, "calDateItalic", "0") == "1");
                gStyle.dateColor = hexOrDefault(sceneMetaStr(*obj, "calDateColor"), QColor("#0f172a"));
                gStyle.dateSunColor = hexOrDefault(sceneMetaStr(*obj, "calDateSunColor"), QColor("#b91c1c"));

                gStyle.thabanFont = QString::fromStdString(sceneMetaStr(*obj, "calThabanFont"));
                gStyle.thabanSizePt = sceneMetaDouble(*obj, "calThabanSizePt", 0.0);
                gStyle.thabanColor = hexOrDefault(sceneMetaStr(*obj, "calThabanColor"), QColor("#475569"));

                gStyle.holidayFont = QString::fromStdString(sceneMetaStr(*obj, "calHolidayFont"));
                gStyle.holidaySizePt = sceneMetaDouble(*obj, "calHolidaySizePt", 0.0);
                gStyle.holidayBold = (sceneMetaStr(*obj, "calHolidayBold", "1") == "1");
                gStyle.holidayColor = hexOrDefault(sceneMetaStr(*obj, "calHolidayColor"), QColor("#c00000"));
                auto loadSubPos = [&](const std::string& pfx, std::string& al, double& oxm, double& oym, double& rdg) {
                    al = sceneMetaStr(*obj, pfx + "Align");
                    oxm = sceneMetaDouble(*obj, pfx + "OffsetXMm", 0.0);
                    oym = sceneMetaDouble(*obj, pfx + "OffsetYMm", 0.0);
                    rdg = sceneMetaDouble(*obj, pfx + "RotDeg", 0.0);
                };
                loadSubPos("calMonth",    gStyle.monthAlign,    gStyle.monthOffsetXMm,    gStyle.monthOffsetYMm,    gStyle.monthRotDeg);
                loadSubPos("calSubMonth", gStyle.subMonthAlign, gStyle.subMonthOffsetXMm, gStyle.subMonthOffsetYMm, gStyle.subMonthRotDeg);
                loadSubPos("calWeekday",  gStyle.weekdayAlign,  gStyle.weekdayOffsetXMm,  gStyle.weekdayOffsetYMm,  gStyle.weekdayRotDeg);
                loadSubPos("calDate",     gStyle.dateAlign,     gStyle.dateOffsetXMm,     gStyle.dateOffsetYMm,     gStyle.dateRotDeg);
                loadSubPos("calThaban",   gStyle.thabanAlign,   gStyle.thabanOffsetXMm,   gStyle.thabanOffsetYMm,   gStyle.thabanRotDeg);
                loadSubPos("calHoliday",  gStyle.holidayAlign,  gStyle.holidayOffsetXMm,  gStyle.holidayOffsetYMm,  gStyle.holidayRotDeg);

                if ((mpp > 1 || hasStartOffset) && fullCalendar && !fullCalendar->months.empty()) {
                    if (gCols <= 0 || gRows <= 0) {
                        if (mpp == 12) { gCols = (ow > oh) ? 4 : 3; gRows = (ow > oh) ? 3 : 4; }
                        else if (mpp == 6) { gCols = (ow > oh * 1.1) ? 3 : (ow > oh * 0.65 ? 2 : 1); gRows = (mpp + gCols - 1) / gCols; }
                        else if (mpp == 4) { gCols = (ow > oh * 0.75) ? 2 : 1; gRows = (mpp + gCols - 1) / gCols; }
                        else { gCols = 1; gRows = mpp; }
                    }
                    double gap = (mpp >= 6) ? 6.0 : 8.5;
                    double cellW = (ow - gap * (gCols - 1)) / gCols;
                    double cellH = (oh - gap * (gRows - 1)) / gRows;
                    gStyle.isMini = (mpp >= 4 || cellW < 220.0 || cellH < 150.0);
                    for (int i = 0; i < mpp; ++i) {
                        int idx = startIdx + i * step;
                        if (idx < 0 || static_cast<size_t>(idx) >= fullCalendar->months.size()) break;
                        int r = i / gCols;
                        int c = i % gCols;
                        drawSingleMonthGrid(wrap, c * (cellW + gap), r * (cellH + gap),
                                            cellW, cellH, fullCalendar->months[static_cast<size_t>(idx)],
                                            accent, opts, gStyle);
                    }
                } else if (month) {
                    drawSingleMonthGrid(wrap, 0, 0, ow, oh, *month, accent, opts, gStyle);
                }
                break;
            }
            case document::ObjectKind::Legend: {
                std::string lStyle = sceneMetaStr(*obj, "legendStyle");
                if (lStyle.empty() && obj->id == "cover-holidays") lStyle = "table";
                QColor accent = toQColor(obj->fill);
                if (accent == Qt::white || accent == Qt::black) accent = QColor("#1e3a8a");

                QString ltFam = QString::fromStdString(sceneMetaStr(*obj, "legTitleFont"));
                if (ltFam.isEmpty()) ltFam = "Noto Sans";
                double ltPt = sceneMetaDouble(*obj, "legTitleSizePt", 0.0);
                bool ltBold = (sceneMetaStr(*obj, "legTitleBold", "1") == "1");
                bool ltItalic = (sceneMetaStr(*obj, "legTitleItalic", "0") == "1");
                std::string ltColStr = sceneMetaStr(*obj, "legTitleColor");
                std::string ltAlign = sceneMetaStr(*obj, "legTitleAlign", "left");
                double ltOffX = sceneMetaDouble(*obj, "legTitleOffsetXMm", 0.0) * kPxPerMm;
                double ltOffY = sceneMetaDouble(*obj, "legTitleOffsetYMm", 0.0) * kPxPerMm;
                double ltRot = sceneMetaDouble(*obj, "legTitleRotDeg", 0.0);
                auto placeLegTitle = [&](QGraphicsSimpleTextItem* title, double bandH, double padX, double baseY) {
                    QRectF tb = title->boundingRect();
                    double tx = padX;
                    if (ltAlign == "center") tx = (ow - tb.width()) * 0.5;
                    else if (ltAlign == "right") tx = ow - tb.width() - padX;
                    double ty = (baseY >= 0.0) ? baseY : (bandH - tb.height()) * 0.5;
                    title->setPos(tx + ltOffX, ty + ltOffY);
                    if (std::abs(ltRot) > 0.05) {
                        title->setTransformOriginPoint(tb.width() * 0.5, tb.height() * 0.5);
                        title->setRotation(ltRot);
                    }
                };

                QString lbFam = QString::fromStdString(sceneMetaStr(*obj, "legBodyFont"));
                if (lbFam.isEmpty()) lbFam = "Noto Sans";
                double lbPt = sceneMetaDouble(*obj, "legBodySizePt", 0.0);
                bool lbBold = (sceneMetaStr(*obj, "legBodyBold", "0") == "1");
                bool lbItalic = (sceneMetaStr(*obj, "legBodyItalic", "0") == "1");
                std::string lbColStr = sceneMetaStr(*obj, "legBodyColor");

                if (lStyle == "inline") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#f8fafc"));
                    box->setPen(QPen(QColor("#cbd5e1"), 0.7));
                    tagSubPart(box, "legendBody", QRectF(0, 0, ow, oh), 1);
                    QString strip;
                    if (month) {
                        for (const auto& cell : month->cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (!strip.isEmpty()) strip += "   ";
                                strip += QString("■ %1 %2").arg(cell.date.day).arg(QString::fromStdString(hEntry.nameEn));
                            }
                        }
                    }
                    if (strip.isEmpty()) strip = "No public holidays this month";
                    auto* st = new QGraphicsSimpleTextItem(strip.left(95), wrap);
                    double sPx = ptToScenePx(lbPt, std::clamp(oh * 0.40, 7.0, 13.0));
                    QFont sf = typography::TextShaper::makeBilingualFont(lbFam, sPx, lbBold || lbPt <= 0.5, lbItalic);
                    st->setFont(sf);
                    st->setBrush(hexOrDefault(lbColStr, QColor("#991b1b")));
                    st->setPos(6, (oh - st->boundingRect().height()) * 0.5);
                    tagSubPart(st, "legendBody", QRectF(0, 0, ow, oh), 3);
                } else if (lStyle == "advisory") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#fefce8"));
                    box->setPen(QPen(accent, 1.2));
                    double pillH = std::clamp(oh * 0.14, 14.0, 24.0);
                    tagSubPart(box, "legendBody", QRectF(0, pillH, ow, std::max(1.0, oh - pillH)), 1);
                    auto* pill = new QGraphicsRectItem(0, 0, ow, pillH, wrap);
                    pill->setBrush(accent);
                    pill->setPen(Qt::NoPen);
                    tagSubPart(pill, "legendTitle", QRectF(0, 0, ow, pillH), 2);
                    auto* title = new QGraphicsSimpleTextItem(QString::fromStdString(obj->name), wrap);
                    double tPx = ptToScenePx(ltPt, std::clamp(pillH * 0.50, 8.0, 13.0));
                    QFont tf = typography::TextShaper::makeBilingualFont(ltFam, tPx, ltBold, ltItalic);
                    title->setFont(tf);
                    title->setBrush(hexOrDefault(ltColStr, Qt::white));
                    placeLegTitle(title, pillH, 7.0, -1.0);
                    tagSubPart(title, "legendTitle", QRectF(0, 0, ow, pillH), 3);

                    QStringList lines = QString::fromStdString(obj->text).split('\n', Qt::SkipEmptyParts);
                    double availH = std::max(10.0, oh - pillH - 6.0);
                    double rowStep = std::clamp(availH / std::max<int>(1, lines.size() + 1), 9.0, 20.0);
                    double lPx = ptToScenePx(lbPt, std::clamp(rowStep * 0.50, 7.0, 12.0));
                    QFont lf = typography::TextShaper::makeBilingualFont(lbFam, lPx, lbBold, lbItalic);
                    double stepY = std::max(rowStep, lPx * 1.25);
                    double ly = pillH + 5.0;
                    for (const auto& ln : lines) {
                        if (ly > oh - 6.0) break;
                        auto* li = new QGraphicsSimpleTextItem("◆ " + ln.trimmed(), wrap);
                        li->setFont(lf);
                        li->setBrush(hexOrDefault(lbColStr, QColor("#1e293b")));
                        li->setPos(8, ly);
                        tagSubPart(li, "legendBody", QRectF(0, pillH, ow, std::max(1.0, oh - pillH)), 3);
                        ly += stepY;
                    }
                } else if (lStyle == "multicolumn") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(accent);
                    box->setPen(Qt::NoPen);
                    double hdrH = std::clamp(oh * 0.16, 12.0, 20.0);
                    tagSubPart(box, "legendBody", QRectF(0, hdrH, ow, std::max(1.0, oh - hdrH)), 1);
                    auto* title = new QGraphicsSimpleTextItem(QString::fromStdString(obj->name), wrap);
                    double tPx = ptToScenePx(ltPt, std::clamp(hdrH * 0.54, 8.0, 13.0));
                    QFont tf = typography::TextShaper::makeBilingualFont(ltFam, tPx, ltBold, ltItalic);
                    title->setFont(tf);
                    title->setBrush(hexOrDefault(ltColStr, Qt::white));
                    placeLegTitle(title, hdrH, 8.0, -1.0);
                    tagSubPart(title, "legendTitle", QRectF(0, 0, ow, hdrH), 3);

                    const calendar::CalendarModel* srcCal = fullCalendar;
                    QStringList entries;
                    if (srcCal) {
                        for (const auto& m : srcCal->months) {
                            for (const auto& cell : m.cells) {
                                if (cell.isContext || cell.holidays.empty()) continue;
                                for (const auto& hEntry : cell.holidays) {
                                    entries.push_back(QString("%1/%2 %3")
                                                          .arg(cell.date.day).arg(m.month)
                                                          .arg(QString::fromStdString(hEntry.nameEn).left(20)));
                                }
                            }
                        }
                    }
                    int cols = (ow > 650.0) ? 4 : ((ow > 360.0) ? 3 : 2);
                    double colW = (ow - 16.0) / cols;
                    double bodyH = std::max(10.0, oh - hdrH - 6.0);
                    int perCol = std::max(1, static_cast<int>((entries.size() + cols - 1) / cols));
                    double rowStep = std::clamp(bodyH / perCol, 7.5, 13.0);
                    double lPx = ptToScenePx(lbPt, std::clamp(rowStep * 0.68, 6.0, 10.0));
                    QFont lf = typography::TextShaper::makeBilingualFont(lbFam, lPx, lbBold, lbItalic);
                    for (int idx = 0; idx < entries.size(); ++idx) {
                        int c = idx / perCol;
                        int r = idx % perCol;
                        if (c >= cols) break;
                        double ey = hdrH + 4.0 + r * std::max(rowStep, lPx * 1.15);
                        if (ey > oh - 6.0) continue;
                        auto* li = new QGraphicsSimpleTextItem(entries[idx], wrap);
                        li->setFont(lf);
                        li->setBrush(hexOrDefault(lbColStr, QColor("#f8fafc")));
                        li->setPos(8.0 + c * colW, ey);
                        tagSubPart(li, "legendBody", QRectF(0, hdrH, ow, std::max(1.0, oh - hdrH)), 3);
                    }
                } else if (lStyle == "table") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#f8fafc"));
                    box->setPen(QPen(QColor("#cbd5e1"), 0.8));
                    tagSubPart(box, "legendBody", QRectF(0, 18.0, ow, std::max(1.0, oh - 18.0)), 1);
                    auto* hdr = new QGraphicsRectItem(0, 0, ow, 18.0, wrap);
                    hdr->setBrush(accent);
                    hdr->setPen(Qt::NoPen);
                    tagSubPart(hdr, "legendTitle", QRectF(0, 0, ow, 18.0), 2);
                    auto* title = new QGraphicsSimpleTextItem("PUBLIC HOLIDAYS & FESTIVALS", wrap);
                    double tPx = ptToScenePx(ltPt, 9.0);
                    QFont tf = typography::TextShaper::makeBilingualFont(ltFam, tPx, ltBold, ltItalic);
                    title->setFont(tf);
                    title->setBrush(hexOrDefault(ltColStr, Qt::white));
                    placeLegTitle(title, 18.0, 8.0, -1.0);
                    tagSubPart(title, "legendTitle", QRectF(0, 0, ow, 18.0), 3);
                    double lPx = ptToScenePx(lbPt, 8.0);
                    QFont lf = typography::TextShaper::makeBilingualFont(lbFam, lPx, lbBold, lbItalic);
                    double stepY = std::max(10.5, lPx * 1.32);
                    double ly = 23.0;
                    int sl = 1;
                    if (fullCalendar) {
                        for (const auto& m : fullCalendar->months) {
                            for (const auto& cell : m.cells) {
                                if (cell.isContext || cell.holidays.empty()) continue;
                                for (const auto& hEntry : cell.holidays) {
                                    if (ly > oh - stepY * 0.8) break;
                                    if (sl % 2 == 0) {
                                        auto* stripe = new QGraphicsRectItem(2, ly - 1, ow - 4, stepY, wrap);
                                        stripe->setBrush(QColor("#eef2ff"));
                                        stripe->setPen(Qt::NoPen);
                                        tagSubPart(stripe, "legendBody", QRectF(0, 18.0, ow, std::max(1.0, oh - 18.0)), 1);
                                    }
                                    QString rowTxt = QString("%1. %2  (%3/%4)")
                                                         .arg(sl)
                                                         .arg(QString::fromStdString(hEntry.nameEn).left(26))
                                                         .arg(cell.date.day).arg(m.month);
                                    auto* line = new QGraphicsSimpleTextItem(rowTxt, wrap);
                                    line->setFont(lf);
                                    line->setBrush(hexOrDefault(lbColStr, QColor("#0f172a")));
                                    line->setPos(7, ly);
                                    tagSubPart(line, "legendBody", QRectF(0, 18.0, ow, std::max(1.0, oh - 18.0)), 3);
                                    ly += stepY;
                                    ++sl;
                                }
                            }
                        }
                    }
                } else {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#f8fafc"));
                    box->setPen(QPen(QColor("#cbd5e1"), 0.8));
                    double hdrBand = std::max(18.0, ptToScenePx(ltPt, 9.0) + 8.0);
                    tagSubPart(box, "legendBody", QRectF(0, hdrBand, ow, std::max(1.0, oh - hdrBand)), 1);
                    auto* title = new QGraphicsSimpleTextItem("HOLIDAYS & EVENTS", wrap);
                    double tPx = ptToScenePx(ltPt, 9.0);
                    QFont tf = typography::TextShaper::makeBilingualFont(ltFam, tPx, ltBold, ltItalic);
                    title->setFont(tf);
                    title->setBrush(hexOrDefault(ltColStr, QColor("#334155")));
                    placeLegTitle(title, hdrBand, 6.0, 3.0);
                    tagSubPart(title, "legendTitle", QRectF(0, 0, ow, hdrBand), 3);
                    if (month) {
                        double lPx = ptToScenePx(lbPt, 8.0);
                        QFont lf = typography::TextShaper::makeBilingualFont(lbFam, lPx, lbBold, lbItalic);
                        double stepY = std::max(11.0, lPx * 1.35);
                        double ly = hdrBand + 2.0;
                        for (const auto& cell : month->cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (ly > oh - stepY * 0.8) break;
                                auto* line = new QGraphicsSimpleTextItem(
                                    QString("%1 — %2").arg(cell.date.day).arg(QString::fromStdString(hEntry.nameEn)),
                                    wrap);
                                line->setFont(lf);
                                line->setBrush(hexOrDefault(lbColStr, QColor("#1e293b")));
                                line->setPos(8, ly);
                                tagSubPart(line, "legendBody", QRectF(0, hdrBand, ow, std::max(1.0, oh - hdrBand)), 3);
                                ly += stepY;
                            }
                        }
                    }
                }
                break;
            }
            case document::ObjectKind::FinishingMark: {
                auto* hole = new QGraphicsEllipseItem(0, 0, ow, oh, wrap);
                hole->setPen(QPen(QColor("#64748b"), 0.8, Qt::DashLine));
                hole->setBrush(QColor(226, 232, 240, 120));
                hole->setAcceptedMouseButtons(Qt::NoButton);
                break;
            }
            default:
                break;
        }
    }

    // Trim box overlay (non-interactive)
    auto* trimOverlay = addRect(0, 0, w, h, QPen(QColor("#0f172a"), 1.0), Qt::NoBrush);
    trimOverlay->setZValue(200);
    trimOverlay->setAcceptedMouseButtons(Qt::NoButton);
    // Safe zone overlay (non-interactive)
    if (opts.showSafe && safe > 0) {
        auto* safeOverlay = addRect(safe, safe, w - 2 * safe, h - 2 * safe,
                                    QPen(QColor("#0ea5e9"), 0.9, Qt::DotLine), Qt::NoBrush);
        safeOverlay->setZValue(201);
        safeOverlay->setAcceptedMouseButtons(Qt::NoButton);
    }
    // Fold line for desk calendars (non-interactive)
    if (doc.productType == document::ProductType::Desk) {
        auto* foldOverlay = addLine(0, 12.0 * kPxPerMm, w, 12.0 * kPxPerMm,
                                    QPen(QColor("#0284c7"), 1.0, Qt::DashLine));
        foldOverlay->setZValue(202);
        foldOverlay->setAcceptedMouseButtons(Qt::NoButton);
    }

    setSceneRect(-bleed - 50, -bleed - 50, w + 2 * bleed + 100, h + 2 * bleed + 100);
    rebuilding_ = false;
    updateSelectionOverlay();
    updateSubPartOverlay();
    if (!cropEditingId_.isEmpty()) {
        if (imageHasAsset_.value(cropEditingId_, false)) {
            updateCropOverlay();
        } else {
            cropEditingId_.clear();
        }
    }
}

double CalendarScene::currentViewScale() const {
    if (!views().isEmpty() && views().first()) {
        double s = views().first()->transform().m11();
        if (s > 0.05) return s;
    }
    return 1.0;
}

QGraphicsItem* CalendarScene::findItemById(const QString& id) const {
    if (id.isEmpty()) return nullptr;
    return itemById_.value(id, nullptr);
}

void CalendarScene::clearCaches() {
    decodedImageCache_.clear();
    imageCache_.clear();
}

void CalendarScene::refreshOverlayForViewport() {
    if (!rebuilding_ && !resizing_ && !rotating_ && !marqueeSelecting_) {
        syncSelectionOverlayLive();
        updateSubPartOverlay();
        if (!cropEditingId_.isEmpty()) updateCropOverlay();
    }
}

void CalendarScene::applyNudgeMm(const QStringList& ids, double dxMm, double dyMm) {
    if (ids.isEmpty()) return;
    double dxPx = dxMm * kPxPerMm;
    double dyPx = dyMm * kPxPerMm;
    for (const auto& id : ids) {
        if (auto* it = findItemById(id)) {
            if (!(it->flags() & QGraphicsItem::ItemIsMovable)) continue;
            if (auto* mv = dynamic_cast<MovableDocItem*>(it)) mv->setSuppressSnap(true);
            it->setPos(it->pos() + QPointF(dxPx, dyPx));
            if (auto* mv = dynamic_cast<MovableDocItem*>(it)) mv->setSuppressSnap(false);
        }
    }
    syncSelectionOverlayLive();
    updateSubPartOverlay();
}

void CalendarScene::selectObjectById(const QString& id) {
    if (id != activeSubPartObjId_) {
        activeSubPartObjId_.clear();
        activeSubPartKey_.clear();
        clearSubPartOverlay();
    }
    rebuilding_ = true;
    clearSelection();
    selectedObjectId_ = id;
    selectedObjectIds_.clear();
    if (!id.isEmpty()) selectedObjectIds_.push_back(id);
    if (auto* target = findItemById(id)) {
        if (target->flags() & QGraphicsItem::ItemIsSelectable) {
            target->setSelected(true);
        }
    }
    rebuilding_ = false;
    updateSelectionOverlay();
    updateSubPartOverlay();
    emit objectSelected(selectedObjectId_);
}

void CalendarScene::selectObjectsByIds(const QStringList& ids) {
    activeSubPartObjId_.clear();
    activeSubPartKey_.clear();
    clearSubPartOverlay();
    rebuilding_ = true;
    clearSelection();
    selectedObjectIds_.clear();
    for (const auto& id : ids) {
        if (id.isEmpty() || selectedObjectIds_.contains(id)) continue;
        if (auto* target = findItemById(id)) {
            if (target->flags() & QGraphicsItem::ItemIsSelectable) {
                target->setSelected(true);
                selectedObjectIds_.push_back(id);
            }
        }
    }
    selectedObjectId_ = selectedObjectIds_.isEmpty() ? QString() : selectedObjectIds_.first();
    rebuilding_ = false;
    updateSelectionOverlay();
    emit objectSelected(selectedObjectId_);
}

void CalendarScene::clearSelectionAndModes() {
    draggingCreate_ = false;
    marqueeSelecting_ = false;
    marqueeBaseIds_.clear();
    delete rubberBand_;
    rubberBand_ = nullptr;
    delete marqueeBox_;
    marqueeBox_ = nullptr;
    commitActiveInlineTextEdit();
    exitCropMode();
    clearSmartGuides();
    clearGeometryHud();
    clearHoverOverlay();
    activeSubPartObjId_.clear();
    activeSubPartKey_.clear();
    clearSubPartOverlay();
    rebuilding_ = true;
    clearSelection();
    selectedObjectId_.clear();
    selectedObjectIds_.clear();
    rebuilding_ = false;
    clearSelectionOverlay();
    emit objectSelected(QString());
}

void CalendarScene::clearHoverOverlay() {
    hoveredObjectId_.clear();
    if (hoverBox_) {
        removeItem(hoverBox_);
        delete hoverBox_;
        hoverBox_ = nullptr;
    }
}

void CalendarScene::updateHoverOverlay(const QString& objectId) {
    if (objectId.isEmpty() || selectedObjectIds().contains(objectId) || objectId == cropEditingId_) {
        clearHoverOverlay();
        return;
    }
    QGraphicsItem* target = findItemById(objectId);
    if (!target) {
        clearHoverOverlay();
        return;
    }
    hoveredObjectId_ = objectId;
    QRectF r = target->sceneBoundingRect();
    if (!hoverBox_) {
        QPen hp(QColor("#38bdf8"), 1.2, Qt::DashLine);
        hp.setCosmetic(true);
        hoverBox_ = addRect(r, hp, Qt::NoBrush);
        hoverBox_->setZValue(390);
        hoverBox_->setAcceptedMouseButtons(Qt::NoButton);
    } else {
        hoverBox_->setRect(r);
    }
}

void CalendarScene::enterCropMode(const QString& objectId) {
    if (!imageHasAsset_.value(objectId, false)) return;
    cropEditingId_ = objectId;
    auto c = imageCrops_.value(objectId, {0, 0, 0, 0});
    cropStartL_ = cropCurL_ = c[0];
    cropStartT_ = cropCurT_ = c[1];
    cropStartR_ = cropCurR_ = c[2];
    cropStartB_ = cropCurB_ = c[3];
    clearHoverOverlay();
    clearSelectionOverlay();
    updateCropOverlay();
}

void CalendarScene::exitCropMode() {
    cropEditingId_.clear();
    cropDragging_ = false;
    clearCropOverlay();
    clearGeometryHud();
    updateSelectionOverlay();
}

void CalendarScene::clearCropOverlay() {
    if (cropBox_) {
        removeItem(cropBox_);
        delete cropBox_;
        cropBox_ = nullptr;
    }
    for (auto* l : cropThirdsLines_) {
        removeItem(l);
        delete l;
    }
    cropThirdsLines_.clear();
}

void CalendarScene::updateCropOverlay() {
    clearCropOverlay();
    QGraphicsItem* target = findItemById(cropEditingId_);
    if (!target) return;
    QRectF r = target->sceneBoundingRect();
    QPen cp(QColor("#f59e0b"), 2.0, Qt::DashLine);
    cp.setCosmetic(true);
    cropBox_ = addRect(r, cp, QBrush(QColor(245, 158, 11, 20)));
    cropBox_->setZValue(420);
    cropBox_->setAcceptedMouseButtons(Qt::NoButton);

    QPen tp(QColor(255, 255, 255, 190), 1.0, Qt::DashLine);
    tp.setCosmetic(true);
    for (int i = 1; i <= 2; ++i) {
        double fx = r.left() + r.width() * (i / 3.0);
        double fy = r.top() + r.height() * (i / 3.0);
        auto* vl = addLine(fx, r.top(), fx, r.bottom(), tp);
        auto* hl = addLine(r.left(), fy, r.right(), fy, tp);
        vl->setZValue(421); vl->setAcceptedMouseButtons(Qt::NoButton);
        hl->setZValue(421); hl->setAcceptedMouseButtons(Qt::NoButton);
        cropThirdsLines_.push_back(vl);
        cropThirdsLines_.push_back(hl);
    }
    showGeometryHud(r.topLeft() + QPointF(0, -34.0 / currentViewScale()),
                    QString("Crop/Pan: drag to shift · Esc to finish  (L%1 T%2 R%3 B%4%)")
                        .arg(cropCurL_).arg(cropCurT_).arg(cropCurR_).arg(cropCurB_));
}

void CalendarScene::clearSmartGuides() {
    for (auto* l : smartGuideLines_) {
        removeItem(l);
        delete l;
    }
    smartGuideLines_.clear();
}

void CalendarScene::showSmartGuides(const QVector<QLineF>& lines, const QVector<bool>& isCenter) {
    clearSmartGuides();
    for (int i = 0; i < lines.size(); ++i) {
        bool center = (i < isCenter.size()) && isCenter[i];
        QPen pen(center ? QColor("#ec4899") : QColor("#06b6d4"), 1.0,
                 center ? Qt::DashDotLine : Qt::DashLine);
        pen.setCosmetic(true);
        auto* li = addLine(lines[i], pen);
        li->setZValue(480);
        li->setAcceptedMouseButtons(Qt::NoButton);
        smartGuideLines_.push_back(li);
    }
}

void CalendarScene::clearGeometryHud() {
    if (hudBg_) { removeItem(hudBg_); delete hudBg_; hudBg_ = nullptr; hudText_ = nullptr; }
    else if (hudText_) { removeItem(hudText_); delete hudText_; hudText_ = nullptr; }
}

void CalendarScene::showGeometryHud(const QPointF& anchorScene, const QString& label) {
    if (!hudBg_) {
        QPen hp(QColor(59, 130, 246, 220), 1.0);
        hp.setCosmetic(true);
        hudBg_ = addRect(QRectF(), hp, QBrush(QColor(15, 23, 42, 235)));
        hudBg_->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        hudBg_->setZValue(520);
        hudBg_->setAcceptedMouseButtons(Qt::NoButton);
        hudText_ = new QGraphicsSimpleTextItem(label, hudBg_);
        hudText_->setBrush(QColor("#f8fafc"));
        QFont f("Monospace");
        f.setStyleHint(QFont::TypeWriter);
        f.setPixelSize(11);
        f.setBold(true);
        hudText_->setFont(f);
    } else {
        hudText_->setText(label);
    }
    QRectF tb = hudText_->boundingRect();
    double padX = 7.0, padY = 4.0;
    hudText_->setPos(14.0 + padX, 14.0 + padY);
    hudBg_->setRect(14.0, 14.0, tb.width() + padX * 2.0, tb.height() + padY * 2.0);
    hudBg_->setPos(anchorScene);
}

QPointF CalendarScene::computeSmartMoveSnap(const QString& movingId, const QRectF& cand, bool disableSnap) {
    QPointF out = cand.topLeft();
    QString cloneTag = altCloning_ ? "  [clone]" : "";
    if (disableSnap) {
        clearSmartGuides();
        showGeometryHud(cand.bottomRight(),
                        QString("X %1 · Y %2 mm%3")
                            .arg(out.x() / kPxPerMm, 0, 'f', 1)
                            .arg(out.y() / kPxPerMm, 0, 'f', 1)
                            .arg(cloneTag));
        return out;
    }

    const double kTol = 3.5 / currentViewScale();
    QVector<double> xs = snapXTargets_;
    QVector<double> ys = snapYTargets_;
    QVector<double> cxs = centerXTargets_;
    QVector<double> cys = centerYTargets_;

    double left=-1e12,right=1e12,above=-1e12,below=1e12;
    const bool movingIsSub = objectIsSubLabel_.value(movingId, false);
    const QRectF searchZone = cand.adjusted(-180.0, -180.0, 180.0, 180.0);
    const QRectF tightSubZone = cand.adjusted(-45.0, -45.0, 45.0, 45.0);

    for (auto it = itemById_.cbegin(); it != itemById_.cend(); ++it) {
        if (it.key() == movingId || it.value()->isSelected()) continue;
        const bool targetIsSub = objectIsSubLabel_.value(it.key(), false);
        if (targetIsSub && !movingIsSub) continue;
        QRectF r = it.value()->sceneBoundingRect();
        if (targetIsSub) {
            if (!tightSubZone.intersects(r)) continue;
        } else if (!searchZone.intersects(r)) {
            continue;
        }
        if (!movingIsSub && !targetIsSub) {
            if (r.bottom()>cand.top() && r.top()<cand.bottom()) {
                if (r.right()<=cand.left()) left=std::max(left,r.right());
                if (r.left()>=cand.right()) right=std::min(right,r.left());
            }
            if (r.right()>cand.left() && r.left()<cand.right()) {
                if (r.bottom()<=cand.top()) above=std::max(above,r.bottom());
                if (r.top()>=cand.bottom()) below=std::min(below,r.top());
            }
        }
        xs.push_back(r.left()); xs.push_back(r.right());
        ys.push_back(r.top()); ys.push_back(r.bottom());
        cxs.push_back(r.center().x());
        cys.push_back(r.center().y());
    }

    auto dedup = [](QVector<double>& vec) {
        std::sort(vec.begin(), vec.end());
        int outIdx = 0;
        for (int i = 0; i < vec.size(); ++i) {
            if (outIdx == 0 || std::abs(vec[i] - vec[outIdx - 1]) > 0.5) {
                vec[outIdx++] = vec[i];
            }
        }
        vec.resize(outIdx);
    };
    if (left>-1e11 && right<1e11) cxs.push_back((left+right)/2);
    if (above>-1e11 && below<1e11) cys.push_back((above+below)/2);
    dedup(xs);
    dedup(ys);
    dedup(cxs);
    dedup(cys);

    double bestDx = kTol + 1.0, snapX = 0.0;
    bool snapXIsCenter = false;
    auto testX = [&](double edge, const QVector<double>& targets, bool isCenter) {
        for (double t : targets) {
            double d = std::abs(t - edge);
            if (d < bestDx) { bestDx = d; snapX = t; snapXIsCenter = isCenter; out.setX(cand.left() + (t - edge)); }
        }
    };
    testX(cand.left(), xs, false);
    testX(cand.right(), xs, false);
    testX(cand.center().x(), cxs, true);

    double bestDy = kTol + 1.0, snapY = 0.0;
    bool snapYIsCenter = false;
    auto testY = [&](double edge, const QVector<double>& targets, bool isCenter) {
        for (double t : targets) {
            double d = std::abs(t - edge);
            if (d < bestDy) { bestDy = d; snapY = t; snapYIsCenter = isCenter; out.setY(cand.top() + (t - edge)); }
        }
    };
    testY(cand.top(), ys, false);
    testY(cand.bottom(), ys, false);
    testY(cand.center().y(), cys, true);

    if (bestDx > kTol && snapPx_ > 0.5) out.setX(std::round(out.x() / snapPx_) * snapPx_);
    if (bestDy > kTol && snapPx_ > 0.5) out.setY(std::round(out.y() / snapPx_) * snapPx_);

    QVector<QLineF> lines;
    QVector<bool> centers;
    QRectF sr = sceneRect();
    if (bestDx <= kTol) {
        lines.push_back(QLineF(snapX, sr.top(), snapX, sr.bottom()));
        centers.push_back(snapXIsCenter);
    }
    if (bestDy <= kTol) {
        lines.push_back(QLineF(sr.left(), snapY, sr.right(), snapY));
        centers.push_back(snapYIsCenter);
    }
    if (lines.isEmpty()) clearSmartGuides();
    else showSmartGuides(lines, centers);

    showGeometryHud(QPointF(out.x() + cand.width(), out.y() + cand.height()),
                    QString("X %1 · Y %2 mm%3")
                        .arg(out.x() / kPxPerMm, 0, 'f', 1)
                        .arg(out.y() / kPxPerMm, 0, 'f', 1)
                        .arg(cloneTag));
    return out;
}

QRectF CalendarScene::computeSmartResizeSnap(const QString& /*resizingId*/, const QRectF& r, HandleId handle, bool disableSnap) {
    if (disableSnap) {
        clearSmartGuides();
        return r;
    }
    QRectF out = r;
    QVector<QLineF> lines;
    QVector<bool> centers;
    QRectF sr = sceneRect();
    const double kTol = 3.5 / currentViewScale();

    auto snapCoord = [&](double val, const QVector<double>& targets, bool isCenter, bool isX) -> std::pair<bool, double> {
        double bestD = kTol + 1.0, bestT = val;
        for (double t : targets) {
            double d = std::abs(t - val);
            if (d < bestD) { bestD = d; bestT = t; }
        }
        if (bestD <= kTol) {
            lines.push_back(isX ? QLineF(bestT, sr.top(), bestT, sr.bottom())
                                : QLineF(sr.left(), bestT, sr.right(), bestT));
            centers.push_back(isCenter);
            return {true, bestT};
        }
        return {false, val};
    };

    if (handle == NW || handle == W || handle == SW) {
        auto s = snapCoord(out.left(), snapXTargets_, false, true);
        if (s.first) out.setLeft(s.second);
    }
    if (handle == NE || handle == E || handle == SE) {
        auto s = snapCoord(out.right(), snapXTargets_, false, true);
        if (s.first) out.setRight(s.second);
    }
    if (handle == NW || handle == N || handle == NE) {
        auto s = snapCoord(out.top(), snapYTargets_, false, false);
        if (s.first) out.setTop(s.second);
    }
    if (handle == SW || handle == S || handle == SE) {
        auto s = snapCoord(out.bottom(), snapYTargets_, false, false);
        if (s.first) out.setBottom(s.second);
    }

    if (lines.isEmpty()) clearSmartGuides();
    else showSmartGuides(lines, centers);
    return out;
}

void CalendarScene::syncHandlesToRect(const QRectF& r) {
    if (selBox_) {
        selBox_->setPos(0.0, 0.0);
        selBox_->setTransformOriginPoint(0.0, 0.0);
        selBox_->setRotation(0.0);
        selBox_->setTransform(QTransform());
        selBox_->setRect(r);
    }
    if (handles_.size() != 8) return;
    const double vs = currentViewScale();
    const bool showNS = (r.width() * vs >= 24.0);
    const bool showEW = (r.height() * vs >= 24.0);
    const QPointF pts[8] = {
        {r.left(), r.top()}, {r.center().x(), r.top()}, {r.right(), r.top()},
        {r.right(), r.center().y()}, {r.right(), r.bottom()},
        {r.center().x(), r.bottom()}, {r.left(), r.bottom()}, {r.left(), r.center().y()}
    };
    for (int i = 0; i < 8; ++i) {
        handles_[i]->setPos(pts[i]);
        handles_[i]->setRotation(0.0);
        bool vis = true;
        if ((i == N || i == S) && !showNS) vis = false;
        if ((i == E || i == W) && !showEW) vis = false;
        handles_[i]->setVisible(vis);
    }
    if (rotStem_ && rotHandle_) {
        double rotOffsetScene = 24.0 / vs;
        QPointF topMid(r.center().x(), r.top());
        QPointF rotPt(r.center().x(), r.top() - rotOffsetScene);
        rotStem_->setLine(QLineF(topMid, rotPt));
        rotHandle_->setPos(rotPt);
    }
}

void CalendarScene::syncOverlayToSceneRectAndRot(const QRectF& unrotSceneRect, double rotDeg) {
    if (!selBox_) return;
    QRectF lr(0.0, 0.0, unrotSceneRect.width(), unrotSceneRect.height());
    selBox_->setRect(lr);
    selBox_->setPos(unrotSceneRect.topLeft());
    selBox_->setTransformOriginPoint(lr.width() * 0.5, lr.height() * 0.5);
    selBox_->setRotation(rotDeg);
    selBox_->setTransform(QTransform());

    if (handles_.size() != 8) return;
    const double vs = currentViewScale();
    const bool showNS = (lr.width() * vs >= 24.0);
    const bool showEW = (lr.height() * vs >= 24.0);
    const QPointF lpts[8] = {
        {lr.left(), lr.top()}, {lr.center().x(), lr.top()}, {lr.right(), lr.top()},
        {lr.right(), lr.center().y()}, {lr.right(), lr.bottom()},
        {lr.center().x(), lr.bottom()}, {lr.left(), lr.bottom()}, {lr.left(), lr.center().y()}
    };
    for (int i = 0; i < 8; ++i) {
        handles_[i]->setPos(selBox_->mapToScene(lpts[i]));
        handles_[i]->setRotation(rotDeg);
        bool vis = true;
        if ((i == N || i == S) && !showNS) vis = false;
        if ((i == E || i == W) && !showEW) vis = false;
        handles_[i]->setVisible(vis);
    }
    if (rotStem_ && rotHandle_) {
        double rotOffsetScene = 24.0 / vs;
        QPointF topMid = selBox_->mapToScene(QPointF(lr.center().x(), lr.top()));
        QPointF center = selBox_->mapToScene(lr.center());
        QPointF up = topMid - center;
        double len = std::hypot(up.x(), up.y());
        QPointF unitUp = (len > 0.5) ? (up / len) : QPointF(0.0, -1.0);
        QPointF rotPt = topMid + unitUp * rotOffsetScene;
        rotStem_->setLine(QLineF(topMid, rotPt));
        rotHandle_->setPos(rotPt);
    }
}

void CalendarScene::syncOverlayToItem(QGraphicsItem* target) {
    if (!target || !selBox_) return;
    QRectF lr = target->boundingRect();
    syncOverlayToSceneRectAndRot(QRectF(target->pos(), lr.size()), target->rotation());
}

void CalendarScene::syncSelectionOverlayLive() {
    if (!cropEditingId_.isEmpty()) return;
    QStringList ids = selectedObjectIds();
    if (ids.isEmpty()) {
        clearSelectionOverlay();
        return;
    }
    QRectF unionRect;
    int movableCount = 0;
    QGraphicsItem* singleTarget = nullptr;
    for (const auto& id : ids) {
        auto* item = findItemById(id);
        if (!item || !(item->flags() & QGraphicsItem::ItemIsMovable)) continue;
        QRectF ir = item->sceneBoundingRect();
        unionRect = (movableCount == 0) ? ir : unionRect.united(ir);
        singleTarget = item;
        ++movableCount;
    }
    if (movableCount == 0) {
        clearSelectionOverlay();
        return;
    }
    bool wantRot = (movableCount == 1 && singleTarget != nullptr);
    bool hasRot = (rotHandle_ != nullptr && rotStem_ != nullptr);
    if (!selBox_ || handles_.size() != 8 || wantRot != hasRot) {
        updateSelectionOverlay();
        return;
    }
    if (wantRot) {
        syncOverlayToItem(singleTarget);
    } else {
        syncHandlesToRect(unionRect);
    }
}

void CalendarScene::clearSelectionOverlay() {
    clearSmartGuides();
    clearGeometryHud();
    if (selBox_) {
        removeItem(selBox_);
        delete selBox_;
        selBox_ = nullptr;
    }
    if (rotStem_) {
        removeItem(rotStem_);
        delete rotStem_;
        rotStem_ = nullptr;
    }
    if (rotHandle_) {
        removeItem(rotHandle_);
        delete rotHandle_;
        rotHandle_ = nullptr;
    }
    for (auto* h : handles_) {
        removeItem(h);
        delete h;
    }
    handles_.clear();
}

void CalendarScene::updateSelectionOverlay() {
    clearSelectionOverlay();
    if (!cropEditingId_.isEmpty()) return;

    QStringList ids = selectedObjectIds();
    if (ids.isEmpty()) return;

    QRectF unionRect;
    int movableCount = 0;
    QGraphicsItem* singleTarget = nullptr;
    for (const auto& id : ids) {
        auto* item = findItemById(id);
        if (!item || !(item->flags() & QGraphicsItem::ItemIsMovable)) continue;
        QRectF ir = item->sceneBoundingRect();
        unionRect = (movableCount == 0) ? ir : unionRect.united(ir);
        singleTarget = item;
        ++movableCount;
    }
    if (movableCount == 0) return;

    QPen boxPen(QColor("#3b82f6"), 1.5);
    boxPen.setCosmetic(true);
    selBox_ = addRect(unionRect, boxPen, Qt::NoBrush);
    selBox_->setZValue(400);
    selBox_->setAcceptedMouseButtons(Qt::NoButton);

    // Show 8 resize handles for both single and multi-select; rotate handle for single selection only
    const Qt::CursorShape cursors[8] = {
        Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor,
        Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor,
        Qt::SizeBDiagCursor, Qt::SizeHorCursor
    };
    double hs = kHandleSize;
    QPen hPen(QColor("#2563eb"), 1.5);
    hPen.setCosmetic(true);
    for (int i = 0; i < 8; ++i) {
        auto* h = addRect(-hs / 2.0, -hs / 2.0, hs, hs, hPen, QBrush(Qt::white));
        h->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        h->setZValue(401);
        h->setCursor(QCursor(cursors[i]));
        handles_.push_back(h);
    }

    if (movableCount == 1 && singleTarget) {
        // Rotation stem + circular handle above top-center
        QPen stemPen(QColor("#2563eb"), 1.2);
        stemPen.setCosmetic(true);
        rotStem_ = addLine(QLineF(), stemPen);
        rotStem_->setZValue(400);
        rotStem_->setAcceptedMouseButtons(Qt::NoButton);

        double rs = 11.0;
        QPen rotPen(Qt::white, 1.5);
        rotPen.setCosmetic(true);
        rotHandle_ = addEllipse(-rs / 2.0, -rs / 2.0, rs, rs, rotPen, QBrush(QColor("#3b82f6")));
        rotHandle_->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        rotHandle_->setZValue(402);
        rotHandle_->setCursor(QCursor(Qt::CrossCursor));
        syncOverlayToItem(singleTarget);
    } else {
        syncHandlesToRect(unionRect);
    }
}

CalendarScene::HandleId CalendarScene::hitTestHandle(const QPointF& scenePos) const {
    const double vs = currentViewScale();
    const double hitRad = 9.5 / vs;
    if (rotHandle_ && rotHandle_->isVisible()) {
        QPointF d = scenePos - rotHandle_->pos();
        if (std::hypot(d.x(), d.y()) <= hitRad * 1.35) {
            return HandleId::Rotate;
        }
    }
    // Protect the inner center core of small selected items so clicking the middle moves instead of resizing
    if (selBox_) {
        QRectF lr = selBox_->rect();
        if (lr.width() * vs < 38.0 || lr.height() * vs < 38.0) {
            double inX = std::min(lr.width() * 0.28, 7.5 / vs);
            double inY = std::min(lr.height() * 0.28, 7.5 / vs);
            QRectF moveCore = lr.adjusted(inX, inY, -inX, -inY);
            if (moveCore.width() > 1.0 && moveCore.height() > 1.0 &&
                moveCore.contains(selBox_->mapFromScene(scenePos))) {
                return HandleId::None;
            }
        }
    }
    HandleId bestId = HandleId::None;
    double bestScore = 1e18;
    for (int i = 0; i < handles_.size(); ++i) {
        if (!handles_[i]->isVisible()) continue;
        QPointF d = scenePos - handles_[i]->pos();
        if (std::abs(d.x()) <= hitRad && std::abs(d.y()) <= hitRad) {
            double dist = std::hypot(d.x(), d.y());
            bool isCorner = (i == NW || i == NE || i == SE || i == SW);
            double score = dist - (isCorner ? (1.2 / vs) : 0.0);
            if (score < bestScore) {
                bestScore = score;
                bestId = static_cast<HandleId>(i);
            }
        }
    }
    return bestId;
}

void CalendarScene::renderMonthPreview(const document::PageBoxes& boxes,
                                       const calendar::MonthGrid& month) {
    document::Document tmp;
    document::Page p;
    p.boxes = boxes;
    document::DocObject grid;
    grid.id = "preview-grid";
    grid.kind = document::ObjectKind::CalendarGrid;
    grid.bounds = {boxes.safeUm, boxes.trimBox.h / 3,
                   boxes.trimBox.w - 2 * boxes.safeUm, boxes.trimBox.h / 2};
    grid.fill = {document::ColorSpace::RGB, 0, 0, 0, 0, "", 30, 58, 138, 1.0};
    p.objects.push_back(grid);
    tmp.pages.push_back(p);
    renderPage(tmp, 0, &month, {});
}

void CalendarScene::mousePressEvent(QGraphicsSceneMouseEvent* event) {
    // Allow drag-selection of individual characters/words inside an active inline text editor
    if (auto* fi = dynamic_cast<InlineEditableTextItem*>(focusItem())) {
        if (fi->isEditing() && fi->sceneBoundingRect().adjusted(-4, -4, 4, 4).contains(event->scenePos())) {
            QGraphicsScene::mousePressEvent(event);
            return;
        }
        commitActiveInlineTextEdit();
    }

    // Handle direct on-canvas image crop/pan mode
    if (!cropEditingId_.isEmpty() && event->button() == Qt::LeftButton) {
        QGraphicsItem* cropTarget = findItemById(cropEditingId_);
        if (cropTarget && cropTarget->sceneBoundingRect().contains(event->scenePos())) {
            cropDragging_ = true;
            cropDragStartScene_ = event->scenePos();
            auto c = imageCrops_.value(cropEditingId_, {0, 0, 0, 0});
            cropStartL_ = cropCurL_ = c[0];
            cropStartT_ = cropCurT_ = c[1];
            cropStartR_ = cropCurR_ = c[2];
            cropStartB_ = cropCurB_ = c[3];
            event->accept();
            return;
        } else {
            exitCropMode();
        }
    }

    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Select && !selectedObjectId_.isEmpty()) {
        HandleId h = hitTestHandle(event->scenePos());
        if (h == HandleId::Rotate && selBox_) {
            resizeTarget_ = findItemById(selectedObjectId_);
            if (resizeTarget_) {
                rotating_ = true;
                activeHandle_ = h;
                QRectF lr = resizeTarget_->boundingRect();
                rotateCenterScene_ = resizeTarget_->mapToScene(lr.center());
                resizeStartRect_ = QRectF(resizeTarget_->pos(), lr.size());
                resizeStartRotDeg_ = objectRotations_.value(selectedObjectId_, 0.0);
                currentRotAngleDeg_ = resizeStartRotDeg_;
                dragStartScene_ = event->scenePos();
                clearHoverOverlay();
                event->accept();
                return;
            }
        }
        if (h != HandleId::None && selBox_) {
            resizing_ = true;
            activeHandle_ = h;
            int hi = static_cast<int>(h);
            resizeHandleGrabOffsetScene_ = (hi >= 0 && hi < handles_.size())
                                               ? (handles_[hi]->pos() - event->scenePos())
                                               : QPointF(0.0, 0.0);
            QStringList ids = selectedObjectIds();
            multiResizeStartRects_.clear();
            if (ids.size() > 1) {
                resizeTarget_ = nullptr;
                QRectF unionR;
                int cnt = 0;
                for (const auto& mid : ids) {
                    if (auto* it = findItemById(mid)) {
                        if (it->flags() & QGraphicsItem::ItemIsMovable) {
                            QRectF br = it->boundingRect();
                            multiResizeStartRects_.insert(mid, QRectF(it->pos(), br.size()));
                            QRectF sr = it->sceneBoundingRect();
                            unionR = (cnt == 0) ? sr : unionR.united(sr);
                            ++cnt;
                        }
                    }
                }
                resizeStartRect_ = unionR;
                resizeCurrentUnrotRect_ = unionR;
            } else {
                resizeTarget_ = findItemById(selectedObjectId_);
                resizeStartLocalSize_ = resizeTarget_ ? resizeTarget_->boundingRect().size() : QSizeF(20.0, 20.0);
                QPointF tPos = resizeTarget_ ? resizeTarget_->pos() : QPointF(0.0, 0.0);
                resizeStartRect_ = QRectF(tPos, resizeStartLocalSize_);
                resizeCurrentUnrotRect_ = resizeStartRect_;
                resizeStartCenterScene_ = QPointF(tPos.x() + resizeStartLocalSize_.width() * 0.5,
                                                  tPos.y() + resizeStartLocalSize_.height() * 0.5);
                resizeStartRotDeg_ = objectRotations_.value(selectedObjectId_, 0.0);
            }
            dragStartScene_ = event->scenePos();
            clearHoverOverlay();
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Zoom) {
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Crop) {
        QString slotId = findImageSlotAt(event->scenePos());
        if (!slotId.isEmpty()) {
            selectObjectById(slotId);
            if (imageHasAsset_.value(slotId, false)) {
                enterCropMode(slotId);
            } else {
                emit imageEditRequested(slotId);
            }
        }
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Text) {
        for (auto* it : items(event->scenePos())) {
            QGraphicsItem* cur = it;
            while (cur) {
                if (cur->data(kIsTextRole).toBool() && !cur->data(kObjIdRole).toString().isEmpty()) {
                    QString oid = cur->data(kObjIdRole).toString();
                    selectObjectById(oid);
                    if (auto* wrap = findItemById(oid)) {
                        for (auto* ch : wrap->childItems()) {
                            if (auto* ti = dynamic_cast<InlineEditableTextItem*>(ch)) {
                                QPointF sp = event->scenePos();
                                ti->startEditing(&sp);
                                break;
                            }
                        }
                    }
                    event->accept();
                    return;
                }
                cur = cur->parentItem();
            }
        }
        QString spObjId, spPart;
        QRectF spRect;
        if (hitTestCalendarSubPart(event->scenePos(), spObjId, spPart, spRect)) {
            selectObjectById(spObjId);
            activeSubPartObjId_ = spObjId;
            activeSubPartKey_ = spPart;
            updateSubPartOverlay();
            emit calendarSubPartSelected(spObjId, spPart);
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && activeTool_ != CanvasTool::Select &&
        activeTool_ != CanvasTool::Hand) {
        draggingCreate_ = true;
        dragStartScene_ = event->scenePos();
        if (!rubberBand_) {
            QPen rp(QColor("#3b82f6"), 1.2, Qt::DashLine);
            rp.setCosmetic(true);
            rubberBand_ = addRect(QRectF(dragStartScene_, QSizeF(1, 1)),
                                  rp, QBrush(QColor(59, 130, 246, 40)));
            rubberBand_->setZValue(500);
            rubberBand_->setAcceptedMouseButtons(Qt::NoButton);
        }
        return;
    }

    // Select Tool: check whether the user clicked a selectable item or empty space (for smooth marquee)
    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Select) {
        QGraphicsItem* hitSelectable = nullptr;
        for (auto* it : items(event->scenePos())) {
            QGraphicsItem* cur = it;
            while (cur && cur->data(kObjIdRole).toString().isEmpty()) {
                cur = cur->parentItem();
            }
            if (cur && (cur->flags() & QGraphicsItem::ItemIsSelectable)) {
                hitSelectable = cur;
                break;
            }
        }

        if (!hitSelectable) {
            // Smooth scene-owned marquee selection (zero inspector lag while dragging)
            bool additive = (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) != 0;
            marqueeSelecting_ = true;
            marqueeStartScene_ = event->scenePos();
            clearHoverOverlay();
            if (additive) {
                marqueeBaseIds_ = selectedObjectIds();
            } else {
                marqueeBaseIds_.clear();
                activeSubPartObjId_.clear();
                activeSubPartKey_.clear();
                clearSubPartOverlay();
                rebuilding_ = true;
                clearSelection();
                selectedObjectIds_.clear();
                selectedObjectId_.clear();
                rebuilding_ = false;
                clearSelectionOverlay();
            }
            if (!marqueeBox_) {
                QPen mp(QColor("#3b82f6"), 1.2);
                mp.setCosmetic(true);
                marqueeBox_ = addRect(QRectF(marqueeStartScene_, QSizeF(0.1, 0.1)),
                                      mp, QBrush(QColor(59, 130, 246, 32)));
                marqueeBox_->setZValue(510);
                marqueeBox_->setAcceptedMouseButtons(Qt::NoButton);
            }
            event->accept();
            return;
        }

        // Photoshop-style Shift+Click on an unselected item adds it to the current selection
        // (while Shift+Drag on an already-selected item preserves selection for axis-locked move!)
        if ((event->modifiers() & Qt::ShiftModifier) &&
            !(event->modifiers() & Qt::ControlModifier) &&
            !hitSelectable->isSelected()) {
            QString hid = hitSelectable->data(kObjIdRole).toString();
            QStringList nextIds = selectedObjectIds();
            if (!hid.isEmpty() && !nextIds.contains(hid)) {
                nextIds.push_back(hid);
                QString gid = objectGroups_.value(hid);
                if (!gid.isEmpty() && !(event->modifiers() & Qt::AltModifier)) {
                    for (auto git = objectGroups_.cbegin(); git != objectGroups_.cend(); ++git) {
                        if (git.value() == gid && !nextIds.contains(git.key())) {
                            nextIds.push_back(git.key());
                        }
                    }
                }
                selectObjectsByIds(nextIds);
            }
            // Record drag positions so Shift+Click+Drag can immediately move the expanded selection
            moveTracking_ = true;
            moveDragStartScene_ = event->scenePos();
            moveStartPositions_.clear();
            for (const auto& id : selectedObjectIds()) {
                if (auto* it = findItemById(id)) {
                    moveStartPositions_.insert(id, it->pos());
                    if (auto* mv = dynamic_cast<MovableDocItem*>(it)) {
                        mv->setDragOrigin(it->pos());
                    }
                }
            }
            event->accept();
            return;
        }
    }

    QGraphicsScene::mousePressEvent(event);

    // Record start positions for multi-select drag, Shift axis-lock, Alt clone-drag, and Calendar sub-part highlight
    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Select) {
        QStringList ids = selectedObjectIds();
        if (!ids.isEmpty()) {
            moveTracking_ = true;
            moveDragStartScene_ = event->scenePos();
            moveStartPositions_.clear();
            for (const auto& id : ids) {
                if (auto* it = findItemById(id)) {
                    moveStartPositions_.insert(id, it->pos());
                    if (auto* mv = dynamic_cast<MovableDocItem*>(it)) {
                        mv->setDragOrigin(it->pos());
                    }
                }
            }
            if (ids.size() == 1) {
                QString spObjId, spPart;
                QRectF spRect;
                if (hitTestCalendarSubPart(event->scenePos(), spObjId, spPart, spRect) && spObjId == ids.first()) {
                    activeSubPartObjId_ = spObjId;
                    activeSubPartKey_ = spPart;
                    updateSubPartOverlay();
                    emit calendarSubPartSelected(spObjId, spPart);
                } else if (!activeSubPartObjId_.isEmpty() && activeSubPartObjId_ != ids.first()) {
                    activeSubPartObjId_.clear();
                    activeSubPartKey_.clear();
                    clearSubPartOverlay();
                }
            }
            if ((event->modifiers() & Qt::AltModifier) && ids.size() == 1) {
                if (auto* it = findItemById(ids.first())) {
                    if (it->sceneBoundingRect().contains(event->scenePos())) {
                        altCloning_ = true;
                        altCloneSrcId_ = ids.first();
                        altCloneStartPos_ = it->pos();
                    }
                }
            }
        } else {
            activeSubPartObjId_.clear();
            activeSubPartKey_.clear();
            clearSubPartOverlay();
        }
    }
}

void CalendarScene::mouseMoveEvent(QGraphicsSceneMouseEvent* event) {
    if (cropDragging_ && !cropEditingId_.isEmpty()) {
        QGraphicsItem* cropTarget = findItemById(cropEditingId_);
        if (cropTarget) {
            QRectF br = cropTarget->sceneBoundingRect();
            QPointF delta = event->scenePos() - cropDragStartScene_;
            double pctX = (br.width() > 4.0) ? (delta.x() / br.width()) * 60.0 : 0.0;
            double pctY = (br.height() > 4.0) ? (delta.y() / br.height()) * 60.0 : 0.0;
            cropCurL_ = std::clamp(static_cast<int>(std::round(cropStartL_ - pctX)), 0, 45);
            cropCurR_ = std::clamp(static_cast<int>(std::round(cropStartR_ + pctX)), 0, 45);
            cropCurT_ = std::clamp(static_cast<int>(std::round(cropStartT_ - pctY)), 0, 45);
            cropCurB_ = std::clamp(static_cast<int>(std::round(cropStartB_ + pctY)), 0, 45);
            showGeometryHud(br.topLeft() + QPointF(0, -34.0 / currentViewScale()),
                            QString("Crop/Pan: drag to shift · Esc to finish  (L%1 T%2 R%3 B%4%)")
                                .arg(cropCurL_).arg(cropCurT_).arg(cropCurR_).arg(cropCurB_));
        }
        event->accept();
        return;
    }

    if (rotating_ && selBox_ && resizeTarget_) {
        QPointF vStart = dragStartScene_ - rotateCenterScene_;
        QPointF vCur = event->scenePos() - rotateCenterScene_;
        constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
        double a0 = std::atan2(vStart.y(), vStart.x()) * kRadToDeg;
        double a1 = std::atan2(vCur.y(), vCur.x()) * kRadToDeg;
        double angle = resizeStartRotDeg_ + (a1 - a0);
        while (angle > 180.0) angle -= 360.0;
        while (angle < -180.0) angle += 360.0;
        bool snapRot = (event->modifiers() & Qt::ShiftModifier) != 0;
        if (snapRot) angle = std::round(angle / 15.0) * 15.0;
        else if (!(event->modifiers() & Qt::AltModifier)) {
            double rightAngle=std::round(angle/90.0)*90.0;
            if (std::abs(angle-rightAngle)<1.5) angle=rightAngle;
        }
        currentRotAngleDeg_ = angle;
        resizeTarget_->setRotation(angle);
        syncOverlayToItem(resizeTarget_);
        showGeometryHud(event->scenePos(),
                        QString("R %1°%2").arg(angle, 0, 'f', 1).arg(snapRot ? "  [15°]" : ""));
        event->accept();
        return;
    }

    if (resizing_ && selBox_) {
        bool disableSnap = (event->modifiers() & Qt::AltModifier) != 0;
        bool shiftHeld = (event->modifiers() & Qt::ShiftModifier) != 0;
        bool ctrlHeld = (event->modifiers() & Qt::ControlModifier) != 0;
        QPointF cur = event->scenePos() + resizeHandleGrabOffsetScene_;
        if (!disableSnap && snapPx_ > 0.5) {
            cur.setX(std::round(cur.x() / snapPx_) * snapPx_);
            cur.setY(std::round(cur.y() / snapPx_) * snapPx_);
        }

        // Case A: Multi-selection proportional/box resize
        if (!multiResizeStartRects_.isEmpty() && resizeStartRect_.width() > 1.0 && resizeStartRect_.height() > 1.0) {
            constexpr double kMinMultiPx = 6.0;
            double left = resizeStartRect_.left();
            double right = resizeStartRect_.right();
            double top = resizeStartRect_.top();
            double bottom = resizeStartRect_.bottom();
            if (activeHandle_ == NW || activeHandle_ == W || activeHandle_ == SW) left = std::min(cur.x(), right - kMinMultiPx);
            if (activeHandle_ == NE || activeHandle_ == E || activeHandle_ == SE) right = std::max(cur.x(), left + kMinMultiPx);
            if (activeHandle_ == NW || activeHandle_ == N || activeHandle_ == NE) top = std::min(cur.y(), bottom - kMinMultiPx);
            if (activeHandle_ == SW || activeHandle_ == S || activeHandle_ == SE) bottom = std::max(cur.y(), top + kMinMultiPx);

            QRectF r(left, top, right - left, bottom - top);
            r = computeSmartResizeSnap(selectedObjectId_, r, activeHandle_, disableSnap);
            if (shiftHeld && resizeStartRect_.height() > 1.0 &&
                (activeHandle_ == NW || activeHandle_ == NE || activeHandle_ == SE || activeHandle_ == SW)) {
                double aspect = resizeStartRect_.width() / resizeStartRect_.height();
                double newH = std::max(kMinMultiPx, r.width() / aspect);
                if (activeHandle_ == NW || activeHandle_ == NE) r.setTop(r.bottom() - newH);
                else r.setBottom(r.top() + newH);
            }
            resizeCurrentUnrotRect_ = r;
            syncHandlesToRect(r);

            double sx = r.width() / resizeStartRect_.width();
            double sy = r.height() / resizeStartRect_.height();
            for (auto it = multiResizeStartRects_.cbegin(); it != multiResizeStartRects_.cend(); ++it) {
                if (auto* item = findItemById(it.key())) {
                    if (auto* mv = dynamic_cast<MovableDocItem*>(item)) mv->setSuppressSnap(true);
                    double relX = it.value().left() - resizeStartRect_.left();
                    double relY = it.value().top() - resizeStartRect_.top();
                    item->setTransformOriginPoint(0.0, 0.0);
                    item->setPos(r.left() + relX * sx, r.top() + relY * sy);
                    item->setTransform(QTransform::fromScale(sx, sy));
                    if (auto* mv = dynamic_cast<MovableDocItem*>(item)) mv->setSuppressSnap(false);
                }
            }
            showGeometryHud(r.bottomRight(),
                            QString("W %1 × H %2 mm%3")
                                .arg(r.width() / kPxPerMm, 0, 'f', 1)
                                .arg(r.height() / kPxPerMm, 0, 'f', 1)
                                .arg(shiftHeld ? "  [ratio]" : ""));
            event->accept();
            return;
        }

        // Case B: Single-object local-frame resize (supports 0° and any rotated angle smoothly without jumping)
        if (resizeTarget_) {
            const double w0 = std::max(1.0, resizeStartLocalSize_.width());
            const double h0 = std::max(1.0, resizeStartLocalSize_.height());
            const double rad = resizeStartRotDeg_ * (3.14159265358979323846 / 180.0);
            const double cosT = std::cos(rad);
            const double sinT = std::sin(rad);

            QPointF d = cur - resizeStartCenterScene_;
            double lx =  d.x() * cosT + d.y() * sinT;
            double ly = -d.x() * sinT + d.y() * cosT;

            constexpr double kMinPx = 4.0;
            double left = -w0 * 0.5;
            double right = w0 * 0.5;
            double top = -h0 * 0.5;
            double bottom = h0 * 0.5;

            if (activeHandle_ == NW || activeHandle_ == W || activeHandle_ == SW) left = std::min(lx, right - kMinPx);
            if (activeHandle_ == NE || activeHandle_ == E || activeHandle_ == SE) right = std::max(lx, left + kMinPx);
            if (activeHandle_ == NW || activeHandle_ == N || activeHandle_ == NE) top = std::min(ly, bottom - kMinPx);
            if (activeHandle_ == SW || activeHandle_ == S || activeHandle_ == SE) bottom = std::max(ly, top + kMinPx);

            bool isPointText = (objectTextModes_.value(selectedObjectId_) == "point");
            bool isCorner = (activeHandle_ == NW || activeHandle_ == NE || activeHandle_ == SE || activeHandle_ == SW);
            bool lockAspect = isCorner && ((isPointText || proportional_.contains(selectedObjectId_)) ? !shiftHeld : shiftHeld);

            if (std::abs(resizeStartRotDeg_) < 0.1) {
                QRectF cand(resizeStartCenterScene_.x() + left,
                            resizeStartCenterScene_.y() + top,
                            right - left,
                            bottom - top);
                cand = computeSmartResizeSnap(selectedObjectId_, cand, activeHandle_, disableSnap);
                left = cand.left() - resizeStartCenterScene_.x();
                right = cand.right() - resizeStartCenterScene_.x();
                top = cand.top() - resizeStartCenterScene_.y();
                bottom = cand.bottom() - resizeStartCenterScene_.y();
            } else {
                clearSmartGuides();
            }

            if (lockAspect && h0 > 1.0) {
                double aspect = w0 / h0;
                double curW = right - left;
                double curH = bottom - top;
                // Drive from whichever axis changed proportionally more so dragging either horizontally or vertically feels natural
                if (std::abs(curW / w0 - 1.0) >= std::abs(curH / h0 - 1.0)) {
                    double targetH = std::max(kMinPx, curW / aspect);
                    if (activeHandle_ == NW || activeHandle_ == NE) top = bottom - targetH;
                    else bottom = top + targetH;
                } else {
                    double targetW = std::max(kMinPx, curH * aspect);
                    if (activeHandle_ == NW || activeHandle_ == SW) left = right - targetW;
                    else right = left + targetW;
                }
            }

            double newW = std::max(kMinPx, right - left);
            double newH = std::max(kMinPx, bottom - top);
            double lcx = (left + right) * 0.5;
            double lcy = (top + bottom) * 0.5;
            QPointF newCenter = resizeStartCenterScene_ +
                                QPointF(lcx * cosT - lcy * sinT, lcx * sinT + lcy * cosT);
            resizeCurrentUnrotRect_ = QRectF(newCenter.x() - newW * 0.5,
                                             newCenter.y() - newH * 0.5,
                                             newW,
                                             newH);

            bool isParaReflow = (objectTextModes_.value(selectedObjectId_) == "paragraph") && !ctrlHeld;
            if (auto* mv = dynamic_cast<MovableDocItem*>(resizeTarget_)) mv->setSuppressSnap(true);
            if (isParaReflow) {
                if (auto* mv = dynamic_cast<MovableDocItem*>(resizeTarget_)) {
                    mv->setRect(0.0, 0.0, newW, newH);
                }
                resizeTarget_->setTransform(QTransform());
                resizeTarget_->setTransformOriginPoint(newW * 0.5, newH * 0.5);
                resizeTarget_->setRotation(resizeStartRotDeg_);
                resizeTarget_->setPos(resizeCurrentUnrotRect_.topLeft());

                double padPx = objectTextPadsMm_.value(selectedObjectId_, 0.0) * kPxPerMm;
                double innerW = std::max(8.0, newW - 2.0 * padPx);
                double innerH = std::max(6.0, newH - 2.0 * padPx);
                QString vAlign = objectTextVAligns_.value(selectedObjectId_, "middle");
                for (auto* ch : resizeTarget_->childItems()) {
                    if (auto* ti = dynamic_cast<InlineEditableTextItem*>(ch)) {
                        ti->document()->setTextWidth(innerW);
                        ti->setTextWidth(innerW);
                        double th = ti->boundingRect().height();
                        double vy = padPx;
                        if (vAlign == "middle") vy = padPx + (innerH - th) * 0.5;
                        else if (vAlign == "bottom") vy = padPx + std::max(0.0, innerH - th);
                        ti->setPos(padPx, vy);
                    }
                }
            } else {
                double sx = newW / w0;
                double sy = newH / h0;
                resizeTarget_->setTransformOriginPoint(0.0, 0.0);
                resizeTarget_->setRotation(0.0);
                QTransform xf;
                xf.translate(newW * 0.5, newH * 0.5);
                if (std::abs(resizeStartRotDeg_) > 0.05) xf.rotate(resizeStartRotDeg_);
                xf.scale(sx, sy);
                xf.translate(-w0 * 0.5, -h0 * 0.5);
                resizeTarget_->setTransform(xf);
                resizeTarget_->setPos(resizeCurrentUnrotRect_.topLeft());
            }
            if (auto* mv = dynamic_cast<MovableDocItem*>(resizeTarget_)) mv->setSuppressSnap(false);

            syncOverlayToSceneRectAndRot(resizeCurrentUnrotRect_, resizeStartRotDeg_);
            showGeometryHud(handles_[static_cast<int>(activeHandle_)]->pos(),
                            QString("W %1 × H %2 mm%3")
                                .arg(newW / kPxPerMm, 0, 'f', 1)
                                .arg(newH / kPxPerMm, 0, 'f', 1)
                                .arg(lockAspect ? "  [ratio]" : ""));
            event->accept();
            return;
        }
    }

    if (marqueeSelecting_ && marqueeBox_) {
        QRectF mr = QRectF(marqueeStartScene_, event->scenePos()).normalized();
        marqueeBox_->setRect(mr);

        QSet<QString> nextSet;
        for (const auto& bid : marqueeBaseIds_) nextSet.insert(bid);
        if (mr.width() > 2.0 || mr.height() > 2.0) {
            bool bypassGroup = (event->modifiers() & (Qt::AltModifier | Qt::ControlModifier)) != 0;
            for (auto* it : items(mr, Qt::IntersectsItemShape)) {
                QGraphicsItem* cur = it;
                while (cur && cur->data(kObjIdRole).toString().isEmpty()) {
                    cur = cur->parentItem();
                }
                if (!cur || !(cur->flags() & QGraphicsItem::ItemIsSelectable) ||
                    !(cur->flags() & QGraphicsItem::ItemIsMovable)) {
                    continue;
                }
                QString oid = cur->data(kObjIdRole).toString();
                if (oid.isEmpty()) continue;
                nextSet.insert(oid);
                if (!bypassGroup) {
                    QString gid = objectGroups_.value(oid);
                    if (!gid.isEmpty()) {
                        for (auto git = objectGroups_.cbegin(); git != objectGroups_.cend(); ++git) {
                            if (git.value() == gid) nextSet.insert(git.key());
                        }
                    }
                }
            }
        }
        rebuilding_ = true;
        for (auto it = itemById_.cbegin(); it != itemById_.cend(); ++it) {
            QGraphicsItem* item = it.value();
            if (!item || !(item->flags() & QGraphicsItem::ItemIsSelectable)) continue;
            bool want = nextSet.contains(it.key());
            if (item->isSelected() != want) item->setSelected(want);
        }
        rebuilding_ = false;
        event->accept();
        return;
    }

    if (draggingCreate_ && rubberBand_) {
        QRectF r = QRectF(dragStartScene_, event->scenePos()).normalized();
        rubberBand_->setRect(r);
        showGeometryHud(r.bottomRight(),
                        QString("W %1 × H %2 mm")
                            .arg(r.width() / kPxPerMm, 0, 'f', 1)
                            .arg(r.height() / kPxPerMm, 0, 'f', 1));
        return;
    }

    QGraphicsScene::mouseMoveEvent(event);

    if (moveTracking_) {
        syncSelectionOverlayLive();
        if (!activeSubPartObjId_.isEmpty()) updateSubPartOverlay();
    }
}

void CalendarScene::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    if (marqueeSelecting_) {
        marqueeSelecting_ = false;
        if (marqueeBox_) {
            removeItem(marqueeBox_);
            delete marqueeBox_;
            marqueeBox_ = nullptr;
        }
        selectedObjectIds_.clear();
        for (auto* it : selectedItems()) {
            QString oid = it->data(kObjIdRole).toString();
            if (!oid.isEmpty() && !selectedObjectIds_.contains(oid)) {
                selectedObjectIds_.push_back(oid);
            }
        }
        selectedObjectId_ = selectedObjectIds_.isEmpty() ? QString() : selectedObjectIds_.first();
        updateSelectionOverlay();
        emit objectSelected(selectedObjectId_);
        event->accept();
        return;
    }

    if (cropDragging_) {
        cropDragging_ = false;
        if (cropCurL_ != cropStartL_ || cropCurT_ != cropStartT_ ||
            cropCurR_ != cropStartR_ || cropCurB_ != cropStartB_) {
            imageCrops_.insert(cropEditingId_, {cropCurL_, cropCurT_, cropCurR_, cropCurB_});
            emit imageCropChanged(cropEditingId_, cropCurL_, cropCurT_, cropCurR_, cropCurB_);
        }
        event->accept();
        return;
    }

    if (rotating_) {
        rotating_ = false;
        activeHandle_ = HandleId::None;
        resizeTarget_ = nullptr;
        clearSmartGuides();
        clearGeometryHud();
        if (!selectedObjectId_.isEmpty() && std::abs(currentRotAngleDeg_ - resizeStartRotDeg_) > 0.05) {
            objectRotations_.insert(selectedObjectId_, currentRotAngleDeg_);
            emit objectRotated(selectedObjectId_, currentRotAngleDeg_);
        }
        event->accept();
        return;
    }

    if (resizing_ && selBox_) {
        QRectF r = resizeCurrentUnrotRect_.normalized();
        resizing_ = false;
        activeHandle_ = HandleId::None;
        clearSmartGuides();
        clearGeometryHud();
        if (!multiResizeStartRects_.isEmpty() && resizeStartRect_.width() > 1.0 && resizeStartRect_.height() > 1.0) {
            double sx = r.width() / resizeStartRect_.width();
            double sy = r.height() / resizeStartRect_.height();
            double scaleFactor = std::sqrt(std::max(0.01, sx * sy));
            QStringList ids;
            QList<QRectF> newBoundsMm;
            for (auto it = multiResizeStartRects_.cbegin(); it != multiResizeStartRects_.cend(); ++it) {
                if (auto* item = findItemById(it.key())) {
                    item->setTransform(QTransform());
                    item->setTransformOriginPoint(item->boundingRect().width() * 0.5,
                                                  item->boundingRect().height() * 0.5);
                }
                double relX = it.value().left() - resizeStartRect_.left();
                double relY = it.value().top() - resizeStartRect_.top();
                double nx = r.left() + relX * sx;
                double ny = r.top() + relY * sy;
                double nw = std::max(2.0, it.value().width() * sx);
                double nh = std::max(2.0, it.value().height() * sy);
                ids.push_back(it.key());
                newBoundsMm.push_back(QRectF(nx / kPxPerMm, ny / kPxPerMm, nw / kPxPerMm, nh / kPxPerMm));
            }
            multiResizeStartRects_.clear();
            emit objectsResized(ids, newBoundsMm, scaleFactor);
            event->accept();
            return;
        }
        if (resizeTarget_) {
            resizeTarget_->setTransform(QTransform());
            resizeTarget_ = nullptr;
        }
        if (!selectedObjectId_.isEmpty() && r.width() >= 1.0 && r.height() >= 1.0) {
            emit objectResized(
                selectedObjectId_,
                document::mmToUm(r.x() / kPxPerMm),
                document::mmToUm(r.y() / kPxPerMm),
                document::mmToUm(r.width() / kPxPerMm),
                document::mmToUm(r.height() / kPxPerMm)
            );
        }
        event->accept();
        return;
    }
    if (draggingCreate_) {
        draggingCreate_ = false;
        clearGeometryHud();
        QRectF r = QRectF(dragStartScene_, event->scenePos()).normalized();
        if (rubberBand_) {
            removeItem(rubberBand_);
            delete rubberBand_;
            rubberBand_ = nullptr;
        }
        if (activeTool_ == CanvasTool::Text) {
            lastTextCreateWasPoint_ = (r.width() < 12 && r.height() < 10);
            if (r.width() < 12) r.setWidth(90.0 * kPxPerMm);
            if (r.height() < 10) r.setHeight(14.0 * kPxPerMm);
        } else {
            if (r.width() < 10) r.setWidth(120);
            if (r.height() < 10) r.setHeight(50);
        }

        int64_t xUm = document::mmToUm(r.x() / kPxPerMm);
        int64_t yUm = document::mmToUm(r.y() / kPxPerMm);
        int64_t wUm = document::mmToUm(r.width() / kPxPerMm);
        int64_t hUm = document::mmToUm(r.height() / kPxPerMm);
        emit createObjectRequested(static_cast<int>(activeTool_), xUm, yUm, wUm, hUm);
        return;
    }

    QGraphicsScene::mouseReleaseEvent(event);

    if (moveTracking_) {
        moveTracking_ = false;
        for (auto it = moveStartPositions_.begin(); it != moveStartPositions_.end(); ++it) {
            if (auto* mv = dynamic_cast<MovableDocItem*>(findItemById(it.key()))) {
                mv->clearDragOrigin();
            }
        }

        if (altCloning_ && !altCloneSrcId_.isEmpty()) {
            altCloning_ = false;
            auto* item = findItemById(altCloneSrcId_);
            if (item && std::hypot(item->pos().x() - altCloneStartPos_.x(),
                                   item->pos().y() - altCloneStartPos_.y()) > 1.5) {
                QPointF dropPos = item->pos();
                if (auto* mv = dynamic_cast<MovableDocItem*>(item)) mv->setSuppressSnap(true);
                item->setPos(altCloneStartPos_);
                if (auto* mv = dynamic_cast<MovableDocItem*>(item)) mv->setSuppressSnap(false);
                clearSmartGuides();
                clearGeometryHud();
                syncSelectionOverlayLive();
                emit objectClonedTo(altCloneSrcId_,
                                    document::mmToUm(dropPos.x() / kPxPerMm),
                                    document::mmToUm(dropPos.y() / kPxPerMm));
                return;
            }
        }
        altCloning_ = false;

        QStringList movedIds;
        QList<QPointF> movedMm;
        for (auto it = moveStartPositions_.begin(); it != moveStartPositions_.end(); ++it) {
            if (auto* item = findItemById(it.key())) {
                if (std::hypot(item->pos().x() - it.value().x(),
                               item->pos().y() - it.value().y()) > 0.25) {
                    movedIds.push_back(it.key());
                    movedMm.push_back(QPointF(item->pos().x() / kPxPerMm, item->pos().y() / kPxPerMm));
                }
            }
        }
        moveStartPositions_.clear();
        clearSmartGuides();
        clearGeometryHud();

        if (movedIds.size() > 1) {
            emit objectsMoved(movedIds, movedMm);
        } else if (movedIds.size() == 1) {
            emit objectMoved(movedIds.first(),
                             document::mmToUm(movedMm.first().x()),
                             document::mmToUm(movedMm.first().y()));
        }
    } else {
        clearSmartGuides();
        clearGeometryHud();
    }
    syncSelectionOverlayLive();
}

QStringList CalendarScene::selectedObjectIds() const {
    QStringList out;
    for (auto* item : selectedItems()) {
        QString oid = item->data(kObjIdRole).toString();
        if (!oid.isEmpty() && !out.contains(oid)) out.push_back(oid);
    }
    if (out.isEmpty() && !selectedObjectId_.isEmpty()) {
        out.push_back(selectedObjectId_);
    }
    return out;
}

void CalendarScene::contextMenuEvent(QGraphicsSceneContextMenuEvent* event) {
    QGraphicsItem* hit = itemAt(event->scenePos(), QTransform());
    while (hit && hit->data(kObjIdRole).toString().isEmpty()) {
        hit = hit->parentItem();
    }
    if (hit) {
        QString oid = hit->data(kObjIdRole).toString();
        selectedObjectId_ = oid;
        updateSelectionOverlay();
        emit objectSelected(oid);
        emit objectContextMenuRequested(oid, event->screenPos());
        event->accept();
        return;
    }
    QGraphicsScene::contextMenuEvent(event);
}

QString CalendarScene::findImageSlotAt(const QPointF& scenePos) const {
    QGraphicsItem* bestItem = nullptr;
    double bestZ = -1e9;
    for (auto* it : items(scenePos)) {
        QGraphicsItem* cur = it;
        while (cur) {
            if (cur->data(kIsImageSlotRole).toBool() && !cur->data(kObjIdRole).toString().isEmpty()) {
                if (cur->zValue() >= bestZ) {
                    bestZ = cur->zValue();
                    bestItem = cur;
                }
                break;
            }
            cur = cur->parentItem();
        }
    }
    return bestItem ? bestItem->data(kObjIdRole).toString() : QString();
}

void CalendarScene::highlightDropTarget(const QString& objectId) {
    if (objectId.isEmpty()) {
        clearDropTargetHighlight();
        return;
    }
    if (dropTargetId_ == objectId && dropTargetBox_) return;
    QGraphicsItem* target = findItemById(objectId);
    if (!target) {
        clearDropTargetHighlight();
        return;
    }
    dropTargetId_ = objectId;
    QRectF r = target->sceneBoundingRect();
    if (!dropTargetBox_) {
        dropTargetBox_ = new QGraphicsRectItem();
        QPen p(QColor("#10b981"), 2.5, Qt::DashLine);
        p.setCosmetic(true);
        dropTargetBox_->setPen(p);
        dropTargetBox_->setBrush(QColor(16, 185, 129, 34));
        dropTargetBox_->setZValue(980);
        dropTargetBox_->setAcceptedMouseButtons(Qt::NoButton);
        addItem(dropTargetBox_);
    }
    dropTargetBox_->setRect(r);
    dropTargetBox_->show();

    if (!dropTargetLbl_) {
        dropTargetLbl_ = new QGraphicsSimpleTextItem("Drop to Replace Photo");
        dropTargetLbl_->setBrush(QColor("#064e3b"));
        QFont f; f.setPixelSize(11); f.setBold(true);
        dropTargetLbl_->setFont(f);
        dropTargetLbl_->setZValue(981);
        dropTargetLbl_->setAcceptedMouseButtons(Qt::NoButton);
        addItem(dropTargetLbl_);
    }
    QRectF br = dropTargetLbl_->boundingRect();
    dropTargetLbl_->setPos(r.center().x() - br.width() * 0.5, r.center().y() - br.height() * 0.5);
    dropTargetLbl_->show();
}

void CalendarScene::clearDropTargetHighlight() {
    dropTargetId_.clear();
    if (dropTargetBox_) dropTargetBox_->hide();
    if (dropTargetLbl_) dropTargetLbl_->hide();
}

void CalendarScene::selectAllObjects() {
    clearSelection();
    selectedObjectIds_.clear();
    QString firstId;
    for (auto it = itemById_.cbegin(); it != itemById_.cend(); ++it) {
        QGraphicsItem* item = it.value();
        if (item && (item->flags() & QGraphicsItem::ItemIsSelectable) &&
            (item->flags() & QGraphicsItem::ItemIsMovable)) {
            item->setSelected(true);
            selectedObjectIds_.push_back(it.key());
            if (firstId.isEmpty()) firstId = it.key();
        }
    }
    selectedObjectId_ = firstId;
    updateSelectionOverlay();
    emit objectSelected(firstId);
}

bool CalendarScene::enterCropModeForSelected() {
    if (selectedObjectId_.isEmpty()) return false;
    if (!imageHasAsset_.value(selectedObjectId_, false)) return false;
    enterCropMode(selectedObjectId_);
    return true;
}

void CalendarScene::setTypingMode(int mode) {
    if (mode<0 || mode>3 || mode==typingMode_) return;
    if (auto* text=dynamic_cast<InlineEditableTextItem*>(focusItem())) text->finishWord();
    typingMode_=mode;
    emit typingModeChanged(mode);
}

bool CalendarScene::beginInlineTextEdit(const QString& objectId, int selStart, int selLen) {
    QGraphicsItem* wrap = findItemById(objectId);
    if (!wrap) return false;
    for (auto* child : wrap->childItems()) {
        if (auto* ti = dynamic_cast<InlineEditableTextItem*>(child)) {
            if (ti->property("dateProtected").toBool()) return false;
            ti->startEditing(nullptr, selStart, selLen);
            return true;
        }
    }
    return false;
}

bool CalendarScene::activeInlineSelection(QString& objectIdOut, int& selStartOut, int& selLenOut, QString& liveTextOut) const {
    if (auto* fi = dynamic_cast<InlineEditableTextItem*>(focusItem())) {
        if (fi->activeSelection(selStartOut, selLenOut, liveTextOut)) {
            objectIdOut = selectedObjectId_;
            return true;
        }
    }
    for (auto* item : items()) {
        if (auto* ti = dynamic_cast<InlineEditableTextItem*>(item)) {
            if (ti->activeSelection(selStartOut, selLenOut, liveTextOut)) {
                objectIdOut = selectedObjectId_;
                return true;
            }
        }
    }
    return false;
}

QString CalendarScene::commitActiveInlineTextEdit() {
    if (auto* fi = dynamic_cast<InlineEditableTextItem*>(focusItem())) {
        return fi->commitEditing();
    }
    for (auto* item : items()) {
        if (auto* ti = dynamic_cast<InlineEditableTextItem*>(item)) {
            if (ti->isEditing()) return ti->commitEditing();
        }
    }
    return QString();
}

void CalendarScene::setActiveSubPart(const QString& objectId, const QString& subPartKey) {
    activeSubPartObjId_ = objectId;
    activeSubPartKey_ = subPartKey;
    updateSubPartOverlay();
}

bool CalendarScene::hitTestCalendarSubPart(const QPointF& scenePos,
                                           QString& outObjId,
                                           QString& outPart,
                                           QRectF& outSceneRect) const {
    int bestPrio = -1;
    QString bestObjId;
    QString bestPart;
    QRectF bestRect;
    for (auto* it : items(scenePos)) {
        QVariant partVar = it->data(kSubPartRole);
        if (!partVar.isValid()) continue;
        int prio = it->data(kSubPartPrioRole).toInt();
        QGraphicsItem* root = it->parentItem();
        while (root && root->data(kObjIdRole).toString().isEmpty()) {
            root = root->parentItem();
        }
        if (!root) continue;
        if (prio > bestPrio) {
            bestPrio = prio;
            bestObjId = root->data(kObjIdRole).toString();
            bestPart = partVar.toString();
            QRectF lr = it->data(kSubPartRectRole).toRectF();
            bestRect = root->mapRectToScene(lr);
        }
    }
    if (bestPrio >= 0 && !bestPart.isEmpty()) {
        outObjId = bestObjId;
        outPart = bestPart;
        outSceneRect = bestRect;
        return true;
    }
    return false;
}

void CalendarScene::clearSubPartOverlay() {
    if (subPartBox_) {
        removeItem(subPartBox_);
        delete subPartBox_;
        subPartBox_ = nullptr;
    }
    if (subPartBadgeBg_) {
        removeItem(subPartBadgeBg_);
        delete subPartBadgeBg_;
        subPartBadgeBg_ = nullptr;
        subPartBadgeTxt_ = nullptr;
    } else if (subPartBadgeTxt_) {
        removeItem(subPartBadgeTxt_);
        delete subPartBadgeTxt_;
        subPartBadgeTxt_ = nullptr;
    }
}

void CalendarScene::updateSubPartOverlay() {
    clearSubPartOverlay();
    if (activeSubPartObjId_.isEmpty() || activeSubPartKey_.isEmpty()) return;
    if (selectedObjectId_ != activeSubPartObjId_) return;
    QGraphicsItem* root = findItemById(activeSubPartObjId_);
    if (!root) return;

    QRectF bestRect;
    int bestPrio = -1;
    QRectF unionRect;
    for (auto* child : root->childItems()) {
        if (child->data(kSubPartRole).toString() == activeSubPartKey_) {
            QRectF lr = child->data(kSubPartRectRole).toRectF();
            if (!lr.isValid()) continue;
            QRectF sr = root->mapRectToScene(lr);
            int prio = child->data(kSubPartPrioRole).toInt();
            if (activeSubPartKey_ == "thaban" || activeSubPartKey_ == "holidayCell") {
                // Show bounding rect around the first matching label so screen stays clean
                if (prio >= bestPrio && (bestRect.isNull() || sr.top() < bestRect.top() ||
                                         (std::abs(sr.top() - bestRect.top()) < 2.0 && sr.left() < bestRect.left()))) {
                    bestPrio = prio;
                    bestRect = sr;
                }
            } else {
                unionRect = unionRect.isNull() ? sr : unionRect.united(sr);
            }
        }
    }
    QRectF target = !unionRect.isNull() ? unionRect : bestRect;
    if (target.isNull() || !target.isValid()) return;

    QPen spPen(QColor("#06b6d4"), 1.6, Qt::DashLine);
    spPen.setCosmetic(true);
    subPartBox_ = addRect(target.adjusted(-1.5, -1.5, 1.5, 1.5), spPen, QBrush(QColor(6, 182, 212, 20)));
    subPartBox_->setZValue(405);
    subPartBox_->setAcceptedMouseButtons(Qt::NoButton);

    QString badge = "Text: " + subPartDisplayName(activeSubPartKey_);
    QPen bp(QColor("#0891b2"), 1.0);
    bp.setCosmetic(true);
    subPartBadgeBg_ = addRect(QRectF(), bp, QBrush(QColor("#0f172a")));
    subPartBadgeBg_->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
    subPartBadgeBg_->setZValue(406);
    subPartBadgeBg_->setAcceptedMouseButtons(Qt::NoButton);
    subPartBadgeTxt_ = new QGraphicsSimpleTextItem(badge, subPartBadgeBg_);
    subPartBadgeTxt_->setBrush(QColor("#67e8f9"));
    QFont bf("Noto Sans");
    bf.setPixelSize(10);
    bf.setBold(true);
    subPartBadgeTxt_->setFont(bf);
    QRectF tb = subPartBadgeTxt_->boundingRect();
    subPartBadgeTxt_->setPos(5.0, 2.0);
    subPartBadgeBg_->setRect(0.0, 0.0, tb.width() + 10.0, tb.height() + 4.0);
    subPartBadgeBg_->setPos(target.left(), target.top() - (tb.height() + 8.0) / currentViewScale());
}

} // namespace omega::canvas
