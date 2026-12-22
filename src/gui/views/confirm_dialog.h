#pragma once

#include "gui/widgets/cytesi_dialog.h"

namespace bt::gui {

// Asks the operator whether the part did what the config describes. Closing the dialog counts as NO.
class ConfirmDialog : public CytesiDialog {
    Q_OBJECT

public:
    ConfirmDialog(const QString& item, const QString& question, QWidget* parent = nullptr);

signals:
    void StopRequested();
};

}  // namespace bt::gui
