#pragma once

#include "calendar/civil_date.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"

#include <QGraphicsScene>
#include <QHash>
#include <QPixmap>
#include <QPointF>
#include <QString>

namespace omega::canvas {

enum class CanvasTool {
    Select,
    Rect,
    Ellipse,
    Text,
    Image,
    CalendarGrid,
    Hand
};

struct CanvasRenderOptions {
    bool showBleed = true;
    bool showSafe = true;
    bool showBinding = true;
    bool showGrid = false;
    double gridStepMm = 10.0;
    int guideColumns = 0;
    int guideRows = 0;
    double guideGutterMm = 4.0;
    bool showCenterGuides = false;
    bool showHolidays = true;
    bool showThaban = true;
    bool showIsoWeeks = false;
    bool bilingualWeekdays = true;
    double snapMm = 2.0;
    localization::NumeralScript numeralScript = localization::NumeralScript::Latin;
    localization::LocaleId thabanScript = localization::LocaleId::MniMtei;
    localization::LocaleId secondaryWeekdayLocale = localization::LocaleId::MniBeng;
    localization::Dictionary primaryDict;
};

class CalendarScene : public QGraphicsScene {
    Q_OBJECT

public:
    static constexpr double kPxPerMm = 2.5;

    explicit CalendarScene(QObject* parent = nullptr);

    void setActiveTool(CanvasTool tool) { activeTool_ = tool; }
    CanvasTool activeTool() const { return activeTool_; }

    void renderPage(
        const document::Document& doc,
        size_t pageIndex,
        const calendar::MonthGrid* month,
        const CanvasRenderOptions& opts
    );

    void renderMonthPreview(const document::PageBoxes& boxes, const calendar::MonthGrid& month);

    QString selectedObjectId() const { return selectedObjectId_; }
    QStringList selectedObjectIds() const;
    void selectObjectById(const QString& id) { selectedObjectId_ = id; updateSelectionOverlay(); }

signals:
    void objectSelected(const QString& objectId);
    void objectMoved(const QString& objectId, int64_t newXUm, int64_t newYUm);
    void objectResized(const QString& objectId, int64_t newXUm, int64_t newYUm, int64_t newWUm, int64_t newHUm);
    void objectTextEdited(const QString& objectId, const QString& newText);
    void imageEditRequested(const QString& objectId);
    void objectContextMenuRequested(const QString& objectId, const QPoint& screenPos);
    void createObjectRequested(int toolKind, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm);

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;

private:
    enum HandleId { None = -1, NW = 0, N, NE, E, SE, S, SW, W };

    void updateSelectionOverlay();
    void clearSelectionOverlay();
    void syncHandlesToRect(const QRectF& r);
    void clearSmartGuides();
    void showSmartGuides(const QVector<QLineF>& lines, const QVector<bool>& isCenter);
    void showGeometryHud(const QPointF& anchorScene, const QString& label);
    void clearGeometryHud();
    QPointF computeSmartMoveSnap(const QString& movingId, const QRectF& candidateRect, bool disableSnap);
    QRectF computeSmartResizeSnap(const QString& resizingId, const QRectF& r, HandleId handle, bool disableSnap);
    HandleId hitTestHandle(const QPointF& scenePos) const;

    CanvasTool activeTool_ = CanvasTool::Select;
    QString selectedObjectId_;
    bool draggingCreate_ = false;
    QPointF dragStartScene_;
    class QGraphicsRectItem* rubberBand_ = nullptr;

    // 8-handle resize overlay
    class QGraphicsRectItem* selBox_ = nullptr;
    QVector<class QGraphicsRectItem*> handles_;
    HandleId activeHandle_ = HandleId::None;
    QRectF resizeStartRect_;
    bool resizing_ = false;

    // Smart alignment guides & live geometry HUD
    QVector<class QGraphicsLineItem*> smartGuideLines_;
    class QGraphicsRectItem* hudBg_ = nullptr;
    class QGraphicsSimpleTextItem* hudText_ = nullptr;
    QVector<double> snapXTargets_;
    QVector<double> snapYTargets_;
    QVector<double> centerXTargets_;
    QVector<double> centerYTargets_;

    double snapPx_ = 0.0;
    bool rebuilding_ = false;
    QHash<QString, QPixmap> imageCache_;
};

} // namespace omega::canvas
