#pragma once

#include <QFrame>
#include <QString>
#include <QVBoxLayout>

namespace bt::gui {

// Light rounded panel with a heading; put the content into Content().
class CytesiCard : public QFrame {
    Q_OBJECT

public:
    explicit CytesiCard(const QString& title, QWidget* parent = nullptr);

    QVBoxLayout* Content() const { return layout_; }

private:
    QVBoxLayout* layout_;
};

}  // namespace bt::gui
