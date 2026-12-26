#pragma once

#include <QCache>
#include <QSet>
#include "calendar/civil_date.hpp"
#include "core/cmyk_palettes.hpp"
#include "document/document_model.hpp"
#include "localization/locale.hpp"

#include <QGraphicsScene>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <array>

namespace omega::canvas {

enum class CanvasTool {
    Select,
    Rect,
    Ellipse,
    Text,
    Image,
    CalendarGrid,
    Hand,
    Crop,
    Zoom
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
    bool showAdjacentDates = false;
    bool bilingualWeekdays = true;
    bool softProofCmyk = false;
    const color::Fogra39Lut* fograLut = nullptr;
    double snapMm = 0.0;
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
    ~CalendarScene() override;

    void setActiveTool(CanvasTool tool) { activeTool_ = tool; }
    CanvasTool activeTool() const { return activeTool_; }

    void renderPage(
        const document::Document& doc,
        size_t pageIndex,
        const calendar::MonthGrid* month,
        const CanvasRenderOptions& opts,
        const calendar::CalendarModel* fullCalendar = nullptr
    );

    void renderMonthPreview(const document::PageBoxes& boxes, const calendar::MonthGrid& month);

    QString selectedObjectId() const { return selectedObjectId_; }
    QStringList selectedObjectIds() const;
    bool lastTextCreateWasPoint() const { return lastTextCreateWasPoint_; }
    void selectObjectById(const QString& id);
    void selectObjectsByIds(const QStringList& ids);
    void selectAllObjects();
    void clearSelectionAndModes();
    void exitCropMode();
    bool enterCropModeForSelected();
    int typingMode() const { return typingMode_; }
    void setTypingMode(int mode);
    bool beginInlineTextEdit(const QString& objectId, int selStart = -1, int selLen = -1);
    bool activeInlineSelection(QString& objectIdOut, int& selStartOut, int& selLenOut, QString& liveTextOut) const;
    QString commitActiveInlineTextEdit();
    QString activeSubPartKey() const { return activeSubPartKey_; }
    QString activeSubPartObjectId() const { return activeSubPartObjId_; }
    void setActiveSubPart(const QString& objectId, const QString& subPartKey);
    bool isCropEditing() const { return !cropEditingId_.isEmpty(); }
    void refreshOverlayForViewport();
    void applyNudgeMm(const QStringList& ids, double dxMm, double dyMm);
    void clearCaches();
    QString findImageSlotAt(const QPointF& scenePos) const;
    void highlightDropTarget(const QString& objectId);
    void clearDropTargetHighlight();

signals:
    void typingModeChanged(int mode);
    void eventRequested(const QString& date);
    void objectSelected(const QString& objectId);
    void calendarSubPartSelected(const QString& objectId, const QString& subPartKey);
    void objectMoved(const QString& objectId, int64_t newXUm, int64_t newYUm);
    void objectsMoved(const QStringList& ids, const QList<QPointF>& newPositionsMm);
    void objectResized(const QString& objectId, int64_t newXUm, int64_t newYUm, int64_t newWUm, int64_t newHUm);
    void objectsResized(const QStringList& ids, const QList<QRectF>& newBoundsMm, double scaleFactor);
    void objectRotated(const QString& objectId, double angleDeg);
    void objectClonedTo(const QString& srcId, int64_t newXUm, int64_t newYUm);
    void objectTextEdited(const QString& objectId, const QString& newText);
    void imageEditRequested(const QString& objectId);
    void imageCropChanged(const QString& objectId, int cropL, int cropT, int cropR, int cropB);
    void objectContextMenuRequested(const QString& objectId, const QPoint& screenPos);
    void createObjectRequested(int toolKind, int64_t xUm, int64_t yUm, int64_t wUm, int64_t hUm);

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;

private:
    int typingMode_ = 0; // 0 uses the system input method, 1–3 are phonetic scripts.
    enum HandleId { None = -1, NW = 0, N, NE, E, SE, S, SW, W, Rotate = 8 };

    double currentViewScale() const;
    QGraphicsItem* findItemById(const QString& id) const;
    void updateSelectionOverlay();
    void syncSelectionOverlayLive();
    void clearSelectionOverlay();
    void syncHandlesToRect(const QRectF& r);
    void syncOverlayToItem(QGraphicsItem* target);
    void syncOverlayToSceneRectAndRot(const QRectF& unrotSceneRect, double rotDeg);
    void updateHoverOverlay(const QString& objectId);
    void clearHoverOverlay();
    void enterCropMode(const QString& objectId);
    void updateCropOverlay();
    void clearCropOverlay();
    void clearSmartGuides();
    void showSmartGuides(const QVector<QLineF>& lines, const QVector<bool>& isCenter);
    void showGeometryHud(const QPointF& anchorScene, const QString& label);
    void clearGeometryHud();
    QPointF computeSmartMoveSnap(const QString& movingId, const QRectF& candidateRect, bool disableSnap);
    QRectF computeSmartResizeSnap(const QString& resizingId, const QRectF& r, HandleId handle, bool disableSnap);
    HandleId hitTestHandle(const QPointF& scenePos) const;
    bool hitTestCalendarSubPart(const QPointF& scenePos, QString& outObjId, QString& outPart, QRectF& outSceneRect) const;
    void updateSubPartOverlay();
    void clearSubPartOverlay();

    CanvasTool activeTool_ = CanvasTool::Select;
    QString selectedObjectId_;
    QStringList selectedObjectIds_;
    bool lastTextCreateWasPoint_ = false;
    QString activeSubPartObjId_;
    QString activeSubPartKey_;
    bool draggingCreate_ = false;
    QPointF dragStartScene_;
    class QGraphicsRectItem* rubberBand_ = nullptr;

    // Smooth scene-owned marquee selection (replaces laggy QGraphicsView::RubberBandDrag)
    bool marqueeSelecting_ = false;
    QPointF marqueeStartScene_;
    QStringList marqueeBaseIds_;
    class QGraphicsRectItem* marqueeBox_ = nullptr;

    // Hover outline
    class QGraphicsRectItem* hoverBox_ = nullptr;
    QString hoveredObjectId_;

    // Calendar / Legend sub-part selection highlight
    class QGraphicsRectItem* subPartBox_ = nullptr;
    class QGraphicsRectItem* subPartBadgeBg_ = nullptr;
    class QGraphicsSimpleTextItem* subPartBadgeTxt_ = nullptr;

    // Drop target highlight for smart drag-and-drop onto image slots
    class QGraphicsRectItem* dropTargetBox_ = nullptr;
    class QGraphicsSimpleTextItem* dropTargetLbl_ = nullptr;
    QString dropTargetId_;

    // Zoom-invariant 8-handle resize + rotation overlay
    class QGraphicsRectItem* selBox_ = nullptr;
    QVector<class QGraphicsRectItem*> handles_;
    class QGraphicsLineItem* rotStem_ = nullptr;
    class QGraphicsEllipseItem* rotHandle_ = nullptr;
    HandleId activeHandle_ = HandleId::None;
    QGraphicsItem* resizeTarget_ = nullptr;
    QRectF resizeStartRect_;
    QSizeF resizeStartLocalSize_;
    QPointF resizeStartCenterScene_;
    QRectF resizeCurrentUnrotRect_;
    QPointF resizeHandleGrabOffsetScene_;
    QPointF rotateCenterScene_;
    QHash<QString, QRectF> multiResizeStartRects_;
    double resizeStartRotDeg_ = 0.0;
    double currentRotAngleDeg_ = 0.0;
    bool resizing_ = false;
    bool rotating_ = false;

    // Multi-select drag, Shift axis-lock & Alt clone-drag
    QPointF moveDragStartScene_;
    QHash<QString, QPointF> moveStartPositions_;
    bool moveTracking_ = false;
    bool altCloning_ = false;
    QString altCloneSrcId_;
    QPointF altCloneStartPos_;

    // Direct on-canvas image crop/pan mode
    QString cropEditingId_;
    bool cropDragging_ = false;
    QPointF cropDragStartScene_;
    class QGraphicsRectItem* cropBox_ = nullptr;
    QVector<class QGraphicsLineItem*> cropThirdsLines_;
    int cropStartL_ = 0, cropStartT_ = 0, cropStartR_ = 0, cropStartB_ = 0;
    int cropCurL_ = 0, cropCurT_ = 0, cropCurR_ = 0, cropCurB_ = 0;

    // Per-page object metadata caches for interactive overlays
    QHash<QString, std::array<int, 4>> imageCrops_;
    QHash<QString, bool> imageHasAsset_;
    QHash<QString, double> objectRotations_;
    QHash<QString, QString> objectGroups_;
    QHash<QString, QString> objectTextModes_;
    QHash<QString, double> objectTextPadsMm_;
    QHash<QString, QString> objectTextVAligns_;
    QHash<QString, bool> objectIsSubLabel_;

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
    // Cache by estimated KiB instead of number of photos.
    QCache<QString,QPixmap> imageCache_{48*1024};
    QCache<QString,QImage> decodedImageCache_{96*1024};
    QSet<QString> proportional_;
    QHash<QString, QGraphicsItem*> itemById_;
};

} // namespace omega::canvas
