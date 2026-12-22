#include "gui/widgets/cytesi_card.h"

#include <QLabel>

#include "gui/widgets/color.h"

namespace bt::gui {

CytesiCard::CytesiCard(const QString& title, QWidget* parent) : QFrame(parent), layout_(new QVBoxLayout(this)) {
    setObjectName("CytesiCard");
    setStyleSheet(QString("#CytesiCard { background: %1; border: 2px solid %2; border-radius: 10px; }"
                          "QLabel { color: %2; background: transparent; }")
                      .arg(kColorGrayLight, kColorBlack));
    layout_->setContentsMargins(12, 8, 12, 10);
    layout_->setSpacing(6);
    if (!title.isEmpty()) {
        QLabel* heading = new QLabel(title, this);
        QFont bold = heading->font();
        bold.setBold(true);
        heading->setFont(bold);
        layout_->addWidget(heading);
    }
}

}  // namespace bt::gui
