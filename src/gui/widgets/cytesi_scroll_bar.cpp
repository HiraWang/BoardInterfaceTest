#include "gui/widgets/cytesi_scroll_bar.h"

#include <QCursor>
#include <QPainter>
#include <QPainterPath>
#include <QSizeF>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTransform>
#include <algorithm>
#include <cmath>

#include "gui/widgets/color.h"

namespace bt::gui {

namespace {

constexpr qreal kBorderWidth = 2.0;

// Moves every edge of `rect`, in screen pixels, to a whole pixel.
QRectF AlignToScreen(const QRectF& rect) {
    return QRectF(QPointF(std::round(rect.left()), std::round(rect.top())),
                  QPointF(std::round(rect.right()), std::round(rect.bottom())));
}

// Sizes of the round corners; 0 x 0 is a square corner. The top left corner is never at the frame.
struct Corners {
    QSizeF topRight{0, 0};
    QSizeF bottomRight{0, 0};
    QSizeF bottomLeft{0, 0};
};

QSizeF Shrink(const QSizeF& size, qreal by) {
    return QSizeF(std::max(0.0, size.width() - by), std::max(0.0, size.height() - by));
}

QPainterPath RoundedPath(const QRectF& rect, const Corners& corners) {
    const QSizeF tr = corners.topRight;
    const QSizeF br = corners.bottomRight;
    const QSizeF bl = corners.bottomLeft;
    QPainterPath path(rect.topLeft());
    path.lineTo(rect.right() - tr.width(), rect.top());
    path.arcTo(QRectF(rect.right() - 2 * tr.width(), rect.top(), 2 * tr.width(), 2 * tr.height()), 90, -90);
    path.lineTo(rect.right(), rect.bottom() - br.height());
    path.arcTo(QRectF(rect.right() - 2 * br.width(), rect.bottom() - 2 * br.height(), 2 * br.width(), 2 * br.height()),
               0, -90);
    path.lineTo(rect.left() + bl.width(), rect.bottom());
    path.arcTo(QRectF(rect.left(), rect.bottom() - 2 * bl.height(), 2 * bl.width(), 2 * bl.height()), 270, -90);
    path.closeSubpath();
    return path;
}

}  // namespace

CytesiScrollBar::CytesiScrollBar(Qt::Orientation orientation, QAbstractScrollArea* area, int frameRadius)
    : QScrollBar(orientation, area), area_(area), frameRadius_(frameRadius) {
    // Only the sizes, paintEvent() draws the colours.
    setStyleSheet(
        "QScrollBar { border: 0px; }"
        "QScrollBar:vertical { width: 18px; }"
        "QScrollBar:horizontal { height: 18px; }"
        "QScrollBar::handle:vertical { min-height: 30px; }"
        "QScrollBar::handle:horizontal { min-width: 30px; }"
        "QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; }");
}

void CytesiScrollBar::Install(QAbstractScrollArea* area, int frameRadius) {
    area->setVerticalScrollBar(new CytesiScrollBar(Qt::Vertical, area, frameRadius));
    area->setHorizontalScrollBar(new CytesiScrollBar(Qt::Horizontal, area, frameRadius));
}

void CytesiScrollBar::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QStyleOptionSlider option;
    initStyleOption(&option);
    const QRect handle = style()->subControlRect(QStyle::CC_ScrollBar, &option, QStyle::SC_ScrollBarSlider, this);

    QColor fill(kColorWhite);
    if (isSliderDown()) {
        fill = QColor(kColorGrayMiddle);
    } else if (underMouse() && handle.contains(mapFromGlobal(QCursor::pos()))) {
        fill = QColor(kColorGrayHover);
    }

    // Draw in screen pixels: with display scaling (125 %) the style sheet leaves a gap of a partial pixel between
    // the handle and the edge of the track.
    QPainter painter(this);
    const QTransform toScreen = painter.deviceTransform();
    painter.setTransform(toScreen.inverted());
    const qreal scale = toScreen.m11();
    const qreal border = std::floor(kBorderWidth * scale);  // rounded like the style sheet borders
    painter.setRenderHint(QPainter::Antialiasing);

    // The inside of the frame, from the position of the frame itself: with display scaling this widget can start one
    // pixel further in, and the round corners must continue those of the frame.
    const QRectF frame = toScreen.mapRect(QRectF(mapFrom(area_, QPoint(0, 0)), area_->size()));
    const QRectF inside = AlignToScreen(frame).adjusted(border, border, -border, -border);

    // The frame is not aligned to whole pixels, so its corners have their centres between two pixels. Arcs around the
    // same centres keep the border equally thick; they reach at least to `inside`, and are clipped to it.
    const qreal outerRadius = frameRadius_ * scale;
    const qreal radius = std::max(0.0, outerRadius - border);
    const QRectF centres = frame.adjusted(outerRadius, outerRadius, -outerRadius, -outerRadius);
    const qreal left = std::max(radius, centres.left() - inside.left());
    const qreal top = std::max(radius, centres.top() - inside.top());
    const qreal right = std::max(radius, inside.right() - centres.right());
    const qreal bottom = std::max(radius, inside.bottom() - centres.bottom());
    const QRectF outline = centres.adjusted(-left, -top, right, bottom);

    // The black that stays visible is the border towards the content and the inside of the frame's round corners,
    // which this widget covers.
    const QRectF whole = AlignToScreen(toScreen.mapRect(QRectF(rect())));
    painter.fillRect(whole, QColor(kColorBlack));

    QRectF track = outline;
    Corners corners;
    corners.bottomRight = QSizeF(right, bottom);
    Corners trackCorners = corners;
    if (orientation() == Qt::Vertical) {
        corners.topRight = QSizeF(right, top);
        trackCorners.topRight = corners.topRight;
        track.setLeft(whole.left() + border);
        // With both bars visible, the bottom right corner of the frame is outside of them.
        if (area_->horizontalScrollBar()->isVisible()) {
            track.setBottom(whole.bottom());
            trackCorners.bottomRight = QSizeF(0, 0);
        }
    } else {
        corners.bottomLeft = QSizeF(left, bottom);
        trackCorners.bottomLeft = corners.bottomLeft;
        track.setTop(whole.top() + border);
        if (area_->verticalScrollBar()->isVisible()) {
            track.setRight(whole.right());
            trackCorners.bottomRight = QSizeF(0, 0);
        }
    }
    painter.setClipRect(inside);
    painter.fillPath(RoundedPath(track, trackCorners), QColor(kColorGrayDark));
    if (minimum() == maximum()) return;

    // The handle fills the track from side to side, and up to its end when scrolled there.
    QRectF outer = AlignToScreen(toScreen.mapRect(QRectF(handle)));
    if (orientation() == Qt::Vertical) {
        outer.setLeft(track.left());
        outer.setRight(track.right());
        if (outer.top() <= whole.top()) outer.setTop(track.top());
        if (outer.bottom() >= whole.bottom()) outer.setBottom(track.bottom());
    } else {
        outer.setTop(track.top());
        outer.setBottom(track.bottom());
        if (outer.left() <= whole.left()) outer.setLeft(track.left());
        if (outer.right() >= whole.right()) outer.setRight(track.right());
    }
    painter.fillPath(RoundedPath(outer, corners), QColor(kColorWhite));
    if (fill == QColor(kColorWhite)) return;

    Corners fillCorners;
    fillCorners.topRight = Shrink(corners.topRight, border);
    fillCorners.bottomRight = Shrink(corners.bottomRight, border);
    fillCorners.bottomLeft = Shrink(corners.bottomLeft, border);
    const QRectF visible = outer.intersected(inside);
    painter.fillPath(RoundedPath(visible.adjusted(border, border, -border, -border), fillCorners), fill);
}

}  // namespace bt::gui
