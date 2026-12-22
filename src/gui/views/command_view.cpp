#include "gui/views/command_view.h"

#include <QHBoxLayout>
#include <QRegularExpression>

#include "core/frame.h"
#include "gui/widgets/cytesi_dialog.h"

namespace bt::gui {

CommandView::CommandView(QWidget* parent)
    : CytesiCard("UART 手動收發", parent),
      mode_(new CytesiComboBox(this)),
      input_(new CytesiLineEdit(this)),
      appendCrc_(new CytesiCheckBox("自動補 CRC", this)),
      appendNewline_(new CytesiCheckBox("加 \\r\\n", this)),
      send_(new CytesiButton("發送並讀取", CytesiButton::Kind::Normal, this)) {
    mode_->addItems({"HEX", "ASCII"});
    mode_->setObjectName("rawMode");
    input_->setObjectName("rawInput");
    appendCrc_->setObjectName("rawCrc");
    send_->setObjectName("rawSend");
    mode_->setMinimumWidth(90);
    send_->setMinimumWidth(120);
    appendCrc_->setChecked(true);
    appendNewline_->setChecked(true);

    QHBoxLayout* row = new QHBoxLayout();
    row->setSpacing(8);
    row->addWidget(mode_);
    row->addWidget(input_, 1);
    row->addWidget(appendCrc_);
    row->addWidget(appendNewline_);
    row->addWidget(send_);
    Content()->addLayout(row);

    connect(mode_, &QComboBox::currentIndexChanged, this, &CommandView::ShowMode);
    connect(send_, &QPushButton::clicked, this, &CommandView::Send);
    connect(input_, &QLineEdit::returnPressed, send_, &QPushButton::click);
    ShowMode();
    SetSendEnabled(false);
}

void CommandView::SetSendEnabled(bool enabled) { send_->setEnabled(enabled); }

void CommandView::ShowMode() {
    appendCrc_->setVisible(IsHex());
    appendNewline_->setVisible(!IsHex());
    input_->setPlaceholderText(IsHex() ? "例如 6E 44 03 10 00 00（讀電源）" : "");
}

void CommandView::Send() {
    Bytes bytes;
    if (IsHex()) {
        QString text = input_->text();
        text.remove(QRegularExpression("0[xX]"));
        text.remove(QRegularExpression("[\\s,]"));
        if (text.isEmpty() || !FromHex(text.toStdString(), bytes)) {
            CytesiDialog::ShowMessage(this, "格式錯誤", "請輸入 HEX，例如 6E 44 03 10 00 00。");
            return;
        }
        if (appendCrc_->isChecked()) {
            const uint16_t crc = Crc16Modbus(bytes.data(), bytes.size());
            bytes.push_back(static_cast<uint8_t>(crc & 0xFF));
            bytes.push_back(static_cast<uint8_t>(crc >> 8));
        }
    } else {
        QByteArray text = input_->text().toUtf8();
        if (appendNewline_->isChecked()) text += "\r\n";
        if (text.isEmpty()) return;
        bytes.assign(text.begin(), text.end());
    }
    emit SendRequested(bytes);
}

}  // namespace bt::gui
