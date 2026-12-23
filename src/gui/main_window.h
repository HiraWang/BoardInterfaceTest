#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QString>
#include <QThread>
#include <memory>
#include <vector>

#include "core/qc_runner.h"
#include "core/test_config.h"
#include "gui/qc_worker.h"
#include "gui/views/command_view.h"
#include "gui/views/confirm_dialog.h"
#include "gui/views/connection_view.h"
#include "gui/views/log_view.h"
#include "gui/views/result_banner.h"
#include "gui/views/test_tree_view.h"

namespace bt::gui {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    // `configPath` is loaded at once.
    explicit MainWindow(const QString& configPath, QWidget* parent = nullptr);
    ~MainWindow() override;

    // False (with a message) when the file is not valid; the config in use then stays.
    bool LoadConfig(const QString& path);

private:
    void SetupUi();
    // Smaller than the default size if the screen is.
    void CenterOnScreen();
    void ConnectSignals();
    void SetState(LinkState state);
    void ClearResults();

    void OpenPort();
    void ChooseConfig();
    void StartRun(const std::vector<bool>& selected);
    void RunSelected();
    void StopRun();
    void SendRaw(const Bytes& bytes);
    void OpenReportFolder();

    void OnOpenFinished(bool ok, const QString& error);
    void OnClosed();
    void OnItemFinished(const ItemResult& result);
    void OnPromptRequested(const QString& item, const QString& question);
    void OnRunFinished();
    void OnRawFinished(const QString& text);

    QString configPath_;
    QString portText_;  // the open port, for the log
    std::shared_ptr<const TestConfig> config_;
    std::vector<ItemResult> results_;  // of the run in progress or the last one
    int itemCount_ = 0;
    bool simulated_ = false;  // the board opened last is the simulated one
    LinkState state_ = LinkState::Closed;

    ConnectionView* connection_ = nullptr;
    ResultBanner* banner_ = nullptr;
    TestTreeView* tests_ = nullptr;
    CommandView* command_ = nullptr;
    LogView* log_ = nullptr;
    QPointer<ConfirmDialog> confirm_;  // the open question, if any

    QThread thread_;
    QcWorker* worker_;  // lives in thread_ and is deleted with it
};

}  // namespace bt::gui
