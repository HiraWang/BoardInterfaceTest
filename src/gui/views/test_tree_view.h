#pragma once

#include <QLabel>
#include <QTreeWidgetItem>
#include <vector>

#include "core/report.h"
#include "gui/widgets/cytesi_card.h"
#include "gui/widgets/cytesi_tree.h"

namespace bt::gui {

// Board -> IC -> component list, the same rows as the report.
class TestTreeView : public CytesiCard {
    Q_OBJECT

public:
    explicit TestTreeView(QWidget* parent = nullptr);

    // Rebuilds the list for a new config.
    void SetTable(const ReportTable& table);
    // Shows new results of the same config. `runningItem` is the QcRunner::Items() entry in progress, -1 for none.
    void UpdateTable(const ReportTable& table, int runningItem);

    // Scrolls to the first component or IC that failed, if any.
    void ShowFirstFailure();

    // One flag per item, for RunOptions::selected; a selected board or IC includes everything below it. Empty when no
    // row is selected.
    std::vector<bool> SelectedItems() const;

private:
    void ShowRow(size_t index, int runningItem);
    void ShowDetail();

    CytesiTree* tree_;
    QLabel* detail_;  // full description of the current row
    ReportTable table_;
    std::vector<QTreeWidgetItem*> rows_;  // one per table_.rows
    int itemCount_ = 0;
};

}  // namespace bt::gui
