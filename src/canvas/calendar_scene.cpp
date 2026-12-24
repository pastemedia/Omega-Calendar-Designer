#include "canvas/calendar_scene.hpp"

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
#include <QSvgRenderer>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextOption>
#include <algorithm>
#include <cmath>

namespace omega::canvas {
namespace {

constexpr int kObjIdRole = 0x1001;
constexpr int kIsImageSlotRole = 0x1002;
constexpr int kIsTextRole = 0x1003;
constexpr double kHandleSize = 9.0;

QColor toQColor(const document::Color& c) {
    return QColor(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(c)));
}

bool buildShapePath(QPainterPath& sp, double w, double h, const std::string& variant) {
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
    InlineEditableTextItem(const QString& objId, const QString& text, QGraphicsItem* parent,
                           std::function<void(const QString&, const QString&)> onCommitted)
        : QGraphicsTextItem(text, parent), objId_(objId), onCommitted_(std::move(onCommitted)) {
        setFlag(QGraphicsItem::ItemIsFocusable, true);
    }

    void startEditing() {
        editing_ = true;
        originalText_ = toPlainText();
        setTextInteractionFlags(Qt::TextEditorInteraction);
        setFocus(Qt::MouseFocusReason);
        QTextCursor cur = textCursor();
        cur.select(QTextCursor::Document);
        setTextCursor(cur);
    }

protected:
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        startEditing();
        event->accept();
    }

    void focusOutEvent(QFocusEvent* event) override {
        QGraphicsTextItem::focusOutEvent(event);
        if (editing_) {
            editing_ = false;
            setTextInteractionFlags(Qt::NoTextInteraction);
            QString updated = toPlainText();
            if (updated != originalText_ && onCommitted_) {
                onCommitted_(objId_, updated);
            }
        }
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (editing_ && event->key() == Qt::Key_Escape) {
            setPlainText(originalText_);
            clearFocus();
            event->accept();
            return;
        }
        QGraphicsTextItem::keyPressEvent(event);
    }

private:
    QString objId_;
    QString originalText_;
    bool editing_ = false;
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
    std::function<QPointF(const QString&, const QRectF&, bool)> onSnapMove_;
    std::function<void(const QString&)> onDoubleClick_;
    std::function<void(const QString&, bool)> onHover_;
};

} // namespace

CalendarScene::CalendarScene(QObject* parent) : QGraphicsScene(parent) {
    setBackgroundBrush(QColor("#23262e"));
    connect(this, &QGraphicsScene::selectionChanged, this, [this]() {
        if (rebuilding_) return;
        auto sel = selectedItems();
        if (sel.isEmpty()) {
            selectedObjectId_.clear();
        } else {
            selectedObjectId_ = sel.first()->data(kObjIdRole).toString();
        }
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
};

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

    auto* hdr = new QGraphicsRectItem(ox, oy, ow, headerH, wrap);
    hdr->setBrush(accent);
    hdr->setPen(Qt::NoPen);

    double badgeW = style.monthBadge ? std::max(headerH * 1.15, std::min(ow * 0.16, 40.0)) : 0.0;
    if (style.monthBadge) {
        auto* bRect = new QGraphicsRectItem(ox, oy, badgeW, headerH, wrap);
        bRect->setBrush(QColor(0, 0, 0, 56));
        bRect->setPen(Qt::NoPen);
        auto* bLbl = new QGraphicsSimpleTextItem(QString("%1").arg(month.month, 2, 10, QChar('0')), wrap);
        QFont bf = typography::TextShaper::makeBilingualFont("Noto Sans", std::max(6.5, headerH * 0.54), true);
        bLbl->setFont(bf);
        bLbl->setBrush(Qt::white);
        bLbl->setPos(ox + (badgeW - bLbl->boundingRect().width()) * 0.5,
                     oy + (headerH - bLbl->boundingRect().height()) * 0.5);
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
    QFont mf = typography::TextShaper::makeBilingualFont("Noto Sans", std::max(style.isMini ? 7.0 : 11.0, headerH * 0.56), true);
    auto* mLbl = new QGraphicsSimpleTextItem(hdrMain, wrap);
    mLbl->setFont(mf);
    mLbl->setBrush(Qt::white);
    mLbl->setPos(ox + badgeW + (style.isMini ? 4.0 : 8.0),
                 oy + (headerH - mLbl->boundingRect().height()) * 0.5);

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
        QFont sfBase = typography::TextShaper::makeBilingualFont(
            useMtei ? "Noto Sans Meetei Mayek" : "Noto Sans Bengali",
            std::max(8.0, headerH * 0.34), false);
        double maxRightW = std::max(30.0, ow - badgeW - mLbl->boundingRect().width() - 26.0);
        QFont sf = typography::TextShaper::fitFontToWidth(secMonth, sfBase, maxRightW, 7.0);
        auto* secLbl = new QGraphicsSimpleTextItem(secMonth, wrap);
        secLbl->setFont(sf);
        secLbl->setBrush(QColor(255, 255, 255, 235));
        secLbl->setPos(ox + ow - secLbl->boundingRect().width() - 10,
                       oy + (headerH - secLbl->boundingRect().height()) * 0.5);
    }

    QColor wdBg = style.weekdayBg.isEmpty() ? QColor("#f1f5f9") : QColor(style.weekdayBg);
    if (!wdBg.isValid()) wdBg = QColor("#f1f5f9");
    auto* dBar = new QGraphicsRectItem(ox, oy + headerH, ow, dowH, wrap);
    dBar->setBrush(wdBg);
    dBar->setPen(Qt::NoPen);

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
    for (int c = 0; c < 7; ++c) {
        int wd = (startDow + c) % 7;
        bool isSun = (wd == 0);
        if (isSun && hasSunBg) {
            auto* sr = new QGraphicsRectItem(ox + weekColW + c * cellW, oy + headerH, cellW, dowH, wrap);
            sr->setBrush(sunBg);
            sr->setPen(Qt::NoPen);
        }
        std::string wk = "weekday." + std::to_string(wd) + ".short";
        QString wText = QString::fromStdString(opts.primaryDict.lookup(wk, kWNames[wd]));
        QFont wf = typography::TextShaper::makeBilingualFont(
            "Noto Sans", std::max(style.isMini ? 4.8 : 7.0, dowH * (opts.bilingualWeekdays ? 0.36 : 0.48)), true);
        auto* wt = new QGraphicsSimpleTextItem(wText, wrap);
        wt->setFont(wf);
        wt->setBrush((isSun && hasSunBg) ? Qt::white : (isSun ? QColor("#c00000") : QColor("#1e293b")));
        if (opts.bilingualWeekdays && !style.isMini) {
            wt->setPos(ox + weekColW + c * cellW + (cellW - wt->boundingRect().width()) * 0.5,
                       oy + headerH + (dowH * 0.48 - wt->boundingRect().height()) * 0.5);
            QString sText = QString::fromUtf8(useMtei ? kMteiDow[wd] : kBengDow[wd]);
            QFont sfBase = typography::TextShaper::makeBilingualFont(
                useMtei ? "Noto Sans Meetei Mayek" : "Noto Sans Bengali",
                std::max(6.0, std::min(dowH * 0.30, cellW * 0.16)), false);
            QFont sf = typography::TextShaper::fitFontToWidth(sText, sfBase, std::max(10.0, cellW - 4.0), 5.5);
            auto* st = new QGraphicsSimpleTextItem(sText, wrap);
            st->setFont(sf);
            st->setBrush((isSun && hasSunBg) ? Qt::white : (isSun ? QColor("#b91c1c") : QColor("#334155")));
            st->setPos(ox + weekColW + c * cellW + (cellW - st->boundingRect().width()) * 0.5,
                       oy + headerH + dowH * 0.48 + (dowH * 0.50 - st->boundingRect().height()) * 0.5);
        } else {
            wt->setPos(ox + weekColW + c * cellW + (cellW - wt->boundingRect().width()) * 0.5,
                       oy + headerH + (dowH - wt->boundingRect().height()) * 0.5);
        }
    }

    QPen cellPen(QColor("#cbd5e1"), style.isMini ? 0.4 : 0.6);
    for (const auto& cell : month.cells) {
        double cx = ox + weekColW + cell.col * cellW;
        double cy = bodyY + cell.row * cellH;
        int wd = calendar::weekdaySundayZero(cell.date);
        bool isSun = (wd == 0);
        bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

        auto* cr = new QGraphicsRectItem(cx, cy, cellW, cellH, wrap);
        cr->setPen(cellPen);
        if (cell.isContext) cr->setBrush(QColor("#f8fafc"));
        else if (hasHol) cr->setBrush(QColor("#fef2f2"));
        else if (isSun) cr->setBrush(QColor("#fff7ed"));
        else cr->setBrush(Qt::white);

        std::string numStr = localization::formatInt(cell.date.day, opts.numeralScript);
        auto* nt = new QGraphicsSimpleTextItem(QString::fromStdString(numStr), wrap);
        QFont nf;
        nf.setPixelSize(std::max(style.isMini ? 5 : 8,
                                 static_cast<int>(std::min(cellH * (style.isMini ? 0.52 : 0.42),
                                                           cellW * (style.isMini ? 0.40 : 0.34)))));
        nf.setBold(!cell.isContext);
        nt->setFont(nf);
        nt->setBrush(cell.isContext ? QColor("#94a3b8")
                                    : ((isSun || hasHol) ? QColor("#b91c1c") : QColor("#0f172a")));
        if (style.isMini) {
            nt->setPos(cx + (cellW - nt->boundingRect().width()) * 0.5,
                       cy + (cellH - nt->boundingRect().height()) * 0.5);
        } else {
            nt->setPos(cx + 3, cy + 1);
        }

        if (opts.showThaban && !cell.thaban.empty() && !cell.isContext) {
            const auto& te = cell.thaban[0];
            if (!style.isMini) {
                std::string tl;
                if (opts.thabanScript == localization::LocaleId::MniMtei && !te.displayMtei.empty()) tl = te.displayMtei;
                else if (opts.thabanScript == localization::LocaleId::MniBeng && !te.displayBeng.empty()) tl = te.displayBeng;
                else tl = !te.rawLabel.empty() ? te.rawLabel : (!te.displayMtei.empty() ? te.displayMtei : te.displayBeng);

                auto* tt = new QGraphicsSimpleTextItem(QString::fromStdString(tl), wrap);
                QFont tf("Noto Sans Meetei Mayek");
                if (opts.thabanScript == localization::LocaleId::MniBeng) tf.setFamily("Noto Sans Bengali");
                else if (opts.thabanScript == localization::LocaleId::En) tf.setFamily("Sans Serif");
                tf.setPixelSize(std::max(6, static_cast<int>(cellH * 0.145)));
                tt->setFont(tf);
                tt->setBrush(QColor("#475569"));
                double yOff = hasHol ? (cellH - tt->boundingRect().height() - 10) : (cellH - tt->boundingRect().height() - 1);
                tt->setPos(cx + cellW - tt->boundingRect().width() - 2, cy + yOff);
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
            auto* ht = new QGraphicsSimpleTextItem(QString::fromStdString(hName).left(14), wrap);
            QFont hf; hf.setPixelSize(std::max(6, static_cast<int>(cellH * 0.14))); hf.setBold(true);
            ht->setFont(hf);
            ht->setBrush(QColor(cell.holidays[0].color.empty()
                                    ? "#c00000"
                                    : QString::fromStdString(cell.holidays[0].color)));
            ht->setPos(cx + 2, cy + cellH - ht->boundingRect().height() - 1);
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
    selBox_ = nullptr;
    hoverBox_ = nullptr;
    hoveredObjectId_.clear();
    dropTargetBox_ = nullptr;
    dropTargetLbl_ = nullptr;
    dropTargetId_.clear();
    rotStem_ = nullptr;
    rotHandle_ = nullptr;
    cropBox_ = nullptr;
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
    moveStartPositions_.clear();
    moveTracking_ = false;
    altCloning_ = false;
    cropDragging_ = false;
    handles_.clear();
    activeHandle_ = HandleId::None;
    resizing_ = false;
    rotating_ = false;
    snapPx_ = opts.snapMm * kPxPerMm;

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

    // Bleed sheet (paper background)
    auto* paper = addRect(opts.showBleed ? -bleed : 0,
                          opts.showBleed ? -bleed : 0,
                          opts.showBleed ? (w + 2 * bleed) : w,
                          opts.showBleed ? (h + 2 * bleed) : h,
                          QPen(opts.showBleed ? QColor("#ef4444") : QColor("#111111"), 1.0,
                               opts.showBleed ? Qt::DashLine : Qt::SolidLine),
                          QBrush(Qt::white));
    paper->setZValue(-50);

    // Optional snap grid & layout guides overlay
    if (opts.showGrid && opts.gridStepMm >= 1.0) {
        QPen gp(QColor(100, 116, 139, 55), 0.5);
        double step = opts.gridStepMm * kPxPerMm;
        for (double gx = 0; gx <= w; gx += step) addLine(gx, 0, gx, h, gp)->setZValue(-10);
        for (double gy = 0; gy <= h; gy += step) addLine(0, gy, w, gy, gp)->setZValue(-10);
    }
    if (opts.guideColumns > 1) {
        double innerW = w - 2 * safe;
        double gutter = opts.guideGutterMm * kPxPerMm;
        double colW = (innerW - gutter * (opts.guideColumns - 1)) / opts.guideColumns;
        QPen cp(QColor(6, 182, 212, 175), 0.9, Qt::DashLine);
        for (int c = 0; c < opts.guideColumns; ++c) {
            double cx = safe + c * (colW + gutter);
            addRect(cx, safe, colW, h - 2 * safe, cp, QBrush(QColor(6, 182, 212, 14)))->setZValue(198);
        }
    }
    if (opts.guideRows > 1) {
        double innerH = h - 2 * safe;
        double gutter = opts.guideGutterMm * kPxPerMm;
        double rowH = (innerH - gutter * (opts.guideRows - 1)) / opts.guideRows;
        QPen rp(QColor(6, 182, 212, 175), 0.9, Qt::DashLine);
        for (int r = 0; r < opts.guideRows; ++r) {
            double ry = safe + r * (rowH + gutter);
            addLine(safe, ry, w - safe, ry, rp)->setZValue(198);
            addLine(safe, ry + rowH, w - safe, ry + rowH, rp)->setZValue(198);
        }
    }
    if (opts.showCenterGuides) {
        QPen mp(QColor(236, 72, 153, 180), 0.9, Qt::DashDotLine);
        addLine(w / 2.0, 0, w / 2.0, h, mp)->setZValue(199);
        addLine(0, h / 2.0, w, h / 2.0, mp)->setZValue(199);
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
        if (rebuilding_ || resizing_ || rotating_ || moveTracking_) return;
        if (entered) updateHoverOverlay(id);
        else if (hoveredObjectId_ == id) clearHoverOverlay();
    };

    for (const auto* obj : sorted) {
        if (obj->kind == document::ObjectKind::FinishingMark && !opts.showBinding) continue;

        double ox = document::umToMm(obj->bounds.x) * kPxPerMm;
        double oy = document::umToMm(obj->bounds.y) * kPxPerMm;
        double ow = std::max(8.0, document::umToMm(obj->bounds.w) * kPxPerMm);
        double oh = std::max(8.0, document::umToMm(obj->bounds.h) * kPxPerMm);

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
        }
        auto* wrap = new MovableDocItem(idStr, obj->locked, snapPx_, onSnapMove, onDbl, onHover);
        wrap->setData(kIsImageSlotRole, obj->kind == document::ObjectKind::Image);
        wrap->setData(kIsTextRole, obj->kind == document::ObjectKind::Text ||
                                   obj->kind == document::ObjectKind::VariableText);
        wrap->setRect(0, 0, ow, oh);
        wrap->setPos(ox, oy);
        wrap->setZValue(obj->zOrder);
        wrap->setOpacity(obj->opacity);

        double rotDeg = 0.0;
        if (auto itR = obj->metadata.find("rotationDeg"); itR != obj->metadata.end() && !itR->second.empty()) {
            try { rotDeg = std::stod(itR->second); } catch (...) {}
        }
        objectRotations_.insert(idStr, rotDeg);
        wrap->setTransformOriginPoint(ow * 0.5, oh * 0.5);
        if (std::abs(rotDeg) > 0.05) {
            wrap->setRotation(rotDeg);
        }
        addItem(wrap);
        itemById_.insert(idStr, wrap);

        if (idStr == selectedObjectId_) {
            wrap->setSelected(true);
            QPen selPen(QColor("#3b82f6"), 1.2, Qt::DashLine);
            selPen.setCosmetic(true);
            wrap->setPen(selPen);
        }

        switch (obj->kind) {
            case document::ObjectKind::Rect: {
                std::string sv = sceneMetaStr(*obj, "shapeVariant");
                QPen rPen = obj->stroke ? QPen(toQColor(*obj->stroke),
                                               std::max(0.8, document::umToMm(obj->strokeWidthUm) * kPxPerMm))
                                        : Qt::NoPen;
                QPainterPath sp;
                if (!sv.empty() && buildShapePath(sp, ow, oh, sv)) {
                    auto* pItem = new QGraphicsPathItem(sp, wrap);
                    pItem->setBrush(toQColor(obj->fill));
                    pItem->setPen(rPen);
                } else {
                    double radPx = sceneMetaDouble(*obj, "cornerRadiusMm", 0.0) * kPxPerMm;
                    if (radPx > 0.5) {
                        QPainterPath rp;
                        rp.addRoundedRect(0, 0, ow, oh, radPx, radPx);
                        auto* pItem = new QGraphicsPathItem(rp, wrap);
                        pItem->setBrush(toQColor(obj->fill));
                        pItem->setPen(rPen);
                    } else {
                        auto* r = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                        r->setBrush(toQColor(obj->fill));
                        r->setPen(rPen);
                    }
                }
                break;
            }
            case document::ObjectKind::Ellipse: {
                auto* e = new QGraphicsEllipseItem(0, 0, ow, oh, wrap);
                e->setBrush(toQColor(obj->fill));
                e->setPen(obj->stroke ? QPen(toQColor(*obj->stroke),
                                             std::max(0.8, document::umToMm(obj->strokeWidthUm) * kPxPerMm))
                                      : Qt::NoPen);
                break;
            }
            case document::ObjectKind::Text:
            case document::ObjectKind::VariableText: {
                auto metaGet = [&](const std::string& k, const std::string& def) {
                    auto itM = obj->metadata.find(k);
                    return (itM != obj->metadata.end() && !itM->second.empty()) ? itM->second : def;
                };
                bool isBold = (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name") ||
                              metaGet("fontBold", "0") == "1";
                bool isItalic = metaGet("fontItalic", "0") == "1";
                double tracking = 0.0;
                try { tracking = std::stod(metaGet("letterSpacing", "0")); } catch (...) {}
                double fontSizePt = 0.0;
                try { fontSizePt = std::stod(metaGet("fontSizePt", "0")); } catch (...) {}
                double pxSize = (fontSizePt > 0.0)
                                    ? std::max(6.0, fontSizePt * (25.4 / 72.0) * kPxPerMm)
                                    : std::max(10.0, oh * 0.56);
                QFont f = typography::TextShaper::makeBilingualFont(
                    QString::fromStdString(obj->fontFamily),
                    pxSize,
                    isBold,
                    isItalic,
                    tracking
                );
                std::string alignStr = metaGet("textAlign", "left");
                std::string shadowHex = metaGet("textShadowColor", "");
                double shadowOffMm = sceneMetaDouble(*obj, "textShadowOffsetMm", 0.0);
                if (!shadowHex.empty() && shadowOffMm > 0.05) {
                    double offPx = shadowOffMm * kPxPerMm;
                    auto* sh = new QGraphicsTextItem(QString::fromStdString(obj->text), wrap);
                    sh->setFont(f);
                    sh->setDefaultTextColor(QColor(QString::fromStdString(shadowHex)));
                    sh->setTextWidth(ow);
                    QTextOption sopt = sh->document()->defaultTextOption();
                    if (alignStr == "center") sopt.setAlignment(Qt::AlignHCenter);
                    else if (alignStr == "right") sopt.setAlignment(Qt::AlignRight);
                    else sopt.setAlignment(Qt::AlignLeft);
                    sh->document()->setDefaultTextOption(sopt);
                    sh->setPos(offPx, offPx);
                    sh->setAcceptedMouseButtons(Qt::NoButton);
                    sh->setZValue(-1.0);
                }

                auto* t = new InlineEditableTextItem(
                    idStr, QString::fromStdString(obj->text), wrap,
                    [this](const QString& oid, const QString& updated) {
                        emit objectTextEdited(oid, updated);
                    });
                t->setDefaultTextColor(toQColor(obj->fill));
                t->setFont(f);
                t->setTextWidth(ow);
                QTextOption topt = t->document()->defaultTextOption();
                if (alignStr == "center") topt.setAlignment(Qt::AlignHCenter);
                else if (alignStr == "right") topt.setAlignment(Qt::AlignRight);
                else topt.setAlignment(Qt::AlignLeft);
                t->document()->setDefaultTextOption(topt);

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
                    bool gray = (metaStr("grayscale", "0") == "1");
                    std::string gMode = metaStr("gradientMask", "none");
                    double gStr = std::clamp(metaDouble("gradientStrength", 100.0), 0.0, 100.0);

                    int tw = std::max(1, static_cast<int>(ow));
                    int th = std::max(1, static_cast<int>(oh));
                    QString cacheKey = QString("%1|%2x%3|%4,%5,%6,%7|%8,%9,%10|%11:%12|%13")
                        .arg(QString::fromStdString(obj->assetPath)).arg(tw).arg(th)
                        .arg(cL).arg(cT).arg(cR).arg(cB)
                        .arg(rawBright).arg(contrast).arg(gray ? 1 : 0)
                        .arg(QString::fromStdString(gMode)).arg(gStr)
                        .arg(QString::fromStdString(metaStr("clipShape", "rect")));

                    auto cached = imageCache_.find(cacheKey);
                    if (cached != imageCache_.end()) {
                        auto* pix = new QGraphicsPixmapItem(cached.value(), wrap);
                        pix->setPos(0, 0);
                        drewImg = true;
                    } else {
                        QString decKey = QString::fromStdString(obj->assetPath) + "|" + QString::number(it->second.size());
                        QImage img;
                        auto decIt = decodedImageCache_.find(decKey);
                        if (decIt != decodedImageCache_.end()) {
                            img = decIt.value();
                        } else {
                            img.loadFromData(reinterpret_cast<const uchar*>(it->second.data()),
                                             static_cast<int>(it->second.size()));
                            if (!img.isNull()) {
                                if (decodedImageCache_.size() >= 16) decodedImageCache_.clear();
                                decodedImageCache_.insert(decKey, img);
                            }
                        }
                        if (!img.isNull()) {
                            // 1. Non-destructive crop (%)
                            int sx = static_cast<int>(img.width() * (cL / 100.0));
                            int sy = static_cast<int>(img.height() * (cT / 100.0));
                            int sw = std::max(1, static_cast<int>(img.width() * (1.0 - (cL + cR) / 100.0)));
                            int sh = std::max(1, static_cast<int>(img.height() * (1.0 - (cT + cB) / 100.0)));
                            img = img.copy(sx, sy, sw, sh);

                            // 2. Scale to fit target box
                            img = img.scaled(tw, th, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
                                      .convertToFormat(QImage::Format_ARGB32);

                            if (img.width() > tw || img.height() > th) {
                                int oxCrop = std::max(0, (img.width() - tw) / 2);
                                int oyCrop = std::max(0, (img.height() - th) / 2);
                                img = img.copy(oxCrop, oyCrop, std::min(img.width(), tw), std::min(img.height(), th));
                            }

                            // 3. Brightness, Contrast, Grayscale (256-entry LUT)
                            double bright = rawBright * 2.55;
                            double cFactor = (259.0 * (contrast + 255.0)) / (255.0 * (259.0 - contrast));
                            if (std::abs(bright) > 0.5 || std::abs(contrast) > 0.5 || gray) {
                                uint8_t lut[256];
                                for (int i = 0; i < 256; ++i) {
                                    int v = static_cast<int>(cFactor * (i + bright - 128.0) + 128.0);
                                    lut[i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
                                }
                                for (int py = 0; py < img.height(); ++py) {
                                    QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(py));
                                    for (int px = 0; px < img.width(); ++px) {
                                        int r = lut[qRed(line[px])];
                                        int g = lut[qGreen(line[px])];
                                        int b = lut[qBlue(line[px])];
                                        if (gray) {
                                            int luma = static_cast<int>(0.299 * r + 0.587 * g + 0.114 * b);
                                            r = g = b = luma;
                                        }
                                        line[px] = qRgba(r, g, b, qAlpha(line[px]));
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
                            if (imageCache_.size() >= 64) imageCache_.clear();
                            imageCache_.insert(cacheKey, pm);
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

                if (lStyle == "inline") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#f8fafc"));
                    box->setPen(QPen(QColor("#cbd5e1"), 0.7));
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
                    QFont sf; sf.setPixelSize(std::clamp(static_cast<int>(oh * 0.40), 7, 13)); sf.setBold(true);
                    st->setFont(sf);
                    st->setBrush(QColor("#991b1b"));
                    st->setPos(6, (oh - st->boundingRect().height()) * 0.5);
                } else if (lStyle == "advisory") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#fefce8"));
                    box->setPen(QPen(accent, 1.2));
                    double pillH = std::clamp(oh * 0.14, 14.0, 24.0);
                    auto* pill = new QGraphicsRectItem(0, 0, ow, pillH, wrap);
                    pill->setBrush(accent);
                    pill->setPen(Qt::NoPen);
                    auto* title = new QGraphicsSimpleTextItem(QString::fromStdString(obj->name), wrap);
                    QFont tf; tf.setPixelSize(std::clamp(static_cast<int>(pillH * 0.50), 8, 13)); tf.setBold(true);
                    title->setFont(tf);
                    title->setBrush(Qt::white);
                    title->setPos(7, (pillH - title->boundingRect().height()) * 0.5);

                    QStringList lines = QString::fromStdString(obj->text).split('\n', Qt::SkipEmptyParts);
                    double availH = std::max(10.0, oh - pillH - 6.0);
                    double rowStep = std::clamp(availH / std::max<int>(1, lines.size() + 1), 9.0, 20.0);
                    QFont lf; lf.setPixelSize(std::clamp(static_cast<int>(rowStep * 0.50), 7, 12));
                    double ly = pillH + 5.0;
                    for (const auto& ln : lines) {
                        if (ly > oh - 8.0) break;
                        auto* li = new QGraphicsSimpleTextItem("◆ " + ln.trimmed(), wrap);
                        li->setFont(lf);
                        li->setBrush(QColor("#1e293b"));
                        li->setPos(8, ly);
                        ly += rowStep;
                    }
                } else if (lStyle == "multicolumn") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(accent);
                    box->setPen(Qt::NoPen);
                    double hdrH = std::clamp(oh * 0.16, 12.0, 20.0);
                    auto* title = new QGraphicsSimpleTextItem(QString::fromStdString(obj->name), wrap);
                    QFont tf; tf.setPixelSize(std::clamp(static_cast<int>(hdrH * 0.54), 8, 13)); tf.setBold(true);
                    title->setFont(tf);
                    title->setBrush(Qt::white);
                    title->setPos(8, (hdrH - title->boundingRect().height()) * 0.5);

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
                    QFont lf; lf.setPixelSize(std::clamp(static_cast<int>(rowStep * 0.68), 6, 10));
                    for (int idx = 0; idx < entries.size(); ++idx) {
                        int c = idx / perCol;
                        int r = idx % perCol;
                        if (c >= cols) break;
                        double ey = hdrH + 4.0 + r * rowStep;
                        if (ey > oh - 6.0) continue;
                        auto* li = new QGraphicsSimpleTextItem(entries[idx], wrap);
                        li->setFont(lf);
                        li->setBrush(QColor("#f8fafc"));
                        li->setPos(8.0 + c * colW, ey);
                    }
                } else if (lStyle == "table") {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#f8fafc"));
                    box->setPen(QPen(QColor("#cbd5e1"), 0.8));
                    auto* hdr = new QGraphicsRectItem(0, 0, ow, 18.0, wrap);
                    hdr->setBrush(accent);
                    hdr->setPen(Qt::NoPen);
                    auto* title = new QGraphicsSimpleTextItem("PUBLIC HOLIDAYS & FESTIVALS", wrap);
                    QFont tf; tf.setPixelSize(9); tf.setBold(true);
                    title->setFont(tf);
                    title->setBrush(Qt::white);
                    title->setPos(8, 3);
                    double ly = 23.0;
                    int sl = 1;
                    if (fullCalendar) {
                        for (const auto& m : fullCalendar->months) {
                            for (const auto& cell : m.cells) {
                                if (cell.isContext || cell.holidays.empty()) continue;
                                for (const auto& hEntry : cell.holidays) {
                                    if (ly > oh - 11.0) break;
                                    if (sl % 2 == 0) {
                                        auto* stripe = new QGraphicsRectItem(2, ly - 1, ow - 4, 10.5, wrap);
                                        stripe->setBrush(QColor("#eef2ff"));
                                        stripe->setPen(Qt::NoPen);
                                    }
                                    QString rowTxt = QString("%1. %2  (%3/%4)")
                                                         .arg(sl)
                                                         .arg(QString::fromStdString(hEntry.nameEn).left(26))
                                                         .arg(cell.date.day).arg(m.month);
                                    auto* line = new QGraphicsSimpleTextItem(rowTxt, wrap);
                                    QFont lf; lf.setPixelSize(8);
                                    line->setFont(lf);
                                    line->setBrush(QColor("#0f172a"));
                                    line->setPos(7, ly);
                                    ly += 10.5;
                                    ++sl;
                                }
                            }
                        }
                    }
                } else {
                    auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    box->setBrush(QColor("#f8fafc"));
                    box->setPen(QPen(QColor("#cbd5e1"), 0.8));
                    auto* title = new QGraphicsSimpleTextItem("HOLIDAYS & EVENTS", wrap);
                    QFont tf; tf.setPixelSize(9); tf.setBold(true);
                    title->setFont(tf);
                    title->setBrush(QColor("#334155"));
                    title->setPos(6, 3);
                    if (month) {
                        double ly = 19;
                        for (const auto& cell : month->cells) {
                            if (cell.isContext || cell.holidays.empty()) continue;
                            for (const auto& hEntry : cell.holidays) {
                                if (ly > oh - 12) break;
                                auto* line = new QGraphicsSimpleTextItem(
                                    QString("%1 — %2").arg(cell.date.day).arg(QString::fromStdString(hEntry.nameEn)),
                                    wrap);
                                QFont lf; lf.setPixelSize(8);
                                line->setFont(lf);
                                line->setBrush(QColor("#1e293b"));
                                line->setPos(8, ly);
                                ly += 11;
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
                break;
            }
            default:
                break;
        }
    }

    // Trim box overlay
    addRect(0, 0, w, h, QPen(QColor("#0f172a"), 1.0), Qt::NoBrush)->setZValue(200);
    // Safe zone overlay
    if (opts.showSafe && safe > 0) {
        addRect(safe, safe, w - 2 * safe, h - 2 * safe,
                QPen(QColor("#0ea5e9"), 0.9, Qt::DotLine), Qt::NoBrush)->setZValue(201);
    }
    // Fold line for desk calendars
    if (doc.productType == document::ProductType::Desk) {
        addLine(0, 12.0 * kPxPerMm, w, 12.0 * kPxPerMm,
                QPen(QColor("#0284c7"), 1.0, Qt::DashLine))->setZValue(202);
    }

    setSceneRect(-bleed - 50, -bleed - 50, w + 2 * bleed + 100, h + 2 * bleed + 100);
    rebuilding_ = false;
    updateSelectionOverlay();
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
    if (!rebuilding_ && !resizing_ && !rotating_) {
        updateSelectionOverlay();
        if (!cropEditingId_.isEmpty()) updateCropOverlay();
    }
}

void CalendarScene::selectObjectById(const QString& id) {
    rebuilding_ = true;
    clearSelection();
    selectedObjectId_ = id;
    if (auto* target = findItemById(id)) {
        if (target->flags() & QGraphicsItem::ItemIsSelectable) {
            target->setSelected(true);
        }
    }
    rebuilding_ = false;
    updateSelectionOverlay();
    emit objectSelected(selectedObjectId_);
}

void CalendarScene::clearSelectionAndModes() {
    exitCropMode();
    clearSmartGuides();
    clearGeometryHud();
    clearHoverOverlay();
    rebuilding_ = true;
    clearSelection();
    selectedObjectId_.clear();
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

    constexpr double kTol = 7.5;
    QVector<double> xs = snapXTargets_;
    QVector<double> ys = snapYTargets_;
    QVector<double> cxs = centerXTargets_;
    QVector<double> cys = centerYTargets_;

    for (auto it = itemById_.cbegin(); it != itemById_.cend(); ++it) {
        if (it.key() == movingId) continue;
        QRectF r = it.value()->sceneBoundingRect();
        xs.push_back(r.left()); xs.push_back(r.right());
        ys.push_back(r.top()); ys.push_back(r.bottom());
        cxs.push_back(r.center().x());
        cys.push_back(r.center().y());
    }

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
    constexpr double kTol = 7.0;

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
    if (handles_.size() != 8) return;
    const QPointF pts[8] = {
        {r.left(), r.top()}, {r.center().x(), r.top()}, {r.right(), r.top()},
        {r.right(), r.center().y()}, {r.right(), r.bottom()},
        {r.center().x(), r.bottom()}, {r.left(), r.bottom()}, {r.left(), r.center().y()}
    };
    for (int i = 0; i < 8; ++i) {
        handles_[i]->setPos(pts[i]);
    }
    if (rotStem_ && rotHandle_) {
        double rotOffsetScene = 24.0 / currentViewScale();
        QPointF topMid(r.center().x(), r.top());
        QPointF rotPt(r.center().x(), r.top() - rotOffsetScene);
        rotStem_->setLine(QLineF(topMid, rotPt));
        rotHandle_->setPos(rotPt);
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

    // Show resize & rotate handles for single selection; shared bounding frame for multi-select
    if (movableCount == 1 && singleTarget) {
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

        // Rotation stem + circular handle above top-center
        QPen stemPen(QColor("#2563eb"), 1.2);
        stemPen.setCosmetic(true);
        rotStem_ = addLine(QLineF(), stemPen);
        rotStem_->setZValue(400);

        double rs = 10.0;
        rotHandle_ = addEllipse(-rs / 2.0, -rs / 2.0, rs, rs, hPen, QBrush(QColor("#dbeafe")));
        rotHandle_->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        rotHandle_->setZValue(402);
        rotHandle_->setCursor(QCursor(Qt::CrossCursor));
        syncHandlesToRect(unionRect);
    }
}

CalendarScene::HandleId CalendarScene::hitTestHandle(const QPointF& scenePos) const {
    double hitRad = 8.0 / currentViewScale();
    if (rotHandle_) {
        QPointF d = scenePos - rotHandle_->pos();
        if (std::hypot(d.x(), d.y()) <= hitRad * 1.15) {
            return HandleId::Rotate;
        }
    }
    for (int i = 0; i < handles_.size(); ++i) {
        QPointF d = scenePos - handles_[i]->pos();
        if (std::abs(d.x()) <= hitRad && std::abs(d.y()) <= hitRad) {
            return static_cast<HandleId>(i);
        }
    }
    return HandleId::None;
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
            rotating_ = true;
            activeHandle_ = h;
            resizeTarget_ = findItemById(selectedObjectId_);
            resizeStartRect_ = selBox_->rect();
            resizeStartRotDeg_ = objectRotations_.value(selectedObjectId_, 0.0);
            currentRotAngleDeg_ = resizeStartRotDeg_;
            dragStartScene_ = event->scenePos();
            clearHoverOverlay();
            event->accept();
            return;
        }
        if (h != HandleId::None && selBox_) {
            resizing_ = true;
            activeHandle_ = h;
            resizeTarget_ = findItemById(selectedObjectId_);
            resizeStartRect_ = selBox_->rect();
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
                    beginInlineTextEdit(oid);
                    event->accept();
                    return;
                }
                cur = cur->parentItem();
            }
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
        }
        return;
    }

    QGraphicsScene::mousePressEvent(event);

    // Record start positions for multi-select drag, Shift axis-lock, and Alt clone-drag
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
            if ((event->modifiers() & Qt::AltModifier) && ids.size() == 1) {
                if (auto* it = findItemById(ids.first())) {
                    if (it->sceneBoundingRect().contains(event->scenePos())) {
                        altCloning_ = true;
                        altCloneSrcId_ = ids.first();
                        altCloneStartPos_ = it->pos();
                    }
                }
            }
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
        QPointF center = resizeStartRect_.center();
        QPointF vStart = dragStartScene_ - center;
        QPointF vCur = event->scenePos() - center;
        constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
        double a0 = std::atan2(vStart.y(), vStart.x()) * kRadToDeg;
        double a1 = std::atan2(vCur.y(), vCur.x()) * kRadToDeg;
        double angle = resizeStartRotDeg_ + (a1 - a0);
        while (angle > 180.0) angle -= 360.0;
        while (angle < -180.0) angle += 360.0;
        bool snapRot = (event->modifiers() & Qt::ShiftModifier) != 0;
        if (snapRot) angle = std::round(angle / 15.0) * 15.0;
        currentRotAngleDeg_ = angle;
        resizeTarget_->setRotation(angle);
        QRectF r = resizeTarget_->sceneBoundingRect();
        selBox_->setRect(r);
        syncHandlesToRect(r);
        showGeometryHud(event->scenePos(),
                        QString("R %1°%2").arg(angle, 0, 'f', 1).arg(snapRot ? "  [15°]" : ""));
        event->accept();
        return;
    }

    if (resizing_ && selBox_) {
        bool disableSnap = (event->modifiers() & Qt::AltModifier) != 0;
        bool lockAspect = (event->modifiers() & Qt::ShiftModifier) != 0;
        QPointF cur = event->scenePos();
        if (!disableSnap && snapPx_ > 0.5) {
            cur.setX(std::round(cur.x() / snapPx_) * snapPx_);
            cur.setY(std::round(cur.y() / snapPx_) * snapPx_);
        }
        QRectF r = resizeStartRect_;
        switch (activeHandle_) {
            case NW: r.setTopLeft(cur); break;
            case N:  r.setTop(cur.y()); break;
            case NE: r.setTopRight(cur); break;
            case E:  r.setRight(cur.x()); break;
            case SE: r.setBottomRight(cur); break;
            case S:  r.setBottom(cur.y()); break;
            case SW: r.setBottomLeft(cur); break;
            case W:  r.setLeft(cur.x()); break;
            default: break;
        }
        r = r.normalized();
        if (lockAspect && resizeStartRect_.height() > 1.0 &&
            (activeHandle_ == NW || activeHandle_ == NE || activeHandle_ == SE || activeHandle_ == SW)) {
            double aspect = resizeStartRect_.width() / resizeStartRect_.height();
            double newH = std::max(12.0, r.width() / aspect);
            if (activeHandle_ == NW || activeHandle_ == NE) r.setTop(r.bottom() - newH);
            else r.setBottom(r.top() + newH);
        }
        if (r.width() < 12) r.setWidth(12);
        if (r.height() < 12) r.setHeight(12);
        r = computeSmartResizeSnap(selectedObjectId_, r, activeHandle_, disableSnap);
        selBox_->setRect(r);
        syncHandlesToRect(r);

        // Live visual transform preview on the actual QGraphicsItem while dragging
        if (resizeTarget_ && resizeStartRect_.width() > 1.0 && resizeStartRect_.height() > 1.0) {
            if (auto* mv = dynamic_cast<MovableDocItem*>(resizeTarget_)) mv->setSuppressSnap(true);
            double sx = r.width() / resizeStartRect_.width();
            double sy = r.height() / resizeStartRect_.height();
            resizeTarget_->setPos(r.topLeft());
            resizeTarget_->setTransform(QTransform::fromScale(sx, sy));
            if (auto* mv = dynamic_cast<MovableDocItem*>(resizeTarget_)) mv->setSuppressSnap(false);
        }

        showGeometryHud(r.bottomRight(),
                        QString("W %1 × H %2 mm%3")
                            .arg(r.width() / kPxPerMm, 0, 'f', 1)
                            .arg(r.height() / kPxPerMm, 0, 'f', 1)
                            .arg(lockAspect ? "  [ratio]" : ""));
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
}

void CalendarScene::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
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
        QRectF r = selBox_->rect().normalized();
        resizing_ = false;
        activeHandle_ = HandleId::None;
        if (resizeTarget_) {
            resizeTarget_->setTransform(QTransform());
            resizeTarget_ = nullptr;
        }
        clearSmartGuides();
        clearGeometryHud();
        if (!selectedObjectId_.isEmpty()) {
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
        if (r.width() < 10) r.setWidth(120);
        if (r.height() < 10) r.setHeight(50);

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
    updateSelectionOverlay();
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
    QString firstId;
    for (auto it = itemById_.cbegin(); it != itemById_.cend(); ++it) {
        QGraphicsItem* item = it.value();
        if (item && (item->flags() & QGraphicsItem::ItemIsSelectable) &&
            (item->flags() & QGraphicsItem::ItemIsMovable)) {
            item->setSelected(true);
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

bool CalendarScene::beginInlineTextEdit(const QString& objectId) {
    QGraphicsItem* wrap = findItemById(objectId);
    if (!wrap) return false;
    for (auto* child : wrap->childItems()) {
        if (auto* ti = dynamic_cast<InlineEditableTextItem*>(child)) {
            ti->startEditing();
            return true;
        }
    }
    return false;
}

} // namespace omega::canvas
