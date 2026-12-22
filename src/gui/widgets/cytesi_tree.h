#pragma once

#include <QTreeWidget>

namespace bt::gui {

// Tree table; several rows can be selected.
class CytesiTree : public QTreeWidget {
    Q_OBJECT

public:
    explicit CytesiTree(QWidget* parent = nullptr);

    // Colours one row, all columns.
    static void SetRowColor(QTreeWidgetItem* item, const char* fill, const char* text, bool bold);
};

}  // namespace bt::gui
