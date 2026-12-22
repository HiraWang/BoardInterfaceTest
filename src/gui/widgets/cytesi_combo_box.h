#pragma once

#include <QComboBox>

namespace bt::gui {

class CytesiComboBox : public QComboBox {
    Q_OBJECT

public:
    explicit CytesiComboBox(QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;
    // A wheel turn over the closed box must not change the port by accident.
    void wheelEvent(QWheelEvent* event) override;
};

}  // namespace bt::gui
