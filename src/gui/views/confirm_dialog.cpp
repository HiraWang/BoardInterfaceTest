#include "gui/views/confirm_dialog.h"

#include "gui/widgets/cytesi_button.h"

namespace bt::gui {

ConfirmDialog::ConfirmDialog(const QString& item, const QString& question, QWidget* parent)
    : CytesiDialog("人工確認", item, question, parent) {
    CytesiButton* yes = new CytesiButton("YES", CytesiButton::Kind::Positive, this);
    CytesiButton* no = new CytesiButton("NO", CytesiButton::Kind::Negative, this);
    CytesiButton* stop = new CytesiButton("停止測試", CytesiButton::Kind::Normal, this);
    yes->setObjectName("confirmYes");
    no->setObjectName("confirmNo");
    stop->setObjectName("confirmStop");
    for (CytesiButton* button : {yes, no}) {
        QFont large = button->font();
        large.setPointSize(20);
        button->setFont(large);
        button->setMinimumHeight(76);
    }
    stop->setMinimumHeight(76);
    for (CytesiButton* button : {yes, no, stop}) {
        // Enter must not answer a question nobody has looked at.
        button->setAutoDefault(false);
        button->setFocusPolicy(Qt::NoFocus);
    }
    connect(yes, &QPushButton::clicked, this, &QDialog::accept);
    connect(no, &QPushButton::clicked, this, &QDialog::reject);
    connect(stop, &QPushButton::clicked, this, &ConfirmDialog::StopRequested);
    Buttons()->addWidget(yes, 3);
    Buttons()->addWidget(no, 3);
    Buttons()->addWidget(stop, 1);
}

}  // namespace bt::gui
