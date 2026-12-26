#include "canvas/canvas_view.hpp"

#include "canvas/calendar_scene.hpp"
#include "document/geometry.hpp"

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QGraphicsTextItem>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextCursor>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollBar>
#include <QUrl>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <QWheelEvent>

namespace omega::canvas {
namespace {
bool isSupportedImageFile(const QString& path) {
    QString ext = QFileInfo(path).suffix().toLower();
    return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "bmp" || ext == "svg";
}
} // namespace

CanvasView::CanvasView(QGraphicsScene* scene, QWidget* parent)
    : QGraphicsView(scene, parent) {
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setDragMode(QGraphicsView::NoDrag);
    // Defer until the click and selection have finished. Never shift the page
    // under the mouse while Qt is still dispatching that click.
    connect(scene,&QGraphicsScene::focusItemChanged,this,[this]{
        QTimer::singleShot(0,this,&CanvasView::updateTypingZoom);
    });
}

void CanvasView::updateTypingZoom() {
    if (!scene()) return;
    auto* item=dynamic_cast<QGraphicsTextItem*>(scene()->focusItem());
    if (!item || !(item->textInteractionFlags() & Qt::TextEditable)) {
        if (typingZoom_) fitPage();
        return;
    }
    if (!fitMode_ && !typingZoom_) return;
    const auto cursor=item->textCursor();
    const auto block=cursor.block();
    auto* layout=block.layout();
    if (!layout || !layout->lineCount()) return;
    const int pos=cursor.hasSelection()?0:cursor.positionInBlock();
    const auto line=layout->lineForTextPosition(pos);
    if (!line.isValid()) return;
    const double size=std::max(1,item->font().pixelSize());
    if (fitMode_ && size*transform().m11()>=15.0) return;
    zoomBy(23.0/(size*transform().m11()));
    typingZoom_=true;
    auto point=item->mapToScene(layout->position()+QPointF(line.cursorToX(pos),line.y()+line.height()/2));
    // Leave space to type toward the right of the caret.
    point.rx()+=viewport()->width()*0.28/transform().m11();
    centerOn(point);
}

void CanvasView::fitPage() {
    if (!scene() || scene()->sceneRect().isEmpty()) return;
    typingZoom_ = false;
    fitMode_ = true;
    fitInView(scene()->sceneRect(), Qt::KeepAspectRatio);
    emit viewportTransformed();
}

void CanvasView::zoomBy(double factor) {
    typingZoom_ = false;
    fitMode_ = false;
    const double current = transform().m11();
    const double target = std::clamp(current * factor, 0.025, 12.0);
    scale(target / current, target / current);
    emit viewportTransformed();
}

void CanvasView::actualSize() {
    typingZoom_ = false;
    fitMode_ = false;
    resetTransform();
    emit viewportTransformed();
}

void CanvasView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        const int delta = event->angleDelta().y();
        if (delta) zoomBy(std::pow(1.15, delta / 120.0));
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
    emit viewportTransformed();
}

void CanvasView::mousePressEvent(QMouseEvent* event) {
    const bool hand = dragMode() == QGraphicsView::ScrollHandDrag;
    if (event->button() == Qt::MiddleButton || ((hand || spacePanning_) && event->button() == Qt::LeftButton)) {
        midPanning_ = true;
        lastPanPos_ = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    if (auto* cs = qobject_cast<CalendarScene*>(scene())) {
        if (cs->activeTool() == CanvasTool::Zoom &&
            (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
            bool zoomOut = (event->button() == Qt::RightButton) ||
                           ((event->modifiers() & Qt::AltModifier) != 0);
            zoomBy(zoomOut ? 1.0 / 1.25 : 1.25);
            event->accept();
            return;
        }
    }
    QGraphicsView::mousePressEvent(event);
}

void CanvasView::mouseMoveEvent(QMouseEvent* event) {
    if (midPanning_) {
        QPoint delta = event->pos() - lastPanPos_;
        lastPanPos_ = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        emit viewportTransformed();
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void CanvasView::mouseReleaseEvent(QMouseEvent* event) {
    if (midPanning_) {
        midPanning_ = false;
        setCursor((spacePanning_ || dragMode() == QGraphicsView::ScrollHandDrag)
                      ? Qt::OpenHandCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void CanvasView::keyPressEvent(QKeyEvent* event) {
    // Allow inline text editing to receive keys normally when a text item has focus
    if (scene() && scene()->focusItem()) {
        QGraphicsView::keyPressEvent(event);
        return;
    }

    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spacePanning_ = true;
        setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }

    bool ctrl = (event->modifiers() & Qt::ControlModifier) != 0;
    bool shift = (event->modifiers() & Qt::ShiftModifier) != 0;
    bool alt = (event->modifiers() & Qt::AltModifier) != 0;
    double step = alt ? 0.5 : (shift ? 5.0 : 1.0);
    switch (event->key()) {
        case Qt::Key_Escape:
            emit escapeRequested();
            event->accept();
            return;
        case Qt::Key_Left:  emit nudgeRequested(-step, 0.0); event->accept(); return;
        case Qt::Key_Right: emit nudgeRequested(step, 0.0);  event->accept(); return;
        case Qt::Key_Up:    emit nudgeRequested(0.0, -step); event->accept(); return;
        case Qt::Key_Down:  emit nudgeRequested(0.0, step);  event->accept(); return;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            emit deleteRequested();
            event->accept();
            return;
        case Qt::Key_V:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Select)); event->accept(); return; }
            break;
        case Qt::Key_R:
        case Qt::Key_U:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Rect)); event->accept(); return; }
            break;
        case Qt::Key_E:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Ellipse)); event->accept(); return; }
            break;
        case Qt::Key_T:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Text)); event->accept(); return; }
            break;
        case Qt::Key_I:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Image)); event->accept(); return; }
            break;
        case Qt::Key_C:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Crop)); event->accept(); return; }
            break;
        case Qt::Key_G:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::CalendarGrid)); event->accept(); return; }
            break;
        case Qt::Key_H:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Hand)); event->accept(); return; }
            break;
        case Qt::Key_Z:
            if (!ctrl && !alt) { emit toolHotkeyRequested(static_cast<int>(CanvasTool::Zoom)); event->accept(); return; }
            break;
        default:
            break;
    }
    QGraphicsView::keyPressEvent(event);
}

void CanvasView::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spacePanning_ = false;
        if (!midPanning_) setCursor(Qt::ArrowCursor);
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

void CanvasView::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasFormat("application/x-omega-vector")) {
        event->acceptProposedAction();
        return;
    }
    if (event->mimeData()->hasUrls()) {
        for (const auto& url : event->mimeData()->urls()) {
            if (url.isLocalFile() && isSupportedImageFile(url.toLocalFile())) {
                event->acceptProposedAction();
                return;
            }
        }
    }
    QGraphicsView::dragEnterEvent(event);
}

void CanvasView::dragMoveEvent(QDragMoveEvent* event) {
    if (event->mimeData()->hasFormat("application/x-omega-vector")) {
        event->acceptProposedAction();
        return;
    }
    if (event->mimeData()->hasUrls()) {
        bool hasImg = false;
        for (const auto& url : event->mimeData()->urls()) {
            if (url.isLocalFile() && isSupportedImageFile(url.toLocalFile())) {
                hasImg = true;
                break;
            }
        }
        if (hasImg) {
            if (auto* cs = qobject_cast<CalendarScene*>(scene())) {
                QPointF sp = mapToScene(event->position().toPoint());
                QString slotId = cs->findImageSlotAt(sp);
                if (!slotId.isEmpty()) cs->highlightDropTarget(slotId);
                else cs->clearDropTargetHighlight();
            }
            event->acceptProposedAction();
            return;
        }
    }
    QGraphicsView::dragMoveEvent(event);
}

void CanvasView::dragLeaveEvent(QDragLeaveEvent* event) {
    if (auto* cs = qobject_cast<CalendarScene*>(scene())) {
        cs->clearDropTargetHighlight();
    }
    QGraphicsView::dragLeaveEvent(event);
}

void CanvasView::dropEvent(QDropEvent* event) {
    auto* cs = qobject_cast<CalendarScene*>(scene());
    if (cs) cs->clearDropTargetHighlight();
    if (event->mimeData()->hasFormat("application/x-omega-vector")) {
        const auto point=mapToScene(event->position().toPoint())/CalendarScene::kPxPerMm;
        emit assetDropped(QString::fromUtf8(event->mimeData()->data("application/x-omega-vector").left(128)),
                          document::mmToUm(point.x()),document::mmToUm(point.y()));
        event->acceptProposedAction();
        return;
    }
    if (event->mimeData()->hasUrls()) {
        QPointF sp = mapToScene(event->position().toPoint());
        int64_t xUm = document::mmToUm(sp.x() / CalendarScene::kPxPerMm);
        int64_t yUm = document::mmToUm(sp.y() / CalendarScene::kPxPerMm);
        for (const auto& url : event->mimeData()->urls()) {
            QString local = url.toLocalFile();
            if (url.isLocalFile() && isSupportedImageFile(local)) {
                QString slotId = cs ? cs->findImageSlotAt(sp) : QString();
                if (!slotId.isEmpty()) {
                    emit imageFileDroppedOnObject(slotId, local);
                } else {
                    emit imageFileDropped(local, xUm, yUm);
                }
                event->acceptProposedAction();
                return;
            }
        }
    }
    QGraphicsView::dropEvent(event);
}

void CanvasView::scrollContentsBy(int dx, int dy) {
    QGraphicsView::scrollContentsBy(dx, dy);
    emit viewportTransformed();
}

void CanvasView::focusOutEvent(QFocusEvent* event) {
    if (spacePanning_ || midPanning_) {
        spacePanning_ = midPanning_ = false;
        unsetCursor();
    }
    QGraphicsView::focusOutEvent(event);
}

void CanvasView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    // A fit can change scrollbar visibility. Let the layout settle before refitting.
    if (fitMode_ && !refitQueued_) {
        refitQueued_ = true;
        QTimer::singleShot(0, this, [this] {
            refitQueued_ = false;
            if (fitMode_) fitPage();
        });
    }
    emit viewportTransformed();
}

} // namespace omega::canvas
