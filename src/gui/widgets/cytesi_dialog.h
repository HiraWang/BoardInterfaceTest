#pragma once

#include <QDialog>
#include <QHBoxLayout>
#include <QString>

namespace bt::gui {

// Dialog with a heading, a large message and a row of large buttons.
class CytesiDialog : public QDialog {
    Q_OBJECT

public:
    CytesiDialog(const QString& title, const QString& heading, const QString& message, QWidget* parent = nullptr);

    // Shows `message` with one OK button and waits until it is closed.
    static void ShowMessage(QWidget* parent, const QString& title, const QString& message);

protected:
    QHBoxLayout* Buttons() const { return buttons_; }

private:
    QHBoxLayout* buttons_;
};

}  // namespace bt::gui
