#include "canvas/rulers.hpp"

#include "canvas/calendar_scene.hpp"

#include <QGraphicsView>
#include <QPainter>
#include <cmath>

namespace omega::canvas {

RulerWidget::RulerWidget(Orientation orientation, QGraphicsView* view, QWidget* parent)
    : QWidget(parent), orientation_(orientation), view_(view) {
    if (orientation_ == Orientation::Horizontal) setFixedHeight(22);
    else setFixedWidth(24);
}

void RulerWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), QColor("#151820"));
    p.setPen(QColor("#2c3240"));
    if (orientation_ == Orientation::Horizontal) {
        p.drawLine(0, height() - 1, width(), height() - 1);
    } else {
        p.drawLine(width() - 1, 0, width() - 1, height());
    }

    if (!view_) return;

    double scale = view_->transform().m11();
    double pxPerMm = CalendarScene::kPxPerMm * scale;
    if (pxPerMm <= 0.01) return;

    // Choose readable tick step in mm based on current zoom level
    double majorStepMm = 10.0;
    if (pxPerMm < 0.8) majorStepMm = 100.0;
    else if (pxPerMm < 1.6) majorStepMm = 50.0;
    else if (pxPerMm < 3.0) majorStepMm = 20.0;
    else if (pxPerMm > 8.0) majorStepMm = 5.0;
    double minorStepMm = majorStepMm / 2.0;

    QPointF sceneTopLeft = view_->mapToScene(0, 0);
    QPointF sceneBottomRight = view_->mapToScene(view_->viewport()->width(), view_->viewport()->height());

    double minMm = (orientation_ == Orientation::Horizontal ? sceneTopLeft.x() : sceneTopLeft.y()) / CalendarScene::kPxPerMm;
    double maxMm = (orientation_ == Orientation::Horizontal ? sceneBottomRight.x() : sceneBottomRight.y()) / CalendarScene::kPxPerMm;

    double startMm = std::floor(minMm / minorStepMm) * minorStepMm;
    QFont f = p.font();
    f.setPixelSize(9);
    p.setFont(f);

    for (double mm = startMm; mm <= maxMm; mm += minorStepMm) {
        bool isMajor = std::abs(std::fmod(mm, majorStepMm)) < 0.001 ||
                       std::abs(std::fmod(std::abs(mm), majorStepMm) - majorStepMm) < 0.001;
        QPointF sPt = (orientation_ == Orientation::Horizontal)
                          ? QPointF(mm * CalendarScene::kPxPerMm, 0)
                          : QPointF(0, mm * CalendarScene::kPxPerMm);
        QPoint vPt = view_->mapFromScene(sPt);

        p.setPen(std::abs(mm) < 0.01 ? QColor("#3b82f6") : QColor(isMajor ? "#94a3b8" : "#475569"));
        if (orientation_ == Orientation::Horizontal) {
            int x = vPt.x();
            if (x < 0 || x > width()) continue;
            p.drawLine(x, isMajor ? 4 : 13, x, height() - 1);
            if (isMajor) {
                p.setPen(std::abs(mm) < 0.01 ? QColor("#60a5fa") : QColor("#cbd5e1"));
                p.drawText(x + 2, 11, QString::number(static_cast<int>(std::round(mm))));
            }
        } else {
            int y = vPt.y();
            if (y < 0 || y > height()) continue;
            p.drawLine(isMajor ? 4 : 14, y, width() - 1, y);
            if (isMajor) {
                p.save();
                p.translate(10, y + 2);
                p.rotate(-90);
                p.setPen(std::abs(mm) < 0.01 ? QColor("#60a5fa") : QColor("#cbd5e1"));
                p.drawText(0, 0, QString::number(static_cast<int>(std::round(mm))));
                p.restore();
            }
        }
    }
}

} // namespace omega::canvas
