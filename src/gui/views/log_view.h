#pragma once

#include <QPlainTextEdit>
#include <QString>

#include "gui/widgets/cytesi_card.h"
#include "gui/widgets/cytesi_check_box.h"

namespace bt::gui {

class LogView : public CytesiCard {
    Q_OBJECT

public:
    explicit LogView(QWidget* parent = nullptr);

    void Append(const QString& text);       // with the time in front
    void AppendFrame(const QString& text);  // only when the operator wants to see the frames

private:
    QPlainTextEdit* text_;
    CytesiCheckBox* showFrames_;
};

}  // namespace bt::gui
