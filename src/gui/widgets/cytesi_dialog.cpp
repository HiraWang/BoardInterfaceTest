#include "gui/widgets/cytesi_dialog.h"

#include <QLabel>
#include <QVBoxLayout>

#include "gui/widgets/color.h"
#include "gui/widgets/cytesi_button.h"

namespace bt::gui {

CytesiDialog::CytesiDialog(const QString& title, const QString& heading, const QString& message, QWidget* parent)
    : QDialog(parent), buttons_(new QHBoxLayout()) {
    setWindowTitle(title);
    setMinimumWidth(560);
    setStyleSheet(QString("QDialog { background: %1; } QLabel { color: %2; }").arg(kColorGrayLight, kColorBlack));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(18);
    if (!heading.isEmpty()) {
        QLabel* headingLabel = new QLabel(heading, this);
        headingLabel->setAlignment(Qt::AlignCenter);
        headingLabel->setTextFormat(Qt::PlainText);
        layout->addWidget(headingLabel);
    }
    QLabel* messageLabel = new QLabel(message, this);
    messageLabel->setAlignment(Qt::AlignCenter);
    messageLabel->setTextFormat(Qt::PlainText);
    messageLabel->setWordWrap(true);
    messageLabel->setMinimumHeight(90);
    QFont large = messageLabel->font();
    large.setPointSize(heading.isEmpty() ? 12 : 20);
    large.setBold(!heading.isEmpty());
    messageLabel->setFont(large);
    layout->addWidget(messageLabel, 1);
    buttons_->setSpacing(16);
    layout->addLayout(buttons_);
}

void CytesiDialog::ShowMessage(QWidget* parent, const QString& title, const QString& message) {
    CytesiDialog dialog(title, QString(), message, parent);
    CytesiButton* ok = new CytesiButton("OK", CytesiButton::Kind::Normal, &dialog);
    ok->setMinimumSize(120, 40);
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.Buttons()->addStretch(1);
    dialog.Buttons()->addWidget(ok);
    dialog.Buttons()->addStretch(1);
    dialog.exec();
}

}  // namespace bt::gui
