#include "gui/widgets/cytesi_line_edit.h"

#include "gui/widgets/color.h"

namespace bt::gui {

CytesiLineEdit::CytesiLineEdit(QWidget* parent) : QLineEdit(parent) {
    setMinimumHeight(32);
    setStyleSheet(
        QString("QLineEdit { background: %1; color: %2; border: 2px solid %2; border-radius: 5px;"
                " padding: 0px 6px; selection-background-color: %3; }"
                "QLineEdit:focus { border-color: %3; }"
                "QLineEdit:disabled { background: %4; color: %5; border-color: %6; }")
            .arg(kColorWhite, kColorBlack, kColorSelection, kColorGrayLight, kColorDisabledText, kColorGrayMiddle));
}

}  // namespace bt::gui
