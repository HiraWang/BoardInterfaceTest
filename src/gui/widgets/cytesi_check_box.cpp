#include "gui/widgets/cytesi_check_box.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include "gui/widgets/color.h"

namespace bt::gui {

namespace {

constexpr int kBoxSize = 18;
constexpr int kGap = 7;

}  // namespace

CytesiCheckBox::CytesiCheckBox(const QString& text, QWidget* parent) : QCheckBox(text, parent) {
    setCursor(Qt::PointingHandCursor);
}

QSize CytesiCheckBox::sizeHint() const {
    return QSize(kBoxSize + kGap + fontMetrics().horizontalAdvance(text()) + 4, 32);
}

bool CytesiCheckBox::hitButton(const QPoint& pos) const { return rect().contains(pos); }

void CytesiCheckBox::mousePressEvent(QMouseEvent* event) {
    // Qt sets this attribute on Tab but does not clear it when the mouse is used again.
    window()->setAttribute(Qt::WA_KeyboardFocusChange, false);
    update();
    QCheckBox::mousePressEvent(event);
}

void CytesiCheckBox::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QColor border(kColorBlack);
    QColor fill(kColorWhite);
    QColor label(kColorBlack);
    if (isChecked()) fill = QColor(kColorPass);
    if (!isEnabled()) {
        border = QColor(kColorGrayMiddle);
        label = QColor(kColorDisabledText);
        fill = QColor(isChecked() ? kColorGrayMiddle : kColorGrayLight);
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF box(1.0, (height() - kBoxSize) / 2.0, kBoxSize, kBoxSize);
    painter.setBrush(fill);
    // Only focus reached with the keyboard is marked; a clicked widget goes back to its normal border.
    const bool keyboardFocus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
    painter.setPen(QPen(border, keyboardFocus ? 3 : 2));
    painter.drawRoundedRect(box, 3.0, 3.0);
    if (isChecked()) {
        QPolygonF tick;
        tick << box.topLeft() + QPointF(4.0, 9.5) << box.topLeft() + QPointF(7.5, 13.0)
             << box.topLeft() + QPointF(14.0, 5.5);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(kColorWhite), 2.5));
        painter.drawPolyline(tick);
    }
    painter.setPen(label);
    painter.drawText(rect().adjusted(kBoxSize + kGap, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
}

}  // namespace bt::gui
