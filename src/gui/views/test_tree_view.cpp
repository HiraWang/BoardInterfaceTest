#include "gui/views/test_tree_view.h"

#include <QHeaderView>
#include <algorithm>

#include "gui/widgets/color.h"

namespace bt::gui {

TestTreeView::TestTreeView(QWidget* parent)
    : CytesiCard("品質檢測樹狀清單 (板卡 → IC → 零件)", parent),
      tree_(new CytesiTree(this)),
      detail_(new QLabel(this)) {
    tree_->setObjectName("testTree");
    QStringList headings;
    for (const std::string& heading : ReportColumns()) headings << QString::fromStdString(heading);
    tree_->setHeaderLabels(headings);
    const int widths[] = {260, 80, 150, 70, 90, 80};
    for (int col = 0; col < 6; ++col) tree_->setColumnWidth(col, widths[col]);
    tree_->header()->setStretchLastSection(true);
    Content()->addWidget(tree_, 1);

    detail_->setObjectName("testDetail");
    detail_->setTextFormat(Qt::PlainText);
    detail_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detail_->setWordWrap(true);
    detail_->hide();
    Content()->addWidget(detail_);
    connect(tree_, &QTreeWidget::itemSelectionChanged, this, &TestTreeView::ShowDetail);
}

void TestTreeView::SetTable(const ReportTable& table) {
    table_ = table;
    rows_.clear();
    itemCount_ = 0;
    tree_->clear();

    QTreeWidgetItem* board = nullptr;
    QTreeWidgetItem* device = nullptr;
    for (const ReportRow& row : table_.rows) {
        QTreeWidgetItem* item = nullptr;
        switch (row.level) {
            case RowLevel::Board:
                item = new QTreeWidgetItem(tree_);
                board = item;
                break;
            case RowLevel::Device:
                item = new QTreeWidgetItem(board);
                device = item;
                break;
            case RowLevel::Component:
                item = new QTreeWidgetItem(device);
                break;
        }
        for (size_t col = 0; col < row.cells.size(); ++col) {
            const int column = static_cast<int>(col);
            item->setText(column, QString::fromStdString(row.cells[col]));
            if (col != 0 && col != kReportDescriptionColumn) item->setTextAlignment(column, Qt::AlignCenter);
        }
        rows_.push_back(item);
        itemCount_ = std::max(itemCount_, row.itemIndex + 1);
    }
    for (size_t i = 0; i < rows_.size(); ++i) ShowRow(i, -1);
    tree_->expandAll();
    ShowDetail();
}

void TestTreeView::UpdateTable(const ReportTable& table, int runningItem) {
    table_ = table;
    for (size_t i = 0; i < rows_.size() && i < table_.rows.size(); ++i) ShowRow(i, runningItem);
    ShowDetail();
}

void TestTreeView::ShowRow(size_t index, int runningItem) {
    const ReportRow& row = table_.rows[index];
    QTreeWidgetItem* item = rows_[index];
    const int resultColumn = static_cast<int>(kReportResultColumn);
    const int descriptionColumn = static_cast<int>(kReportDescriptionColumn);
    item->setText(resultColumn, QString::fromStdString(row.cells[kReportResultColumn]));
    item->setText(descriptionColumn, QString::fromStdString(row.cells[kReportDescriptionColumn]));
    item->setToolTip(descriptionColumn, item->text(descriptionColumn));

    if (row.itemIndex >= 0 && row.itemIndex == runningItem) {
        item->setText(resultColumn, "測試中");
        item->setText(descriptionColumn, "");
        CytesiTree::SetRowColor(item, kColorRunningFill, kColorRunningText, true);
        tree_->scrollToItem(item);
        return;
    }
    if (!row.enabled) {
        item->setText(resultColumn, "SKIP");
        item->setText(descriptionColumn, "config 停用");
        CytesiTree::SetRowColor(item, kColorSkipFill, kColorSkipText, false);
        return;
    }
    // A failure is certain at once; anything else only when all results below the row are there.
    if (row.pending && row.outcome != Outcome::Fail) {
        item->setText(resultColumn, "");
        item->setText(descriptionColumn, "");
        CytesiTree::SetRowColor(item, kColorGrayLight, kColorBlack, row.level == RowLevel::Board);
        return;
    }
    if (row.incomplete) {
        CytesiTree::SetRowColor(item, kColorRunningFill, kColorRunningText, true);
        return;
    }
    switch (row.outcome) {
        case Outcome::Pass:
            CytesiTree::SetRowColor(item, kColorPassFill, kColorPassText, true);
            break;
        case Outcome::Fail:
            CytesiTree::SetRowColor(item, kColorFailFill, kColorFailText, true);
            break;
        case Outcome::Skip:
            CytesiTree::SetRowColor(item, kColorSkipFill, kColorSkipText, false);
            break;
    }
}

void TestTreeView::ShowFirstFailure() {
    QTreeWidgetItem* failedDevice = nullptr;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const ReportRow& row = table_.rows[i];
        if (row.level == RowLevel::Board) continue;
        if (row.level == RowLevel::Device && failedDevice != nullptr) break;  // the IC itself failed
        if (row.outcome != Outcome::Fail) continue;
        if (row.level == RowLevel::Component) {
            tree_->scrollToItem(rows_[i], QAbstractItemView::PositionAtCenter);
            return;
        }
        failedDevice = rows_[i];
    }
    if (failedDevice != nullptr) tree_->scrollToItem(failedDevice, QAbstractItemView::PositionAtCenter);
}

void TestTreeView::ShowDetail() {
    const QList<QTreeWidgetItem*> selected = tree_->selectedItems();
    if (selected.size() != 1) {
        detail_->hide();
        return;
    }
    const QString description = selected[0]->text(static_cast<int>(kReportDescriptionColumn));
    detail_->setText(selected[0]->text(0) + "：" + description);
    detail_->setVisible(!description.isEmpty());
}

std::vector<bool> TestTreeView::SelectedItems() const {
    if (tree_->selectedItems().isEmpty()) return {};
    std::vector<bool> flags(static_cast<size_t>(itemCount_), false);
    bool boardSelected = false;
    bool deviceSelected = false;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const ReportRow& row = table_.rows[i];
        const bool selected = rows_[i]->isSelected();
        if (row.level == RowLevel::Board) {
            boardSelected = selected;
            deviceSelected = false;
        } else if (row.level == RowLevel::Device) {
            deviceSelected = selected;
        }
        if (row.itemIndex >= 0 && (selected || boardSelected || deviceSelected)) {
            flags[static_cast<size_t>(row.itemIndex)] = true;
        }
    }
    return flags;
}

}  // namespace bt::gui
