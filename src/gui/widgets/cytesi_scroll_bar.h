#pragma once

#include <QAbstractScrollArea>
#include <QScrollBar>

namespace bt::gui {

// Scroll bar with a white handle on a dark track, no arrow buttons. Hovering or pressing changes the fill inside the
// white border, with the colours of CytesiButton.
class CytesiScrollBar : public QScrollBar {
    Q_OBJECT

public:
    CytesiScrollBar(Qt::Orientation orientation, QAbstractScrollArea* area, int frameRadius);

    // Replaces both scroll bars of `area`. `frameRadius` is the border-radius of its frame, which the corners follow.
    static void Install(QAbstractScrollArea* area, int frameRadius = 5);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QAbstractScrollArea* area_;
    int frameRadius_;
};

}  // namespace bt::gui
