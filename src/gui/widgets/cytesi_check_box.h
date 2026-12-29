#pragma once

#include <QCheckBox>
#include <QString>

namespace bt::gui {

class CytesiCheckBox : public QCheckBox {
    Q_OBJECT

public:
    explicit CytesiCheckBox(const QString& text, QWidget* parent = nullptr);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool hitButton(const QPoint& pos) const override;
};

}  // namespace bt::gui
