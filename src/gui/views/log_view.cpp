#include "gui/views/log_view.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QTime>

#include "gui/widgets/color.h"
#include "gui/widgets/cytesi_button.h"
#include "gui/widgets/cytesi_scroll_bar.h"

namespace bt::gui {

LogView::LogView(QWidget* parent)
    : CytesiCard(QString(), parent),
      text_(new QPlainTextEdit(this)),
      showFrames_(new CytesiCheckBox("顯示封包", this)) {
    text_->setObjectName("log");
    showFrames_->setObjectName("showFrames");
    text_->setReadOnly(true);
    text_->setMaximumBlockCount(5000);
    text_->setMinimumHeight(60);
    CytesiScrollBar::Install(text_);
    text_->setStyleSheet(QString("QPlainTextEdit { background: %1; color: %2; border: 2px solid %2;"
                                 " border-radius: 5px; font-family: Consolas, 'Microsoft JhengHei'; }")
                             .arg(kColorWhite, kColorBlack));

    QLabel* heading = new QLabel("Log", this);
    QFont bold = heading->font();
    bold.setBold(true);
    heading->setFont(bold);
    CytesiButton* clear = new CytesiButton("清除 Log", CytesiButton::Kind::Normal, this);
    clear->setMinimumWidth(100);
    connect(clear, &QPushButton::clicked, text_, &QPlainTextEdit::clear);

    QHBoxLayout* bar = new QHBoxLayout();
    bar->addWidget(heading);
    bar->addStretch(1);
    bar->addWidget(showFrames_);
    bar->addWidget(clear);
    Content()->addLayout(bar);
    Content()->addWidget(text_, 1);
}

void LogView::Append(const QString& text) {
    text_->appendPlainText(QTime::currentTime().toString("HH:mm:ss.zzz") + "  " + text);
}

void LogView::AppendFrame(const QString& text) {
    if (showFrames_->isChecked()) Append(text);
}

}  // namespace bt::gui
