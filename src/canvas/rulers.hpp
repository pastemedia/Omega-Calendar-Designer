#pragma once

#include <QWidget>

class QGraphicsView;

namespace omega::canvas {

class RulerWidget : public QWidget {
    Q_OBJECT

public:
    enum class Orientation { Horizontal, Vertical };

    RulerWidget(Orientation orientation, QGraphicsView* view, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Orientation orientation_;
    QGraphicsView* view_ = nullptr;
};

} // namespace omega::canvas
