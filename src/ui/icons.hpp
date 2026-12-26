#pragma once

#include "ui/vector_path.hpp"
#include "document/document_model.hpp"
#include "document/template_factory.hpp"
#include "export/svg_exporter.hpp"
#include "export/image_placement.hpp"
#include <QCryptographicHash>

#include <QColor>
#include <QFont>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QString>
#include <algorithm>
#include <cmath>

namespace omega::ui {

inline QIcon makeIcon(const QString& name, const QColor& stroke = QColor("#e2e8f0"), int size = 24) {
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    double s = static_cast<double>(size);
    double u = s / 24.0;

    QPen pen(stroke, 1.75 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    auto r = [&](double x, double y, double w, double h) {
        return QRectF(x * u, y * u, w * u, h * u);
    };
    auto ln = [&](double x1, double y1, double x2, double y2) {
        p.drawLine(QPointF(x1 * u, y1 * u), QPointF(x2 * u, y2 * u));
    };

    if (name == "keyboard") {
        p.drawRoundedRect(r(1,5,22,14),2*u,2*u);
        for (int y:{9,12}) for(int x=5;x<=19;x+=3) ln(x,y,x+0.5,y);
        ln(8,15.5,16,15.5);
    } else if (name == "previous" || name == "next") {
        const int x = name == "previous" ? 15 : 9;
        ln(x, 5, 24 - x, 12);
        ln(24 - x, 12, x, 19);
    } else if (name == "expandPages") {
        p.drawRoundedRect(r(3, 6, 12, 15), u, u);
        ln(9, 3, 21, 3); ln(21, 3, 21, 16);
        ln(6, 13.5, 12, 13.5); ln(9, 10.5, 9, 16.5);
    } else if (name == "select") {
        QPolygonF poly;
        poly << QPointF(6 * u, 3.5 * u) << QPointF(6 * u, 19.5 * u)
             << QPointF(10.5 * u, 15.2 * u) << QPointF(14.0 * u, 21.0 * u)
             << QPointF(16.3 * u, 19.7 * u) << QPointF(12.8 * u, 14.0 * u)
             << QPointF(18.5 * u, 14.0 * u);
        p.setBrush(stroke);
        p.setPen(QPen(stroke, 1.0 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolygon(poly);
    } else if (name == "rect" || name == "layer_rect") {
        p.drawRoundedRect(r(4, 5.5, 16, 13), 2 * u, 2 * u);
    } else if (name == "ellipse" || name == "layer_ellipse") {
        p.drawEllipse(r(4, 5.5, 16, 13));
    } else if (name == "text" || name == "layer_text") {
        ln(5, 6, 19, 6);
        ln(5, 6, 5, 9); ln(19, 6, 19, 9);
        ln(12, 6, 12, 19);
        ln(9, 19, 15, 19);
    } else if (name == "image" || name == "layer_image") {
        p.drawRoundedRect(r(3.5, 4.5, 17, 15), 2 * u, 2 * u);
        p.setBrush(stroke);
        p.drawEllipse(r(7.5, 8.2, 2.8, 2.8));
        p.setBrush(Qt::NoBrush);
        QPainterPath mt;
        mt.moveTo(4.2 * u, 17.5 * u);
        mt.lineTo(9.5 * u, 12.2 * u);
        mt.lineTo(13.2 * u, 15.6 * u);
        mt.lineTo(16.0 * u, 13.0 * u);
        mt.lineTo(19.8 * u, 17.5 * u);
        p.drawPath(mt);
    } else if (name == "grid" || name == "layer_grid" || name == "tab_cal") {
        p.drawRoundedRect(r(3.5, 4.5, 17, 16), 2 * u, 2 * u);
        ln(3.5, 9.5, 20.5, 9.5);
        ln(9.2, 9.5, 9.2, 20.5);
        ln(14.8, 9.5, 14.8, 20.5);
        ln(3.5, 15.0, 20.5, 15.0);
        ln(8, 2.5, 8, 6);
        ln(16, 2.5, 16, 6);
    } else if (name == "hand") {
        QPainterPath hand;
        hand.moveTo(8, 12); hand.lineTo(8, 6); hand.cubicTo(8, 4, 11, 4, 11, 6);
        hand.lineTo(11, 10); hand.lineTo(11, 4); hand.cubicTo(11, 2, 14, 2, 14, 4);
        hand.lineTo(14, 10); hand.lineTo(14, 5); hand.cubicTo(14, 3, 17, 3, 17, 5);
        hand.lineTo(17, 11); hand.lineTo(17, 8); hand.cubicTo(17, 6, 20, 6, 20, 8);
        hand.lineTo(20, 14); hand.cubicTo(20, 22, 12, 24, 8, 19);
        hand.lineTo(3.5, 12); hand.cubicTo(2, 9, 5, 9, 8, 12);
        p.drawPath(QTransform::fromScale(u, u).map(hand));
    } else if (name == "new") {
        QPainterPath doc;
        doc.moveTo(6 * u, 3 * u); doc.lineTo(14 * u, 3 * u);
        doc.lineTo(18 * u, 7 * u); doc.lineTo(18 * u, 21 * u);
        doc.lineTo(6 * u, 21 * u); doc.closeSubpath();
        p.drawPath(doc);
        ln(12, 11, 12, 17);
        ln(9, 14, 15, 14);
    } else if (name == "open") {
        QPainterPath fld;
        fld.moveTo(3 * u, 6.5 * u); fld.lineTo(9.5 * u, 6.5 * u);
        fld.lineTo(11.5 * u, 8.8 * u); fld.lineTo(21 * u, 8.8 * u);
        fld.lineTo(21 * u, 19 * u); fld.lineTo(3 * u, 19 * u); fld.closeSubpath();
        p.drawPath(fld);
    } else if (name == "save") {
        p.drawRoundedRect(r(4, 4, 16, 16), 2 * u, 2 * u);
        p.drawRect(r(7.5, 4, 9, 5.5));
        p.drawRect(r(7.5, 13.5, 9, 6.5));
    } else if (name == "holidays") {
        p.drawRoundedRect(r(3.5, 4.5, 17, 16), 2 * u, 2 * u);
        ln(3.5, 9.5, 20.5, 9.5);
        p.setBrush(QColor("#ef4444"));
        p.setPen(Qt::NoPen);
        p.drawEllipse(r(10.0, 12.6, 4.2, 4.2));
    } else if (name == "thaban") {
        QPainterPath moon;
        moon.arcMoveTo(r(5, 4, 14, 16), 60);
        moon.arcTo(r(5, 4, 14, 16), 60, 240);
        moon.arcTo(r(9.5, 4, 12, 16), 300, -240);
        moon.closeSubpath();
        p.setBrush(QColor("#f59e0b"));
        p.setPen(QPen(QColor("#fbbf24"), 1.2 * u));
        p.drawPath(moon);
    } else if (name == "batch") {
        p.drawRoundedRect(r(7, 4, 13, 13), 1.8 * u, 1.8 * u);
        p.drawRoundedRect(r(4, 7.5, 13, 13), 1.8 * u, 1.8 * u);
    } else if (name == "print") {
        p.drawRect(r(7, 3.5, 10, 5.5));
        p.drawRoundedRect(r(3.5, 9, 17, 8), 2 * u, 2 * u);
        p.setBrush(stroke);
        p.drawRect(r(7.2, 14, 9.6, 6.5));
    } else if (name == "zoom_in") {
        p.drawEllipse(r(4, 4, 12, 12));
        ln(14.5, 14.5, 20, 20);
        ln(10, 7.2, 10, 12.8);
        ln(7.2, 10, 12.8, 10);
    } else if (name == "zoom_out") {
        p.drawEllipse(r(4, 4, 12, 12));
        ln(14.5, 14.5, 20, 20);
        ln(7.2, 10, 12.8, 10);
    } else if (name == "fit") {
        ln(4, 9, 4, 4); ln(4, 4, 9, 4);
        ln(15, 4, 20, 4); ln(20, 4, 20, 9);
        ln(4, 15, 4, 20); ln(4, 20, 9, 20);
        ln(15, 20, 20, 20); ln(20, 20, 20, 15);
    } else if (name == "align_l") {
        ln(4, 3.5, 4, 20.5);
        p.setBrush(stroke); p.drawRect(r(7, 6, 13, 4)); p.drawRect(r(7, 13.5, 8.5, 4));
    } else if (name == "center_h") {
        ln(12, 3.5, 12, 20.5);
        p.setBrush(stroke); p.drawRect(r(5.5, 6, 13, 4)); p.drawRect(r(7.8, 13.5, 8.4, 4));
    } else if (name == "align_r") {
        ln(20, 3.5, 20, 20.5);
        p.setBrush(stroke); p.drawRect(r(4, 6, 13, 4)); p.drawRect(r(8.5, 13.5, 8.5, 4));
    } else if (name == "align_t") {
        ln(3.5, 4, 20.5, 4);
        p.setBrush(stroke); p.drawRect(r(6, 7, 4, 13)); p.drawRect(r(13.5, 7, 4, 8.5));
    } else if (name == "center_v") {
        ln(3.5, 12, 20.5, 12);
        p.setBrush(stroke); p.drawRect(r(6, 5.5, 4, 13)); p.drawRect(r(13.5, 7.8, 4, 8.4));
    } else if (name == "align_b") {
        ln(3.5, 20, 20.5, 20);
        p.setBrush(stroke); p.drawRect(r(6, 4, 4, 13)); p.drawRect(r(13.5, 8.5, 4, 8.5));
    } else if (name == "dist_h") {
        ln(4, 4, 4, 20); ln(20, 4, 20, 20);
        p.setBrush(stroke); p.drawRect(r(9.5, 7, 5, 10));
    } else if (name == "dist_v") {
        ln(4, 4, 20, 4); ln(4, 20, 20, 20);
        p.setBrush(stroke); p.drawRect(r(7, 9.5, 10, 5));
    } else if (name == "front") {
        p.drawRect(r(9.5, 9.5, 10.5, 10.5));
        p.setBrush(stroke); p.drawRect(r(4, 4, 10.5, 10.5));
    } else if (name == "back") {
        p.drawRect(r(4, 4, 10.5, 10.5));
        p.setBrush(stroke); p.drawRect(r(9.5, 9.5, 10.5, 10.5));
    } else if (name == "duplicate") {
        p.drawRoundedRect(r(8.5, 4, 11.5, 11.5), 1.5 * u, 1.5 * u);
        p.drawRoundedRect(r(4, 8.5, 11.5, 11.5), 1.5 * u, 1.5 * u);
    } else if (name == "tab_props") {
        ln(4, 7, 20, 7); ln(4, 12, 20, 12); ln(4, 17, 20, 17);
        p.setBrush(stroke);
        p.drawEllipse(r(7, 5.2, 3.6, 3.6));
        p.drawEllipse(r(13.5, 10.2, 3.6, 3.6));
        p.drawEllipse(r(9, 15.2, 3.6, 3.6));
    } else if (name == "tab_layers") {
        QPolygonF top;
        top << QPointF(12 * u, 4 * u) << QPointF(20.5 * u, 8.5 * u)
            << QPointF(12 * u, 13 * u) << QPointF(3.5 * u, 8.5 * u);
        p.drawPolygon(top);
        ln(3.5, 12.5, 12, 17); ln(12, 17, 20.5, 12.5);
        ln(3.5, 16.5, 12, 21); ln(12, 21, 20.5, 16.5);
    } else if (name == "tab_swatches") {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#0ea5e9")); p.drawRoundedRect(r(4, 4, 7, 7), 1.5 * u, 1.5 * u);
        p.setBrush(QColor("#ec4899")); p.drawRoundedRect(r(13, 4, 7, 7), 1.5 * u, 1.5 * u);
        p.setBrush(QColor("#eab308")); p.drawRoundedRect(r(4, 13, 7, 7), 1.5 * u, 1.5 * u);
        p.setBrush(QColor("#64748b")); p.drawRoundedRect(r(13, 13, 7, 7), 1.5 * u, 1.5 * u);
    } else if (name == "tab_guides") {
        ln(8.5, 3.5, 8.5, 20.5); ln(15.5, 3.5, 15.5, 20.5);
        ln(3.5, 8.5, 20.5, 8.5); ln(3.5, 15.5, 20.5, 15.5);
    } else if (name == "tab_modules") {
        p.drawRoundedRect(r(4, 4, 7, 7), 1.2 * u, 1.2 * u);
        p.drawRoundedRect(r(13, 4, 7, 7), 1.2 * u, 1.2 * u);
        p.drawRoundedRect(r(4, 13, 7, 7), 1.2 * u, 1.2 * u);
        p.drawRoundedRect(r(13, 13, 7, 7), 1.2 * u, 1.2 * u);
    } else if (name == "layer_legend") {
        p.drawRoundedRect(r(4, 5, 16, 14), 1.8 * u, 1.8 * u);
        ln(8, 9.5, 17, 9.5); ln(8, 12.5, 17, 12.5); ln(8, 15.5, 14, 15.5);
    } else if (name == "layer_mark") {
        p.drawEllipse(r(6, 6, 12, 12));
        ln(12, 3, 12, 21); ln(3, 12, 21, 12);
    } else if (name == "proof") {
        QPainterPath pg;
        pg.moveTo(5 * u, 3 * u); pg.lineTo(14.5 * u, 3 * u);
        pg.lineTo(18 * u, 6.5 * u); pg.lineTo(18 * u, 21 * u);
        pg.lineTo(5 * u, 21 * u); pg.closeSubpath();
        p.drawPath(pg);
        p.drawEllipse(r(8.5, 10.5, 6.5, 6.5));
        ln(14.0, 16.0, 19.5, 20.5);
    } else if (name == "crop") {
        ln(7, 3, 7, 17); ln(7, 17, 21, 17);
        ln(3, 7, 17, 7); ln(17, 7, 17, 21);
    } else if (name == "zoom_tool") {
        p.drawEllipse(r(4.5, 4.5, 11.5, 11.5));
        ln(14.5, 14.5, 20, 20);
    } else if (name == "bold") {
        QFont f; f.setBold(true); f.setPixelSize(std::max(10, static_cast<int>(15 * u)));
        p.setFont(f);
        p.drawText(QRectF(0, 0, s, s), Qt::AlignCenter, "B");
    } else if (name == "italic") {
        QFont f; f.setItalic(true); f.setBold(true); f.setPixelSize(std::max(10, static_cast<int>(15 * u)));
        p.setFont(f);
        p.drawText(QRectF(0, 0, s, s), Qt::AlignCenter, "I");
    } else if (name == "text_l") {
        ln(4, 6, 20, 6); ln(4, 10.5, 14, 10.5); ln(4, 15, 18, 15); ln(4, 19.5, 12, 19.5);
    } else if (name == "text_c") {
        ln(4, 6, 20, 6); ln(7, 10.5, 17, 10.5); ln(5, 15, 19, 15); ln(8, 19.5, 16, 19.5);
    } else if (name == "text_r") {
        ln(4, 6, 20, 6); ln(10, 10.5, 20, 10.5); ln(6, 15, 20, 15); ln(12, 19.5, 20, 19.5);
    } else if (name == "eye") {
        QPainterPath ep;
        ep.moveTo(2.5 * u, 12 * u);
        ep.quadTo(12 * u, 4.5 * u, 21.5 * u, 12 * u);
        ep.quadTo(12 * u, 19.5 * u, 2.5 * u, 12 * u);
        p.drawPath(ep);
        p.setBrush(stroke);
        p.drawEllipse(r(9.5, 9.5, 5, 5));
    } else if (name == "eye_off") {
        QPainterPath ep;
        ep.moveTo(2.5 * u, 12 * u);
        ep.quadTo(12 * u, 4.5 * u, 21.5 * u, 12 * u);
        ep.quadTo(12 * u, 19.5 * u, 2.5 * u, 12 * u);
        p.drawPath(ep);
        ln(4, 4, 20, 20);
    } else if (name == "lock") {
        p.drawRoundedRect(r(5.5, 11, 13, 9.5), 1.8 * u, 1.8 * u);
        QPainterPath sh;
        sh.moveTo(8 * u, 11 * u); sh.lineTo(8 * u, 7.5 * u);
        sh.cubicTo(8 * u, 4 * u, 16 * u, 4 * u, 16 * u, 7.5 * u);
        sh.lineTo(16 * u, 11 * u);
        p.drawPath(sh);
    } else if (name == "unlock") {
        p.drawRoundedRect(r(5.5, 11, 13, 9.5), 1.8 * u, 1.8 * u);
        QPainterPath sh;
        sh.moveTo(8 * u, 11 * u); sh.lineTo(8 * u, 7.2 * u);
        sh.cubicTo(8 * u, 3.8 * u, 16 * u, 3.8 * u, 16 * u, 7.2 * u);
        p.drawPath(sh);
    } else if (name == "trash") {
        ln(4.5, 6.5, 19.5, 6.5);
        ln(9, 4, 15, 4);
        p.drawRoundedRect(r(6.5, 6.5, 11, 13.5), 1.5 * u, 1.5 * u);
        ln(10, 10, 10, 16.5); ln(14, 10, 14, 16.5);
    } else if (name == "shortcuts") {
        p.drawRoundedRect(r(2.5, 5.5, 19, 13), 2 * u, 2 * u);
        ln(6, 9.5, 8, 9.5); ln(11, 9.5, 13, 9.5); ln(16, 9.5, 18, 9.5);
        ln(6, 13, 8, 13); ln(11, 13, 13, 13); ln(16, 13, 18, 13);
        ln(7.5, 16, 16.5, 16);
    } else if (name == "up") {
        ln(12, 18, 12, 6);
        ln(6.5, 11.5, 12, 6);
        ln(17.5, 11.5, 12, 6);
    } else if (name == "down") {
        ln(12, 6, 12, 18);
        ln(6.5, 12.5, 12, 18);
        ln(17.5, 12.5, 12, 18);
    } else if (name == "undo") {
        QPainterPath ar;
        ar.moveTo(8 * u, 7 * u); ar.lineTo(4 * u, 11 * u); ar.lineTo(8 * u, 15 * u);
        p.drawPath(ar);
        QPainterPath cv;
        cv.moveTo(4.5 * u, 11 * u); cv.lineTo(14.5 * u, 11 * u);
        cv.cubicTo(19.5 * u, 11 * u, 19.5 * u, 18.5 * u, 14.5 * u, 18.5 * u);
        cv.lineTo(10 * u, 18.5 * u);
        p.drawPath(cv);
    } else if (name == "redo") {
        QPainterPath ar;
        ar.moveTo(16 * u, 7 * u); ar.lineTo(20 * u, 11 * u); ar.lineTo(16 * u, 15 * u);
        p.drawPath(ar);
        QPainterPath cv;
        cv.moveTo(19.5 * u, 11 * u); cv.lineTo(9.5 * u, 11 * u);
        cv.cubicTo(4.5 * u, 11 * u, 4.5 * u, 18.5 * u, 9.5 * u, 18.5 * u);
        cv.lineTo(14 * u, 18.5 * u);
        p.drawPath(cv);
    } else if (name == "step_fwd") {
        p.drawRect(r(9.5, 9.5, 10, 10));
        p.setBrush(stroke); p.drawRect(r(4.5, 4.5, 10, 10));
    } else if (name == "step_back") {
        p.drawRect(r(4.5, 4.5, 10, 10));
        p.setBrush(stroke); p.drawRect(r(9.5, 9.5, 10, 10));
    } else if (name == "underline") {
        QFont f; f.setBold(true); f.setPixelSize(std::max(10, static_cast<int>(13 * u)));
        p.setFont(f);
        p.drawText(QRectF(0, -1 * u, s, s - 2 * u), Qt::AlignCenter, "U");
        ln(5.5, 19.5, 18.5, 19.5);
    } else if (name == "strike") {
        QFont f; f.setBold(true); f.setPixelSize(std::max(10, static_cast<int>(13 * u)));
        p.setFont(f);
        p.drawText(QRectF(0, 0, s, s), Qt::AlignCenter, "S");
        ln(4.5, 12.2, 19.5, 12.2);
    } else if (name == "caps") {
        QFont f; f.setBold(true); f.setPixelSize(std::max(9, static_cast<int>(11 * u)));
        p.setFont(f);
        p.drawText(QRectF(0, 0, s, s), Qt::AlignCenter, "TT");
    } else if (name == "valign_t") {
        ln(4, 4.5, 20, 4.5);
        ln(8, 9, 16, 9);
        ln(6, 13.5, 18, 13.5);
    } else if (name == "valign_m") {
        ln(6, 8, 18, 8);
        ln(4, 12, 20, 12);
        ln(8, 16, 16, 16);
    } else if (name == "valign_b") {
        ln(6, 10.5, 18, 10.5);
        ln(8, 15, 16, 15);
        ln(4, 19.5, 20, 19.5);
    }

    p.end();
    return QIcon(pm);
}

inline QIcon layerKindIcon(document::ObjectKind kind) {
    switch (kind) {
        case document::ObjectKind::Image:         return makeIcon("layer_image", QColor("#38bdf8"), 16);
        case document::ObjectKind::Text:          return makeIcon("layer_text", QColor("#a78bfa"), 16);
        case document::ObjectKind::VariableText:  return makeIcon("layer_text", QColor("#f472b6"), 16);
        case document::ObjectKind::CalendarGrid:  return makeIcon("layer_grid", QColor("#34d399"), 16);
        case document::ObjectKind::Rect:          return makeIcon("layer_rect", QColor("#fbbf24"), 16);
        case document::ObjectKind::Ellipse:       return makeIcon("layer_ellipse", QColor("#fb923c"), 16);
        case document::ObjectKind::Legend:        return makeIcon("layer_legend", QColor("#f87171"), 16);
        case document::ObjectKind::FinishingMark: return makeIcon("layer_mark", QColor("#94a3b8"), 16);
        default:                                  return makeIcon("layer_rect", QColor("#94a3b8"), 16);
    }
}

inline QPixmap renderPageThumbnail(const document::Document& doc, size_t pageIndex, int maxW = 78, int maxH = 62) {
    const int dpr = 2;
    QPixmap pm(maxW * dpr, maxH * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    if (pageIndex >= doc.pages.size()) return pm;

    const auto& page = doc.pages[pageIndex];
    double trimW = std::max(1.0, document::umToMm(page.boxes.trimBox.w));
    double trimH = std::max(1.0, document::umToMm(page.boxes.trimBox.h));

    double scale = std::min((maxW - 8.0) / trimW, (maxH - 8.0) / trimH);
    double drawW = trimW * scale;
    double drawH = trimH * scale;
    double ox = (maxW - drawW) * 0.5;
    double oy = (maxH - drawH) * 0.5;

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Subtle paper drop shadow
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 110));
    p.drawRoundedRect(QRectF(ox + 1.5, oy + 2.0, drawW, drawH), 2.0, 2.0);

    // White sheet
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor("#475569"), 0.8));
    p.drawRect(QRectF(ox, oy, drawW, drawH));

    p.save();
    p.setClipRect(QRectF(ox, oy, drawW, drawH));
    // Render sorted objects
    std::vector<const document::DocObject*> sorted;
    for (const auto& o : page.objects) {
        if (o.visible && o.kind != document::ObjectKind::DateCell) sorted.push_back(&o);
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const document::DocObject* a, const document::DocObject* b) {
        return a->zOrder < b->zOrder;
    });

    for (const auto* o : sorted) {
        QRectF rr(ox + document::umToMm(o->bounds.x) * scale,
                  oy + document::umToMm(o->bounds.y) * scale,
                  std::max(1.5, document::umToMm(o->bounds.w) * scale),
                  std::max(1.2, document::umToMm(o->bounds.h) * scale));
        QColor fill(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(o->fill)));
        fill.setAlphaF(std::clamp(o->opacity * o->fill.tint, 0.0, 1.0));
        bool noFill = false;
        if (auto itNf = o->metadata.find("noFill"); itNf != o->metadata.end() && itNf->second == "1") {
            noFill = true;
        }
        double rotDeg = 0.0;
        if (auto itRot = o->metadata.find("rotationDeg"); itRot != o->metadata.end() && !itRot->second.empty()) {
            try { rotDeg = std::stod(itRot->second); } catch (...) {}
        }
        bool hasRot = (std::abs(rotDeg) > 0.1);
        if (hasRot) {
            p.save();
            p.translate(rr.center());
            p.rotate(rotDeg);
            p.translate(-rr.center());
        }
        auto applyShapeStyle = [&]() -> bool {
            bool hasStroke = (o->stroke.has_value() && o->strokeWidthUm > 0);
            if (noFill && !hasStroke) return false;
            if (hasStroke) {
                QColor sc(QString::fromStdString(export_engine::SvgExporter::colorToCssHex(*o->stroke)));
                sc.setAlphaF(std::clamp(o->opacity * o->stroke->tint, 0.0, 1.0));
                double sw = std::max(0.35, document::umToMm(o->strokeWidthUm) * scale);
                p.setPen(QPen(sc, sw));
            } else {
                p.setPen(Qt::NoPen);
            }
            p.setBrush(noFill ? QBrush(Qt::NoBrush) : QBrush(fill));
            return true;
        };
        switch (o->kind) {
            case document::ObjectKind::Rect: {
                if (!applyShapeStyle()) break;
                std::string sv;
                if (auto itS = o->metadata.find("shapeVariant"); itS != o->metadata.end()) sv = itS->second;
                document::VectorAsset custom{};
                if (auto* a = document::resolveVector(sv,custom)) {
                    p.drawPath(assetPath(*a,rr));
                } else if (sv == "wave-bottom" || sv == "wave-top" || sv == "ribbon-left" ||
                    sv == "ribbon-right" || sv == "diagonal-tl" || sv == "diagonal-br") {
                    QPainterPath sp;
                    double rx = rr.left(), ry = rr.top(), rw = rr.width(), rh = rr.height();
                    if (sv == "wave-bottom") {
                        sp.moveTo(rx, ry); sp.lineTo(rx + rw, ry); sp.lineTo(rx + rw, ry + rh * 0.90);
                        sp.cubicTo(rx + rw * 0.68, ry + rh * 0.72, rx + rw * 0.32, ry + rh * 1.12, rx, ry + rh * 0.86);
                        sp.closeSubpath();
                    } else if (sv == "wave-top") {
                        sp.moveTo(rx, ry + rh * 0.22);
                        sp.cubicTo(rx + rw * 0.32, ry - rh * 0.14, rx + rw * 0.68, ry + rh * 0.38, rx + rw, ry + rh * 0.08);
                        sp.lineTo(rx + rw, ry + rh); sp.lineTo(rx, ry + rh); sp.closeSubpath();
                    } else if (sv == "ribbon-left") {
                        double sl = std::min(rw * 0.20, rh * 0.48);
                        sp.moveTo(rx, ry); sp.lineTo(rx + rw, ry); sp.lineTo(rx + rw - sl, ry + rh); sp.lineTo(rx, ry + rh); sp.closeSubpath();
                    } else if (sv == "ribbon-right") {
                        double sl = std::min(rw * 0.20, rh * 0.48);
                        sp.moveTo(rx + sl, ry); sp.lineTo(rx + rw, ry); sp.lineTo(rx + rw, ry + rh); sp.lineTo(rx, ry + rh); sp.closeSubpath();
                    } else if (sv == "diagonal-tl") {
                        sp.moveTo(rx, ry); sp.lineTo(rx + rw, ry); sp.lineTo(rx + rw * 0.58, ry + rh); sp.lineTo(rx, ry + rh); sp.closeSubpath();
                    } else {
                        sp.moveTo(rx + rw * 0.42, ry); sp.lineTo(rx + rw, ry); sp.lineTo(rx + rw, ry + rh); sp.lineTo(rx, ry + rh); sp.closeSubpath();
                    }
                    p.drawPath(sp);
                } else {
                    double rad = 0.0;
                    if (auto itR = o->metadata.find("cornerRadiusMm"); itR != o->metadata.end() && !itR->second.empty()) {
                        try { rad = std::stod(itR->second) * scale; } catch (...) {}
                    }
                    if (rad > 0.3) p.drawRoundedRect(rr, rad, rad);
                    else p.drawRect(rr);
                }
                break;
            }
            case document::ObjectKind::Ellipse:
                if (applyShapeStyle()) p.drawEllipse(rr);
                break;
            case document::ObjectKind::Image: {
                std::string clipShape;
                if (auto itC = o->metadata.find("clipShape"); itC != o->metadata.end()) clipShape = itC->second;
                auto makeClip = [&]() {
                    QPainterPath cp;
                    double rx = rr.left(), ry = rr.top(), rw = rr.width(), rh = rr.height();
                    if (clipShape == "circle") cp.addEllipse(rr);
                    else if (clipShape == "rounded") cp.addRoundedRect(rr, std::min(rw, rh) * 0.08, std::min(rw, rh) * 0.08);
                    else if (clipShape == "slant-right") {
                        cp.moveTo(rx, ry); cp.lineTo(rx + rw, ry); cp.lineTo(rx + rw * 0.87, ry + rh); cp.lineTo(rx, ry + rh); cp.closeSubpath();
                    } else if (clipShape == "slant-left") {
                        cp.moveTo(rx + rw * 0.13, ry); cp.lineTo(rx + rw, ry); cp.lineTo(rx + rw, ry + rh); cp.lineTo(rx, ry + rh); cp.closeSubpath();
                    } else if (clipShape == "chevron") {
                        cp.moveTo(rx + rw * 0.07, ry); cp.lineTo(rx + rw, ry); cp.lineTo(rx + rw * 0.93, ry + rh); cp.lineTo(rx, ry + rh); cp.closeSubpath();
                    } else if (clipShape == "arch") {
                        double r = std::min(rw * 0.5, rh * 0.42);
                        cp.moveTo(rx, ry + rh); cp.lineTo(rx, ry + r);
                        cp.quadTo(rx, ry, rx + rw * 0.5, ry); cp.quadTo(rx + rw, ry, rx + rw, ry + r);
                        cp.lineTo(rx + rw, ry + rh); cp.closeSubpath();
                    }
                    return cp;
                };
                bool hasClip = (!clipShape.empty() && clipShape != "rect");
                bool drew = false;
                auto it = doc.assets.find(o->assetPath);
                if (!o->assetPath.empty() && it != doc.assets.end() && !it->second.empty()) {
                    static QHash<QString, QImage> thumbCache;
                    const auto data = QByteArrayView(reinterpret_cast<const char*>(it->second.data()), it->second.size());
                    const auto cacheKey = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
                    auto cit = thumbCache.find(cacheKey);
                    QImage src;
                    if (cit != thumbCache.end()) {
                        src = cit.value();
                    } else {
                        QImage img;
                        if (img.loadFromData(reinterpret_cast<const uchar*>(it->second.data()),
                                             static_cast<int>(it->second.size()))) {
                            src = (img.width() > 160 || img.height() > 160)
                                      ? img.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                      : img;
                            if (thumbCache.size() >= 32) thumbCache.clear();
                            thumbCache.insert(cacheKey, src);
                        }
                    }
                    if (!src.isNull()) {
                        const auto placement = export_engine::placeImage(*o, rr.x(), rr.y(), rr.width(),
                                                                         rr.height(), src.width(), src.height());
                        p.save();
                        p.setOpacity(std::clamp(o->opacity, 0.0, 1.0));
                        p.setRenderHint(QPainter::SmoothPixmapTransform);
                        p.setClipRect(rr, Qt::IntersectClip);
                        const auto clip = makeClip();
                        if (hasClip && !clip.isEmpty()) p.setClipPath(clip, Qt::IntersectClip);
                        p.drawImage(QRectF(placement.x, placement.y, placement.width, placement.height), src);
                        p.restore();
                        drew = true;
                    }
                }
                if (!drew) {
                    p.setPen(QPen(QColor("#94a3b8"), 0.5));
                    p.setBrush(QColor("#cbd5e1"));
                    if (hasClip) p.drawPath(makeClip());
                    else p.drawRect(rr);
                    if (o->metadata.count("placeholder") && !hasClip) {
                        p.save();
                        p.setClipRect(rr, Qt::IntersectClip);
                        p.fillRect(rr,QColor("#cce8ee"));
                        p.setPen(Qt::NoPen);
                        const auto radius=std::min(rr.width(),rr.height())*0.13;
                        p.setBrush(QColor("#eca83c"));
                        p.drawEllipse(rr.topLeft()+QPointF(rr.width()*0.7,rr.height()*0.3),radius,radius);
                        p.setBrush(QColor("#5599a4"));
                        p.drawPolygon(QPolygonF{rr.bottomLeft(),rr.topLeft()+QPointF(rr.width()*0.34,rr.height()*0.29),
                                                rr.bottomRight()});
                        p.setBrush(QColor("#135768"));
                        p.drawPolygon(QPolygonF{rr.bottomLeft(),rr.center(),rr.bottomRight()-QPointF(0,rr.height()*0.38),
                                                rr.bottomRight()});
                        p.restore();
                    }
                }
                break;
            }
            case document::ObjectKind::CalendarGrid: {
                int mpp = 1, gCols = 0, gRows = 0;
                if (auto itM = o->metadata.find("monthsPerPage"); itM != o->metadata.end() && !itM->second.empty()) {
                    try { mpp = std::max(1, std::stoi(itM->second)); } catch (...) {}
                }
                if (auto itC = o->metadata.find("gridCols"); itC != o->metadata.end() && !itC->second.empty()) {
                    try { gCols = std::max(0, std::stoi(itC->second)); } catch (...) {}
                }
                if (auto itR = o->metadata.find("gridRows"); itR != o->metadata.end() && !itR->second.empty()) {
                    try { gRows = std::max(0, std::stoi(itR->second)); } catch (...) {}
                }
                if (gCols <= 0 || gRows <= 0) {
                    if (mpp == 12) { gCols = (rr.width() > rr.height()) ? 4 : 3; gRows = (rr.width() > rr.height()) ? 3 : 4; }
                    else if (mpp == 6) { gCols = (rr.width() > rr.height() * 1.1) ? 3 : (rr.width() > rr.height() * 0.65 ? 2 : 1); gRows = (mpp + gCols - 1) / gCols; }
                    else if (mpp == 4) { gCols = (rr.width() > rr.height() * 0.75) ? 2 : 1; gRows = (mpp + gCols - 1) / gCols; }
                    else { gCols = 1; gRows = mpp; }
                }
                if (mpp > 1) {
                    double gap = 1.0;
                    double tw = std::max(1.5, (rr.width() - gap * (gCols - 1)) / gCols);
                    double th = std::max(1.5, (rr.height() - gap * (gRows - 1)) / gRows);
                    for (int i = 0; i < mpp; ++i) {
                        int r = i / gCols;
                        int c = i % gCols;
                        QRectF mr(rr.left() + c * (tw + gap), rr.top() + r * (th + gap), tw, th);
                        double mh = std::max(1.2, th * 0.24);
                        p.setPen(Qt::NoPen);
                        p.setBrush(fill);
                        p.drawRect(QRectF(mr.left(), mr.top(), mr.width(), mh));
                        p.setBrush(QColor("#f8fafc"));
                        p.setPen(QPen(QColor("#cbd5e1"), 0.25));
                        p.drawRect(QRectF(mr.left(), mr.top() + mh, mr.width(), mr.height() - mh));
                    }
                } else {
                    double hdrH = std::max(2.5, rr.height() * 0.17);
                    p.setPen(Qt::NoPen);
                    p.setBrush(fill);
                    p.drawRect(QRectF(rr.left(), rr.top(), rr.width(), hdrH));
                    p.setBrush(QColor("#f8fafc"));
                    p.setPen(QPen(QColor("#cbd5e1"), 0.4));
                    p.drawRect(QRectF(rr.left(), rr.top() + hdrH, rr.width(), rr.height() - hdrH));
                    double cw = rr.width() / 7.0;
                    double ch = (rr.height() - hdrH) / 5.0;
                    for (int c = 1; c < 7; ++c) p.drawLine(QPointF(rr.left() + c * cw, rr.top() + hdrH), QPointF(rr.left() + c * cw, rr.bottom()));
                    for (int r = 1; r < 5; ++r) p.drawLine(QPointF(rr.left(), rr.top() + hdrH + r * ch), QPointF(rr.right(), rr.top() + hdrH + r * ch));
                }
                break;
            }
            case document::ObjectKind::Legend: {
                std::string ls;
                if (auto itL = o->metadata.find("legendStyle"); itL != o->metadata.end()) ls = itL->second;
                if (ls == "multicolumn") {
                    p.setPen(Qt::NoPen);
                    p.setBrush(fill);
                    p.drawRect(rr);
                } else if (ls == "advisory") {
                    p.setPen(QPen(fill, 0.5));
                    p.setBrush(QColor("#fefce8"));
                    p.drawRect(rr);
                    p.setPen(Qt::NoPen);
                    p.setBrush(fill);
                    p.drawRect(QRectF(rr.left(), rr.top(), rr.width(), std::max(1.5, rr.height() * 0.16)));
                } else {
                    p.setPen(QPen(QColor("#cbd5e1"), 0.4));
                    p.setBrush(QColor("#eef2ff"));
                    p.drawRect(rr);
                }
                break;
            }
            case document::ObjectKind::Text:
            case document::ObjectKind::VariableText: {
                if (o->text.empty()) break;
                const auto align = o->metadata.find("textAlign");
                const auto horizontal = align == o->metadata.end() ? Qt::AlignLeft :
                    align->second == "center" ? Qt::AlignHCenter : align->second == "right" ? Qt::AlignRight : Qt::AlignLeft;
                double px = rr.height() * 0.7;
                if (auto it = o->metadata.find("fontSizePt"); it != o->metadata.end()) {
                    bool ok = false;
                    const double pt = QString::fromStdString(it->second).toDouble(&ok);
                    if (ok) px = pt * 25.4 / 72 * scale;
                }
                if (px < 1.8) {
                    const double w = rr.width() * (o->text.size() <= 3 ? 0.40 : 0.72);
                    const double x = horizontal == Qt::AlignHCenter ? rr.center().x() - w / 2 :
                                     horizontal == Qt::AlignRight ? rr.right() - w : rr.left();
                    p.fillRect(QRectF(x, rr.center().y() - 0.25, w, 0.5), fill);
                } else {
                    QFont font(QString::fromStdString(o->fontFamily));
                    font.setPixelSize(int(std::clamp(std::round(px), 2.0, 128.0)));
                    font.setBold(o->metadata.count("fontBold") && o->metadata.at("fontBold") == "1");
                    p.setFont(font);
                    p.setPen(fill);
                    p.drawText(rr, horizontal | Qt::AlignVCenter, QString::fromStdString(o->text));
                }
                break;
            }
            case document::ObjectKind::FinishingMark:
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#64748b"));
                p.drawEllipse(rr);
                break;
            default:
                break;
        }
        if (hasRot) p.restore();
    }

    p.restore();
    // Role pill badge for cover/planner/back pages
    if (page.role == "cover" || page.role == "planner" || page.role == "back") {
        QString badge = (page.role == "cover") ? "COV" : (page.role == "planner" ? "PLN" : "BCK");
        QColor bc = (page.role == "cover") ? QColor("#2563eb") : (page.role == "planner" ? QColor("#059669") : QColor("#64748b"));
        QRectF br(ox + 2, oy + 2, 22, 10);
        p.setPen(Qt::NoPen);
        p.setBrush(bc);
        p.drawRoundedRect(br, 2, 2);
        QFont f; f.setPixelSize(7); f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(br, Qt::AlignCenter, badge);
    }

    p.end();
    return pm;
}

inline QPixmap renderTemplateThumbnail(const document::TemplateInfo& tpl, int maxW = 86, int maxH = 68) {
    static QHash<QString, QPixmap> tplThumbCache;
    QString key = QString::fromStdString(tpl.id) + "|" + QString::number(maxW) + "x" + QString::number(maxH);
    auto it = tplThumbCache.find(key);
    if (it != tplThumbCache.end()) return it.value();

    auto doc = document::TemplateFactory::createDocument(
        tpl.id, tpl.name, 2027, 1, tpl.defaultMonths);
    QPixmap pm = renderPageThumbnail(doc, 0, maxW, maxH);
    if (tplThumbCache.size() >= 64) tplThumbCache.clear();
    tplThumbCache.insert(key, pm);
    return pm;
}

} // namespace omega::ui
