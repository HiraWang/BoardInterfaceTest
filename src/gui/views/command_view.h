#pragma once

#include "core/hex.h"
#include "gui/widgets/cytesi_button.h"
#include "gui/widgets/cytesi_card.h"
#include "gui/widgets/cytesi_check_box.h"
#include "gui/widgets/cytesi_combo_box.h"
#include "gui/widgets/cytesi_line_edit.h"

namespace bt::gui {

// Sends typed bytes as they are, for debugging.
class CommandView : public CytesiCard {
    Q_OBJECT

public:
    explicit CommandView(QWidget* parent = nullptr);

    void SetSendEnabled(bool enabled);

signals:
    void SendRequested(const bt::Bytes& bytes);

private:
    bool IsHex() const { return mode_->currentIndex() == 0; }
    void ShowMode();
    void Send();

    CytesiComboBox* mode_;
    CytesiLineEdit* input_;
    CytesiCheckBox* appendCrc_;      // HEX mode
    CytesiCheckBox* appendNewline_;  // ASCII mode
    CytesiButton* send_;
};

}  // namespace bt::gui
