#include "gui/widgets/cytesi_button.h"

#include <QPainter>
#include <QPen>

#include "gui/widgets/color.h"

namespace bt::gui {

namespace {

constexpr int kFadeMs = 150;
constexpr int kMinimumHeight = 32;
constexpr qreal kCornerRadius = 5.0;

}  // namespace

CytesiButton::CytesiButton(const QString& text, Kind kind, QWidget* parent) : QPushButton(text, parent) {
    setMinimumHeight(kMinimumHeight);
    setCursor(Qt::PointingHandCursor);
    QFont bold = font();
    bold.setBold(true);
    setFont(bold);

    animation_.setDuration(kFadeMs);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        currentColor_ = value.value<QColor>();
        update();
    });
    SetKind(kind);
}

void CytesiButton::SetKind(Kind kind) {
    switch (kind) {
        case Kind::Normal:
            idleColor_ = QColor(kColorWhite);
            hoverColor_ = QColor(kColorGrayHover);
            pressedColor_ = QColor(kColorGrayMiddle);
            textColor_ = QColor(kColorBlack);
            break;
        case Kind::Positive:
            idleColor_ = QColor(kColorPass);
            hoverColor_ = QColor(kColorPassHover);
            pressedColor_ = QColor(kColorPassPressed);
            textColor_ = QColor(kColorWhite);
            break;
        case Kind::Negative:
            idleColor_ = QColor(kColorFail);
            hoverColor_ = QColor(kColorFailHover);
            pressedColor_ = QColor(kColorFailPressed);
            textColor_ = QColor(kColorWhite);
            break;
    }
    animation_.stop();
    currentColor_ = underMouse() ? hoverColor_ : idleColor_;
    update();
}

void CytesiButton::FadeTo(const QColor& color) {
    animation_.stop();
    animation_.setStartValue(currentColor_);
    animation_.setEndValue(color);
    animation_.start();
}

void CytesiButton::enterEvent(QEnterEvent* event) {
    FadeTo(hoverColor_);
    QPushButton::enterEvent(event);
}

void CytesiButton::leaveEvent(QEvent* event) {
    FadeTo(idleColor_);
    QPushButton::leaveEvent(event);
}

void CytesiButton::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QColor fill = currentColor_;
    QColor text = textColor_;
    QColor border(kColorBlack);
    if (!isEnabled()) {
        fill = QColor(kColorGrayLight);
        text = QColor(kColorDisabledText);
        border = QColor(kColorGrayMiddle);
    } else if (isDown()) {
        fill = pressedColor_;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(QPen(border, hasFocus() ? 3 : 2));
    painter.drawRoundedRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5), kCornerRadius, kCornerRadius);
    painter.setPen(text);
    painter.drawText(rect(), Qt::AlignCenter, this->text());
}

}  // namespace bt::gui
