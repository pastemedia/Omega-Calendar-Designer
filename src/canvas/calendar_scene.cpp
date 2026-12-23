#include "canvas/calendar_scene.hpp"

#include "export/svg_exporter.hpp"

#include <QCursor>
#include <QGraphicsEllipseItem>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsPixmapItem>
#include <QGraphicsRectItem>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsTextItem>
#include <QImage>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QSvgRenderer>
#include <QTextCursor>
#include <algorithm>
#include <cmath>

namespace omega::canvas {
namespace {

constexpr int kObjIdRole = 0x1001;
constexpr double kHandleSize = 9.0;

QColor toQColor(const document::Color& c) {
    return QColor(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(c)));
}

class InlineEditableTextItem : public QGraphicsTextItem {
public:
    InlineEditableTextItem(const QString& objId, const QString& text, QGraphicsItem* parent,
                           std::function<void(const QString&, const QString&)> onCommitted)
        : QGraphicsTextItem(text, parent), objId_(objId), onCommitted_(std::move(onCommitted)) {
        setFlag(QGraphicsItem::ItemIsFocusable, true);
    }

protected:
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        editing_ = true;
        originalText_ = toPlainText();
        setTextInteractionFlags(Qt::TextEditorInteraction);
        setFocus(Qt::MouseFocusReason);
        QTextCursor cur = textCursor();
        cur.select(QTextCursor::Document);
        setTextCursor(cur);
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
                   std::function<void(const QString&, QPointF)> onMoved)
        : objId_(id), snapPx_(snapPx), onMoved_(std::move(onMoved)) {
        setData(kObjIdRole, id);
        setFlag(QGraphicsItem::ItemIsSelectable, !locked);
        setFlag(QGraphicsItem::ItemIsMovable, !locked);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, !locked);
        setPen(Qt::NoPen);
        setBrush(Qt::NoBrush);
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override {
        if (change == ItemPositionChange && snapPx_ > 0.5) {
            QPointF p = value.toPointF();
            p.setX(std::round(p.x() / snapPx_) * snapPx_);
            p.setY(std::round(p.y() / snapPx_) * snapPx_);
            return p;
        }
        return QGraphicsRectItem::itemChange(change, value);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override {
        QPointF before = pos();
        QGraphicsRectItem::mouseReleaseEvent(event);
        if (onMoved_ && (pos() != before || (event->scenePos() != event->buttonDownScenePos(Qt::LeftButton)))) {
            onMoved_(objId_, pos());
        }
    }

private:
    QString objId_;
    double snapPx_;
    std::function<void(const QString&, QPointF)> onMoved_;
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

void CalendarScene::renderPage(
    const document::Document& doc,
    size_t pageIndex,
    const calendar::MonthGrid* month,
    const CanvasRenderOptions& opts
) {
    rebuilding_ = true;
    clear();
    rubberBand_ = nullptr;
    selBox_ = nullptr;
    handles_.clear();
    activeHandle_ = HandleId::None;
    resizing_ = false;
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

    auto onMoved = [this](const QString& id, QPointF newPosPx) {
        int64_t newXUm = document::mmToUm(newPosPx.x() / kPxPerMm);
        int64_t newYUm = document::mmToUm(newPosPx.y() / kPxPerMm);
        emit objectMoved(id, newXUm, newYUm);
    };

    for (const auto* obj : sorted) {
        if (obj->kind == document::ObjectKind::FinishingMark && !opts.showBinding) continue;

        double ox = document::umToMm(obj->bounds.x) * kPxPerMm;
        double oy = document::umToMm(obj->bounds.y) * kPxPerMm;
        double ow = std::max(8.0, document::umToMm(obj->bounds.w) * kPxPerMm);
        double oh = std::max(8.0, document::umToMm(obj->bounds.h) * kPxPerMm);

        QString idStr = QString::fromStdString(obj->id);
        auto* wrap = new MovableDocItem(idStr, obj->locked, snapPx_, onMoved);
        wrap->setRect(0, 0, ow, oh);
        wrap->setPos(ox, oy);
        wrap->setZValue(obj->zOrder);
        wrap->setOpacity(obj->opacity);
        addItem(wrap);

        if (idStr == selectedObjectId_) {
            wrap->setSelected(true);
            wrap->setPen(QPen(QColor("#3b82f6"), 1.6, Qt::DashLine));
        }

        switch (obj->kind) {
            case document::ObjectKind::Rect: {
                auto* r = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                r->setBrush(toQColor(obj->fill));
                r->setPen(obj->stroke ? QPen(toQColor(*obj->stroke),
                                             std::max(0.8, document::umToMm(obj->strokeWidthUm) * kPxPerMm))
                                      : Qt::NoPen);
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
                auto* t = new InlineEditableTextItem(
                    idStr, QString::fromStdString(obj->text), wrap,
                    [this](const QString& oid, const QString& updated) {
                        emit objectTextEdited(oid, updated);
                    });
                t->setDefaultTextColor(toQColor(obj->fill));
                QFont f(obj->fontFamily.empty() ? "Sans Serif" : QString::fromStdString(obj->fontFamily));
                f.setPixelSize(std::max(10, static_cast<int>(oh * 0.56)));
                if (obj->kind == document::ObjectKind::VariableText && obj->variableKey == "company_name") {
                    f.setBold(true);
                }
                t->setFont(f);
                t->setTextWidth(ow);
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
                    QString cacheKey = QString("%1|%2x%3|%4,%5,%6,%7|%8,%9,%10|%11:%12")
                        .arg(QString::fromStdString(obj->assetPath)).arg(tw).arg(th)
                        .arg(cL).arg(cT).arg(cR).arg(cB)
                        .arg(rawBright).arg(contrast).arg(gray ? 1 : 0)
                        .arg(QString::fromStdString(gMode)).arg(gStr);

                    auto cached = imageCache_.find(cacheKey);
                    if (cached != imageCache_.end()) {
                        auto* pix = new QGraphicsPixmapItem(cached.value(), wrap);
                        pix->setPos(0, 0);
                        drewImg = true;
                    } else {
                        QImage img;
                        img.loadFromData(reinterpret_cast<const uchar*>(it->second.data()),
                                         static_cast<int>(it->second.size()));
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

                            // 3. Brightness, Contrast, Grayscale
                            double bright = rawBright * 2.55;
                            double cFactor = (259.0 * (contrast + 255.0)) / (255.0 * (259.0 - contrast));
                            if (std::abs(bright) > 0.5 || std::abs(contrast) > 0.5 || gray) {
                                for (int py = 0; py < img.height(); ++py) {
                                    QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(py));
                                    for (int px = 0; px < img.width(); ++px) {
                                        int r = static_cast<int>(cFactor * (qRed(line[px]) + bright - 128.0) + 128.0);
                                        int g = static_cast<int>(cFactor * (qGreen(line[px]) + bright - 128.0) + 128.0);
                                        int b = static_cast<int>(cFactor * (qBlue(line[px]) + bright - 128.0) + 128.0);
                                        r = std::clamp(r, 0, 255);
                                        g = std::clamp(g, 0, 255);
                                        b = std::clamp(b, 0, 255);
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

                            QPixmap pm = QPixmap::fromImage(img);
                            if (imageCache_.size() >= 64) imageCache_.clear();
                            imageCache_.insert(cacheKey, pm);
                            auto* pix = new QGraphicsPixmapItem(pm, wrap);
                            pix->setPos(0, 0);
                            drewImg = true;
                        }
                    }
                }
                if (!drewImg) {
                    auto* ph = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                    ph->setBrush(QColor("#e2e8f0"));
                    ph->setPen(QPen(QColor("#94a3b8"), 1.0, Qt::DashLine));
                    auto* lbl = new QGraphicsTextItem(
                        QString::fromStdString(obj->name.empty() ? "Drop / Insert Image" : obj->name), wrap);
                    lbl->setDefaultTextColor(QColor("#64748b"));
                    QFont f; f.setPixelSize(std::clamp(static_cast<int>(oh * 0.08), 11, 20));
                    lbl->setFont(f);
                    lbl->setPos((ow - lbl->boundingRect().width()) / 2.0,
                                (oh - lbl->boundingRect().height()) / 2.0);
                }
                break;
            }
            case document::ObjectKind::CalendarGrid: {
                if (!month) break;
                QColor accent = toQColor(obj->fill);
                double headerH = std::max(18.0, oh * 0.14);
                double dowH = std::max(opts.bilingualWeekdays ? 20.0 : 14.0,
                                       oh * (opts.bilingualWeekdays ? 0.12 : 0.09));
                double bodyY = headerH + dowH;
                double bodyH = oh - bodyY;
                double weekColW = opts.showIsoWeeks ? ow * 0.08 : 0.0;
                double cellW = (ow - weekColW) / 7.0;
                double cellH = bodyH / static_cast<double>(std::max(1, month->rows));

                auto* hdr = new QGraphicsRectItem(0, 0, ow, headerH, wrap);
                hdr->setBrush(accent);
                hdr->setPen(Qt::NoPen);

                static constexpr const char* kMNames[12] = {
                    "January","February","March","April","May","June",
                    "July","August","September","October","November","December"
                };
                std::string mKey = "month." + std::to_string(month->month);
                std::string mTxt = opts.primaryDict.lookup(
                    mKey, (month->month >= 1 && month->month <= 12) ? kMNames[month->month - 1] : "Month");
                std::string yTxt = localization::formatInt(month->year, opts.numeralScript);

                auto* mLbl = new QGraphicsTextItem(QString::fromStdString(mTxt + " " + yTxt), wrap);
                QFont mf; mf.setPixelSize(std::max(11, static_cast<int>(headerH * 0.55))); mf.setBold(true);
                mLbl->setFont(mf);
                mLbl->setDefaultTextColor(Qt::white);
                mLbl->setPos(8, (headerH - mLbl->boundingRect().height()) / 2.0);

                auto* dBar = new QGraphicsRectItem(0, headerH, ow, dowH, wrap);
                dBar->setBrush(QColor("#f1f5f9"));
                dBar->setPen(Qt::NoPen);

                static constexpr const char* kWNames[7] = {"SUN","MON","TUE","WED","THU","FRI","SAT"};
                static constexpr const char* kBengDow[7] = {
                    "নোংমাইজিং", "নিংথৌকাবা", "লৈপাকপোকপা", "য়ুমশকৈশা", "শগোলশেল", "ইরাই", "থাংজ"
                };
                static constexpr const char* kMteiDow[7] = {
                    "ꯅꯣꯡꯃꯥꯏꯖꯤꯡ", "ꯅꯤꯡꯊꯧꯀꯥꯕ", "ꯂꯩꯄꯥꯛꯄꯣꯛꯄ", "ꯌꯨꯝꯁꯀꯩꯁ", "ꯁꯒꯣꯜꯁꯦꯜ", "ꯏꯔꯥꯏ", "ꯊꯥꯡꯖ"
                };
                int startDow = static_cast<int>(month->firstWeekday);
                for (int c = 0; c < 7; ++c) {
                    int wd = (startDow + c) % 7;
                    std::string wk = "weekday." + std::to_string(wd) + ".short";
                    auto* wt = new QGraphicsTextItem(
                        QString::fromStdString(opts.primaryDict.lookup(wk, kWNames[wd])), wrap);
                    QFont wf;
                    wf.setPixelSize(std::max(7, static_cast<int>(dowH * (opts.bilingualWeekdays ? 0.36 : 0.48))));
                    wf.setBold(true);
                    wt->setFont(wf);
                    wt->setDefaultTextColor(wd == 0 ? QColor("#c00000") : QColor("#1e293b"));
                    if (opts.bilingualWeekdays) {
                        wt->setPos(weekColW + c * cellW + (cellW - wt->boundingRect().width()) / 2.0,
                                   headerH + 0.5);
                        bool useMtei = (opts.secondaryWeekdayLocale == localization::LocaleId::MniMtei);
                        auto* st = new QGraphicsTextItem(
                            QString::fromUtf8(useMtei ? kMteiDow[wd] : kBengDow[wd]), wrap);
                        QFont sf(useMtei ? "Noto Sans Meetei Mayek" : "Noto Sans Bengali");
                        sf.setPixelSize(std::max(6, static_cast<int>(std::min(dowH * 0.28, cellW * 0.14))));
                        st->setFont(sf);
                        st->setDefaultTextColor(wd == 0 ? QColor("#b91c1c") : QColor("#334155"));
                        st->setPos(weekColW + c * cellW + (cellW - st->boundingRect().width()) / 2.0,
                                   headerH + dowH * 0.45);
                    } else {
                        wt->setPos(weekColW + c * cellW + (cellW - wt->boundingRect().width()) / 2.0,
                                   headerH + (dowH - wt->boundingRect().height()) / 2.0);
                    }
                }

                for (const auto& cell : month->cells) {
                    double cx = weekColW + cell.col * cellW;
                    double cy = bodyY + cell.row * cellH;
                    int wd = calendar::weekdaySundayZero(cell.date);
                    bool isSun = (wd == 0);
                    bool hasHol = opts.showHolidays && !cell.holidays.empty() && !cell.isContext;

                    auto* cr = new QGraphicsRectItem(cx, cy, cellW, cellH, wrap);
                    cr->setPen(QPen(QColor("#cbd5e1"), 0.6));
                    if (cell.isContext) cr->setBrush(QColor("#f8fafc"));
                    else if (hasHol) cr->setBrush(QColor("#fef2f2"));
                    else if (isSun) cr->setBrush(QColor("#fff7ed"));
                    else cr->setBrush(Qt::white);

                    std::string numStr = localization::formatInt(cell.date.day, opts.numeralScript);
                    auto* nt = new QGraphicsTextItem(QString::fromStdString(numStr), wrap);
                    QFont nf;
                    nf.setPixelSize(std::max(8, static_cast<int>(std::min(cellH * 0.42, cellW * 0.34))));
                    nf.setBold(!cell.isContext);
                    nt->setFont(nf);
                    nt->setDefaultTextColor(cell.isContext ? QColor("#94a3b8")
                                                           : ((isSun || hasHol) ? QColor("#b91c1c") : QColor("#0f172a")));
                    nt->setPos(cx + 3, cy + 1);

                    if (opts.showThaban && !cell.thaban.empty() && !cell.isContext) {
                        const auto& te = cell.thaban[0];
                        std::string tl;
                        if (opts.thabanScript == localization::LocaleId::MniMtei && !te.displayMtei.empty()) tl = te.displayMtei;
                        else if (opts.thabanScript == localization::LocaleId::MniBeng && !te.displayBeng.empty()) tl = te.displayBeng;
                        else tl = !te.rawLabel.empty() ? te.rawLabel : (!te.displayMtei.empty() ? te.displayMtei : te.displayBeng);

                        auto* tt = new QGraphicsTextItem(QString::fromStdString(tl), wrap);
                        QFont tf("Noto Sans Meetei Mayek");
                        if (opts.thabanScript == localization::LocaleId::MniBeng) tf.setFamily("Noto Sans Bengali");
                        else if (opts.thabanScript == localization::LocaleId::En) tf.setFamily("Sans Serif");
                        tf.setPixelSize(std::max(6, static_cast<int>(cellH * 0.145)));
                        tt->setFont(tf);
                        tt->setDefaultTextColor(QColor("#475569"));
                        double yOff = hasHol ? (cellH - tt->boundingRect().height() - 10) : (cellH - tt->boundingRect().height() - 1);
                        tt->setPos(cx + cellW - tt->boundingRect().width() - 2, cy + yOff);

                        if (!te.phase.empty()) {
                            bool isFull = te.phase.find("Purnima") != std::string::npos || te.phase.find("Full") != std::string::npos;
                            bool isNew = te.phase.find("Thashi") != std::string::npos || te.phase.find("New") != std::string::npos;
                            bool isEkadashi = te.phase.find("Ekadashi") != std::string::npos;
                            if (isFull || isNew) {
                                auto* md = new QGraphicsEllipseItem(cx + cellW - 9, cy + 4, 6.5, 6.5, wrap);
                                md->setBrush(isNew ? QColor("#0f172a") : QColor("#ffffff"));
                                md->setPen(QPen(QColor("#0f172a"), 0.9));
                            } else if (isEkadashi) {
                                QPainterPath cp;
                                double ex = cx + cellW - 7.0;
                                double ey = cy + 7.5;
                                cp.moveTo(ex - 4.0, ey);
                                cp.quadTo(ex, ey - 4.5, ex + 4.0, ey);
                                cp.quadTo(ex, ey - 1.3, ex - 4.0, ey);
                                cp.closeSubpath();
                                auto* ek = new QGraphicsPathItem(cp, wrap);
                                ek->setBrush(QColor("#0f766e"));
                                ek->setPen(Qt::NoPen);
                            }
                        }
                    }
                    if (hasHol) {
                        std::string hName = !cell.holidays[0].nameEn.empty()
                                                ? cell.holidays[0].nameEn
                                                : cell.holidays[0].nameHi;
                        auto* ht = new QGraphicsTextItem(QString::fromStdString(hName).left(14), wrap);
                        QFont hf; hf.setPixelSize(std::max(6, static_cast<int>(cellH * 0.14))); hf.setBold(true);
                        ht->setFont(hf);
                        ht->setDefaultTextColor(QColor(cell.holidays[0].color.empty()
                                                           ? "#c00000"
                                                           : QString::fromStdString(cell.holidays[0].color)));
                        ht->setPos(cx + 2, cy + cellH - ht->boundingRect().height() - 1);
                    }
                }
                break;
            }
            case document::ObjectKind::Legend: {
                auto* box = new QGraphicsRectItem(0, 0, ow, oh, wrap);
                box->setBrush(QColor("#f8fafc"));
                box->setPen(QPen(QColor("#cbd5e1"), 0.8));
                auto* title = new QGraphicsTextItem("HOLIDAYS & EVENTS", wrap);
                QFont tf; tf.setPixelSize(9); tf.setBold(true);
                title->setFont(tf);
                title->setDefaultTextColor(QColor("#334155"));
                title->setPos(6, 3);
                if (month) {
                    double ly = 19;
                    for (const auto& cell : month->cells) {
                        if (cell.isContext || cell.holidays.empty()) continue;
                        for (const auto& hEntry : cell.holidays) {
                            if (ly > oh - 12) break;
                            auto* line = new QGraphicsTextItem(
                                QString("%1 — %2").arg(cell.date.day).arg(QString::fromStdString(hEntry.nameEn)),
                                wrap);
                            QFont lf; lf.setPixelSize(8);
                            line->setFont(lf);
                            line->setDefaultTextColor(QColor("#1e293b"));
                            line->setPos(8, ly);
                            ly += 11;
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
}

void CalendarScene::clearSelectionOverlay() {
    if (selBox_) {
        removeItem(selBox_);
        delete selBox_;
        selBox_ = nullptr;
    }
    for (auto* h : handles_) {
        removeItem(h);
        delete h;
    }
    handles_.clear();
}

void CalendarScene::updateSelectionOverlay() {
    clearSelectionOverlay();
    if (selectedObjectId_.isEmpty()) return;

    QGraphicsItem* target = nullptr;
    for (auto* item : items()) {
        if (item->data(kObjIdRole).toString() == selectedObjectId_) {
            target = item;
            break;
        }
    }
    if (!target || !(target->flags() & QGraphicsItem::ItemIsMovable)) return;

    QRectF r = target->sceneBoundingRect();
    selBox_ = addRect(r, QPen(QColor("#3b82f6"), 1.6), Qt::NoBrush);
    selBox_->setZValue(400);

    const QPointF pts[8] = {
        {r.left(), r.top()}, {r.center().x(), r.top()}, {r.right(), r.top()},
        {r.right(), r.center().y()}, {r.right(), r.bottom()},
        {r.center().x(), r.bottom()}, {r.left(), r.bottom()}, {r.left(), r.center().y()}
    };
    const Qt::CursorShape cursors[8] = {
        Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor,
        Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor,
        Qt::SizeBDiagCursor, Qt::SizeHorCursor
    };

    double hs = kHandleSize;
    for (int i = 0; i < 8; ++i) {
        auto* h = addRect(pts[i].x() - hs / 2.0, pts[i].y() - hs / 2.0, hs, hs,
                          QPen(QColor("#2563eb"), 1.4), QBrush(Qt::white));
        h->setZValue(401);
        h->setCursor(QCursor(cursors[i]));
        handles_.push_back(h);
    }
}

CalendarScene::HandleId CalendarScene::hitTestHandle(const QPointF& scenePos) const {
    for (int i = 0; i < handles_.size(); ++i) {
        if (handles_[i]->sceneBoundingRect().adjusted(-4, -4, 4, 4).contains(scenePos)) {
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
    if (event->button() == Qt::LeftButton && activeTool_ == CanvasTool::Select && !selectedObjectId_.isEmpty()) {
        HandleId h = hitTestHandle(event->scenePos());
        if (h != HandleId::None && selBox_) {
            resizing_ = true;
            activeHandle_ = h;
            resizeStartRect_ = selBox_->rect();
            dragStartScene_ = event->scenePos();
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && activeTool_ != CanvasTool::Select &&
        activeTool_ != CanvasTool::Hand) {
        draggingCreate_ = true;
        dragStartScene_ = event->scenePos();
        if (!rubberBand_) {
            rubberBand_ = addRect(QRectF(dragStartScene_, QSizeF(1, 1)),
                                  QPen(QColor("#3b82f6"), 1.2, Qt::DashLine),
                                  QBrush(QColor(59, 130, 246, 40)));
            rubberBand_->setZValue(500);
        }
        return;
    }
    QGraphicsScene::mousePressEvent(event);
}

void CalendarScene::mouseMoveEvent(QGraphicsSceneMouseEvent* event) {
    if (resizing_ && selBox_) {
        QPointF cur = event->scenePos();
        if (snapPx_ > 0.5) {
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
        if (r.width() < 12) r.setWidth(12);
        if (r.height() < 12) r.setHeight(12);
        selBox_->setRect(r);
        event->accept();
        return;
    }
    if (draggingCreate_ && rubberBand_) {
        QRectF r = QRectF(dragStartScene_, event->scenePos()).normalized();
        rubberBand_->setRect(r);
        return;
    }
    QGraphicsScene::mouseMoveEvent(event);
}

void CalendarScene::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    if (resizing_ && selBox_) {
        QRectF r = selBox_->rect().normalized();
        resizing_ = false;
        activeHandle_ = HandleId::None;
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
    updateSelectionOverlay();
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

} // namespace omega::canvas
