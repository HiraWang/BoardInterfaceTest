#include "gui/widgets/cytesi_tree.h"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QHeaderView>
#include <QPainter>
#include <QTransform>
#include <algorithm>
#include <cmath>

#include "gui/widgets/color.h"
#include "gui/widgets/cytesi_scroll_bar.h"

namespace bt::gui {

namespace {

// Draws the column separators itself: with display scaling (125 %), a 1 px border of the style sheet falls between
// two screen pixels, so some separators look sharp and others blurred.
class TreeHeader : public QHeaderView {
public:
    explicit TreeHeader(QWidget* parent) : QHeaderView(Qt::Horizontal, parent) {
        // Same as the header QTreeView creates by default.
        setSectionsMovable(true);
        setStretchLastSection(true);
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        QHeaderView::paintEvent(event);

        QPainter painter(viewport());
        const QTransform toScreen = painter.deviceTransform();
        const QTransform fromScreen = toScreen.inverted();
        const qreal lineWidth = std::max(1.0, std::round(toScreen.m11()));
        // No separator after the last column, the tree ends there.
        for (int visual = 0; visual < count() - 1; ++visual) {
            const int logical = logicalIndex(visual);
            if (isSectionHidden(logical)) continue;
            const int right = sectionViewportPosition(logical) + sectionSize(logical);
            QRectF line = toScreen.mapRect(QRectF(right, 0, 1, height()));
            line.setLeft(std::round(line.left()) - lineWidth);
            line.setWidth(lineWidth);
            painter.fillRect(fromScreen.mapRect(line), QColor(kColorGrayMiddle));
        }
    }
};

}  // namespace

CytesiTree::CytesiTree(QWidget* parent) : QTreeWidget(parent) {
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setUniformRowHeights(true);
    setAllColumnsShowFocus(true);
    CytesiScrollBar::Install(this);
    setHeader(new TreeHeader(this));
    header()->setDefaultAlignment(Qt::AlignCenter);
    setStyleSheet(QString("QTreeWidget { background: %1; color: %2; border: 2px solid %2; border-radius: 5px; }"
                          "QTreeWidget::corner { background: %5; border-top: 2px solid %2; }"
                          "QTreeWidget::item { height: 26px; }"
                          "QTreeWidget::item:selected { background: %3; color: %4; }"
                          "QHeaderView::section { background: %5; color: %4; border: 0px;"
                          " padding: 5px; font-weight: bold; }")
                      .arg(kColorGrayLight, kColorBlack, kColorSelection, kColorWhite, kColorGrayDark));
}

void CytesiTree::SetRowColor(QTreeWidgetItem* item, const char* fill, const char* text, bool bold) {
    QFont font = item->font(0);
    font.setBold(bold);
    for (int col = 0; col < item->columnCount(); ++col) {
        item->setBackground(col, QBrush(QColor(fill)));
        item->setForeground(col, QBrush(QColor(text)));
        item->setFont(col, font);
    }
}

}  // namespace bt::gui
