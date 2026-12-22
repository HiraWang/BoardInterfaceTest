#pragma once

#include <QColor>
#include <QPushButton>
#include <QString>
#include <QVariantAnimation>

namespace bt::gui {

// Rounded push button whose colour fades while the mouse is over it.
class CytesiButton : public QPushButton {
    Q_OBJECT

public:
    enum class Kind { Normal, Positive, Negative };

    explicit CytesiButton(const QString& text, Kind kind = Kind::Normal, QWidget* parent = nullptr);

    void SetKind(Kind kind);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void FadeTo(const QColor& color);

    QColor idleColor_;
    QColor hoverColor_;
    QColor pressedColor_;
    QColor textColor_;
    QColor currentColor_;
    QVariantAnimation animation_;
};

}  // namespace bt::gui
