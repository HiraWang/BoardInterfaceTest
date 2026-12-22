#include "gui/widgets/cytesi_combo_box.h"

#include <QAbstractItemView>
#include <QPainter>
#include <QPolygonF>
#include <QWheelEvent>

#include "gui/widgets/color.h"
#include "gui/widgets/cytesi_scroll_bar.h"

namespace bt::gui {

CytesiComboBox::CytesiComboBox(QWidget* parent) : QComboBox(parent) {
    setMinimumHeight(32);
    // Before the style sheet: only a list that exists by then changes to the look of a drop-down list.
    CytesiScrollBar::Install(view(), 0);
    // combobox-popup: 0 opens the list below the box; the Fusion style would put it over the box.
    setStyleSheet(QString("QComboBox { background: %1; color: %2; border: 2px solid %2; border-radius: 5px;"
                          " padding: 0px 24px 0px 8px; combobox-popup: 0; }"
                          "QComboBox:hover { background: %3; }"
                          "QComboBox:disabled { background: %4; color: %5; border-color: %6; }"
                          "QComboBox::drop-down { border: 0px; width: 24px; }"
                          "QComboBox::down-arrow { image: none; }"
                          "QComboBox QAbstractItemView { background: %1; color: %2; border: 2px solid %2;"
                          " selection-background-color: %7; selection-color: %1; outline: none; }")
                      .arg(kColorWhite, kColorBlack, kColorGrayHover, kColorGrayLight, kColorDisabledText,
                           kColorGrayMiddle, kColorSelection));
    // Qt turned the scroll bar off when it created the list, because the Fusion style scrolls it in another way.
    view()->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
}

void CytesiComboBox::paintEvent(QPaintEvent* event) {
    QComboBox::paintEvent(event);

    // The style sheet can only show an image as the arrow, so draw one.
    const qreal x = width() - 15.0;
    const qreal y = height() / 2.0;
    QPolygonF arrow;
    arrow << QPointF(x - 5.0, y - 2.5) << QPointF(x + 5.0, y - 2.5) << QPointF(x, y + 3.5);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(isEnabled() ? kColorBlack : kColorGrayMiddle));
    painter.drawPolygon(arrow);
}

void CytesiComboBox::wheelEvent(QWheelEvent* event) { event->ignore(); }

}  // namespace bt::gui
