#pragma once

#include <QGraphicsView>
#include <QPointF>
#include <QString>

namespace omega::canvas {

class CanvasView : public QGraphicsView {
    Q_OBJECT

public:
    explicit CanvasView(QGraphicsScene* scene, QWidget* parent = nullptr);

    void fitPage();
    void zoomBy(double factor);
    void actualSize();

signals:
    void viewportTransformed();
    void assetDropped(const QString& id, int64_t x, int64_t y);
    void imageFileDropped(const QString& filePath, int64_t xUm, int64_t yUm);
    void imageFileDroppedOnObject(const QString& objectId, const QString& filePath);
    void nudgeRequested(double dxMm, double dyMm);
    void deleteRequested();
    void duplicateRequested();
    void toolHotkeyRequested(int tool);
    void zoomFitRequested();
    void zoomActualRequested();
    void escapeRequested();

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;
    void focusOutEvent(QFocusEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateTypingZoom();
    bool typingZoom_ = false;
    bool fitMode_ = true;
    bool refitQueued_ = false;
    bool spacePanning_ = false;
    bool midPanning_ = false;
    QPoint lastPanPos_;
};

} // namespace omega::canvas
