#pragma once

#include <QColor>
#include <QPushButton>
#include <QString>
#include <QVariantAnimation>

namespace bt::gui {

// Rounded push button whose colour and border width fade while the mouse is over it.
class CytesiButton : public QPushButton {
    Q_OBJECT

public:
    enum class Kind { Normal, Positive, Negative };

    explicit CytesiButton(const QString& text, Kind kind = Kind::Normal, QWidget* parent = nullptr);

    void SetKind(Kind kind);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void FadeTo(const QColor& color);
    // Fades the border to the width that fits the current mouse, press and focus state.
    void UpdateBorder();

    QColor idleColor_;
    QColor hoverColor_;
    QColor pressedColor_;
    QColor textColor_;
    QColor currentColor_;
    QVariantAnimation animation_;
    qreal borderWidth_;
    qreal borderTarget_;
    QVariantAnimation borderAnimation_;
};

}  // namespace bt::gui
