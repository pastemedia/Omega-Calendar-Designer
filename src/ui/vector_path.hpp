#pragma once
#include "document/vector_assets.hpp"
#include <QPainterPath>

namespace omega::ui {
inline QPainterPath assetPath(const document::VectorAsset& a, const QRectF& rect) {
    QPainterPath result;
    document::visitAsset(a, rect.x(), rect.y(), rect.width(), rect.height(),
        [&](char op, const auto& p, int) {
            switch (op) {
                case 'M': result.moveTo(p[0],p[1]); break;
                case 'L': result.lineTo(p[0],p[1]); break;
                case 'C': result.cubicTo(p[0],p[1],p[2],p[3],p[4],p[5]); break;
                case 'Z': result.closeSubpath(); break;
            }
        });
    return result;
}
}
