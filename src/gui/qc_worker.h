#pragma once

#include <QMutex>
#include <QObject>
#include <QString>
#include <QWaitCondition>
#include <atomic>
#include <memory>
#include <vector>

#include "core/connection.h"
#include "core/qc_runner.h"
#include "core/test_config.h"

namespace bt::gui {

// Owns the connection to the main board and does everything that waits for it. It lives in its own thread; the public
// functions may be called from the UI thread, they return at once and the signals bring the outcome.
class QcWorker : public QObject {
    Q_OBJECT

public:
    explicit QcWorker(const QString& reportFolder);

    // `config` describes the simulated main board, it is only used with `useMock`.
    void Open(const Connection& conn, bool useMock, std::shared_ptr<const TestConfig> config);
    void Close();
    // `selected` as in RunOptions::selected.
    void Start(std::shared_ptr<const TestConfig> config, const std::vector<bool>& selected, bool skipManual);
    // Ends the run after the item in progress; a waiting question counts as not answered.
    void RequestStop();
    // The operator's answer to PromptRequested().
    void Answer(bool confirmed);
    void SendRaw(const Bytes& data);

signals:
    void OpenFinished(bool ok, const QString& error);
    void Closed();
    void ItemFinished(const bt::ItemResult& result);
    void PromptRequested(const QString& item, const QString& question);
    void RunFinished();
    void RawFinished(const QString& text);
    void ReportSaved(const QString& text);
    void FrameTraced(const QString& text);

private:
    void DoOpen(const Connection& conn, bool useMock, const std::shared_ptr<const TestConfig>& config);
    void DoRun(const std::shared_ptr<const TestConfig>& config, const RunOptions& options);
    void DoSendRaw(const Bytes& data);
    bool AskOperator(const ItemId& id, const std::string& question);
    void SaveReports(const TestConfig& config, const std::vector<ItemResult>& results, std::time_t startedAt);

    const QString reportFolder_;
    std::unique_ptr<MainBoard> board_;  // worker thread only
    bool simulated_ = false;            // worker thread only: board_ is the simulated one
    std::atomic<bool> cancel_{false};
    QMutex mutex_;  // guards answered_ and confirmed_
    QWaitCondition answer_;
    bool answered_ = false;
    bool confirmed_ = false;
};

}  // namespace bt::gui
