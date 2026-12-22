#pragma once

#include <QLineEdit>

namespace bt::gui {

class CytesiLineEdit : public QLineEdit {
    Q_OBJECT

public:
    explicit CytesiLineEdit(QWidget* parent = nullptr);
};

}  // namespace bt::gui
