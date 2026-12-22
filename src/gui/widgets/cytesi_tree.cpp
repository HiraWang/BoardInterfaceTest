#include "gui/widgets/cytesi_tree.h"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QHeaderView>

#include "gui/widgets/color.h"

namespace bt::gui {

CytesiTree::CytesiTree(QWidget* parent) : QTreeWidget(parent) {
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setUniformRowHeights(true);
    setAllColumnsShowFocus(true);
    header()->setDefaultAlignment(Qt::AlignCenter);
    setStyleSheet(
        QString("QTreeWidget { background: %1; color: %2; border: 2px solid %2; border-radius: 5px; }"
                "QTreeWidget::item { height: 26px; }"
                "QTreeWidget::item:selected { background: %3; color: %4; }"
                "QHeaderView::section { background: %5; color: %4; border: 0px;"
                " border-right: 1px solid %6; padding: 5px; font-weight: bold; }")
            .arg(kColorGrayLight, kColorBlack, kColorSelection, kColorWhite, kColorGrayDark, kColorGrayMiddle));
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
