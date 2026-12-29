#include "gui/widgets/cytesi_button.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPen>

#include "gui/widgets/color.h"

namespace bt::gui {

namespace {

constexpr int kFadeMs = 150;
constexpr int kMinimumHeight = 32;
constexpr qreal kCornerRadius = 5.0;
constexpr qreal kBorderWidth = 2.0;
constexpr qreal kThickBorderWidth = 3.0;

}  // namespace

CytesiButton::CytesiButton(const QString& text, Kind kind, QWidget* parent)
    : QPushButton(text, parent), borderWidth_(kBorderWidth), borderTarget_(kBorderWidth) {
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
    borderAnimation_.setDuration(kFadeMs);
    connect(&borderAnimation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        borderWidth_ = value.toReal();
        update();
    });
    connect(this, &QPushButton::pressed, this, &CytesiButton::UpdateBorder);
    connect(this, &QPushButton::released, this, &CytesiButton::UpdateBorder);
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

void CytesiButton::UpdateBorder() {
    // Focus counts only when reached with the keyboard, so that a clicked button goes back to its normal border once
    // the mouse has left it.
    const bool keyboardFocus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
    const bool thick = isEnabled() && (underMouse() || isDown() || keyboardFocus);
    const qreal target = thick ? kThickBorderWidth : kBorderWidth;
    if (target == borderTarget_) return;
    borderTarget_ = target;
    borderAnimation_.stop();
    borderAnimation_.setStartValue(borderWidth_);
    borderAnimation_.setEndValue(target);
    borderAnimation_.start();
}

void CytesiButton::focusInEvent(QFocusEvent* event) {
    QPushButton::focusInEvent(event);
    UpdateBorder();
}

void CytesiButton::focusOutEvent(QFocusEvent* event) {
    QPushButton::focusOutEvent(event);
    UpdateBorder();
}

void CytesiButton::changeEvent(QEvent* event) {
    QPushButton::changeEvent(event);
    if (event->type() == QEvent::EnabledChange) UpdateBorder();
}

void CytesiButton::enterEvent(QEnterEvent* event) {
    FadeTo(hoverColor_);
    UpdateBorder();
    QPushButton::enterEvent(event);
}

void CytesiButton::leaveEvent(QEvent* event) {
    FadeTo(idleColor_);
    UpdateBorder();
    QPushButton::leaveEvent(event);
}

void CytesiButton::mousePressEvent(QMouseEvent* event) {
    // Qt sets this attribute on Tab but does not clear it when the mouse is used again.
    window()->setAttribute(Qt::WA_KeyboardFocusChange, false);
    QPushButton::mousePressEvent(event);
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
    painter.setPen(QPen(border, isEnabled() ? borderWidth_ : kBorderWidth));
    painter.drawRoundedRect(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5), kCornerRadius, kCornerRadius);
    painter.setPen(text);
    painter.drawText(rect(), Qt::AlignCenter, this->text());
}

}  // namespace bt::gui
