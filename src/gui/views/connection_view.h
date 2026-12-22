#pragma once

#include <QLabel>
#include <QString>

#include "core/connection.h"
#include "gui/widgets/cytesi_button.h"
#include "gui/widgets/cytesi_card.h"
#include "gui/widgets/cytesi_check_box.h"
#include "gui/widgets/cytesi_combo_box.h"
#include "gui/widgets/cytesi_line_edit.h"

namespace bt::gui {

// What the window is doing; decides which controls can be used.
enum class LinkState {
    Closed,
    Busy,  // opening / closing the port or waiting for a raw exchange
    Open,
    Running
};

// Connection settings and the buttons that start and stop a test.
class ConnectionView : public CytesiCard {
    Q_OBJECT

public:
    explicit ConnectionView(QWidget* parent = nullptr);

    void SetState(LinkState state, bool hasConfig);
    // Fills the fields with uart_master of a config.
    void ShowConnection(const Connection& conn);
    void ShowConfigName(const QString& name);
    // Reads the fields into `conn`; false with a message when one is not valid.
    bool ReadConnection(Connection& conn, QString& error) const;
    bool IsMock() const;
    bool WithManual() const { return withManual_->isChecked(); }

signals:
    void OpenClicked();
    void CloseClicked();
    void LoadConfigClicked();
    void RunAllClicked();
    void RunSelectedClicked();
    void StopClicked();
    void ReportFolderClicked();

private:
    void RefreshPorts(const QString& wanted);

    LinkState state_ = LinkState::Closed;
    CytesiComboBox* port_;
    CytesiButton* refresh_;
    CytesiLineEdit* baud_;
    CytesiLineEdit* modId_;
    CytesiLineEdit* mcuId_;
    CytesiButton* open_;
    CytesiButton* loadConfig_;
    QLabel* configName_;
    CytesiCheckBox* withManual_;
    CytesiButton* runAll_;
    CytesiButton* runSelected_;
    CytesiButton* stop_;
    CytesiButton* reportFolder_;
};

}  // namespace bt::gui
