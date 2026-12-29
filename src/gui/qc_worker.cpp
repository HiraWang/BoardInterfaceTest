#include "gui/qc_worker.h"

#include <QDir>
#include <QMetaObject>
#include <QMutexLocker>
#include <ctime>

#include "core/hex.h"
#include "core/report.h"

namespace bt::gui {

namespace {

// The core opens files by their name in the system code page.
std::string LocalPath(const QString& path) { return path.toLocal8Bit().toStdString(); }

}  // namespace

QcWorker::QcWorker(const QString& reportFolder) : reportFolder_(reportFolder) {}

// ---------------------------------------------------------------------------
// called from the UI thread
// ---------------------------------------------------------------------------
void QcWorker::Open(const Connection& conn, bool useMock, std::shared_ptr<const TestConfig> config) {
    QMetaObject::invokeMethod(
        this, [this, conn, useMock, config]() { DoOpen(conn, useMock, config); }, Qt::QueuedConnection);
}

void QcWorker::Close() {
    QMetaObject::invokeMethod(
        this,
        [this]() {
            board_.reset();
            emit Closed();
        },
        Qt::QueuedConnection);
}

void QcWorker::Start(std::shared_ptr<const TestConfig> config, const QString& configPath,
                     const std::vector<bool>& selected, bool skipManual) {
    cancel_ = false;  // here, not in DoRun(): a stop requested right after this call must not get lost
    RunOptions options;
    options.selected = selected;
    options.skipManual = skipManual;
    options.cancel = &cancel_;
    QMetaObject::invokeMethod(
        this, [this, config, configPath, options]() { DoRun(config, configPath, options); }, Qt::QueuedConnection);
}

void QcWorker::RequestStop() {
    QMutexLocker lock(&mutex_);
    cancel_ = true;
    answer_.wakeAll();
}

void QcWorker::Answer(bool confirmed) {
    QMutexLocker lock(&mutex_);
    answered_ = true;
    confirmed_ = confirmed;
    answer_.wakeAll();
}

void QcWorker::SendRaw(const Bytes& data) {
    QMetaObject::invokeMethod(this, [this, data]() { DoSendRaw(data); }, Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------
// worker thread
// ---------------------------------------------------------------------------
void QcWorker::DoOpen(const Connection& conn, bool useMock, const std::shared_ptr<const TestConfig>& config) {
    if (useMock) {
        board_ = OpenMockMainBoard(conn, *config, false);
    } else {
        Result<std::unique_ptr<MainBoard>> opened = OpenMainBoard(conn);
        if (!opened.Ok()) {
            emit OpenFinished(false, QString::fromStdString(opened.status.Describe()));
            return;
        }
        board_ = std::move(opened.value);
    }
    simulated_ = useMock;
    conn_ = conn;
    board_->SetTrace([this](const std::string& dir, const Bytes& frame) {
        emit FrameTraced(QString::fromStdString(dir + " " + ToHex(frame)));
        if (runLog_ != nullptr) runLog_->AddFrame(dir, frame);
    });
    emit OpenFinished(true, QString());
}

void QcWorker::DoRun(const std::shared_ptr<const TestConfig>& config, const QString& configPath, RunOptions options) {
    if (board_ != nullptr) {
        const std::time_t startedAt = std::time(nullptr);
        const QString basePath = QDir::toNativeSeparators(
            QDir(reportFolder_).filePath(QString::fromStdString(ReportBaseName(startedAt, simulated_))));
        RunLog log;
        options.onItemStart = [&log](size_t index, const TestItem& item) { log.StartItem(index, item); };
        RunLogInfo info;
        info.program = "boardtest_gui";
        info.configPath = QDir::toNativeSeparators(configPath).toStdString();
        info.conn = conn_;
        info.simulated = simulated_;
        info.startedAt = startedAt;
        const Status logOpened = log.Open(LocalPath(basePath + ".log"), info, *config, options);
        runLog_ = &log;

        const QcRunner::Prompt prompt = [this](const ItemId& id, const std::string& question) {
            return AskOperator(id, question);
        };
        QcRunner runner(*board_, *config, [&log, &prompt](const ItemId& id, const std::string& question) {
            return log.Ask(prompt, id, question);
        });
        const std::vector<ItemResult> results = runner.Run(
            [this, &log](const ItemResult& r) {
                log.EndItem(r);
                emit ItemFinished(r);
            },
            options);
        runLog_ = nullptr;

        SaveReports(*config, results, basePath);
        Status logSaved = logOpened;
        if (logOpened.Ok()) logSaved = log.Close(BuildReportTable(*config, results));
        ReportFileSaved(basePath + ".log", logSaved);
    }
    emit RunFinished();
}

bool QcWorker::AskOperator(const ItemId& id, const std::string& question) {
    QMutexLocker lock(&mutex_);
    answered_ = false;
    confirmed_ = false;
    if (cancel_) return false;
    emit PromptRequested(QString::fromStdString(id.board + " / " + id.component), QString::fromStdString(question));
    while (!answered_ && !cancel_) answer_.wait(&mutex_);
    return answered_ && confirmed_;
}

void QcWorker::SaveReports(const TestConfig& config, const std::vector<ItemResult>& results, const QString& basePath) {
    const QString csv = basePath + ".csv";
    ReportFileSaved(csv, WriteCsvReport(LocalPath(csv), config, results));
    const QString xlsx = basePath + ".xlsx";
    ReportFileSaved(xlsx, WriteXlsxReport(LocalPath(xlsx), config, results, simulated_));
}

void QcWorker::ReportFileSaved(const QString& path, const Status& saved) {
    if (saved.Ok()) {
        emit ReportSaved("報告：" + path);
    } else {
        emit ReportSaved("報告存檔失敗：" + QString::fromLocal8Bit(saved.Describe().c_str()));
    }
}

void QcWorker::DoSendRaw(const Bytes& data) {
    if (board_ == nullptr) {
        emit RawFinished("尚未連線");
        return;
    }
    Result<Bytes> reply = board_->ExchangeRaw(data);
    if (!reply.Ok()) {
        emit RawFinished("失敗：" + QString::fromStdString(reply.status.Describe()));
        return;
    }
    if (reply.value.empty()) {
        emit RawFinished("沒有回應");
        return;
    }
    QString ascii;
    for (const uint8_t byte : reply.value) {
        const bool printable = byte >= 0x20 && byte < 0x7F;
        ascii += printable ? QChar(byte) : QChar('.');
    }
    emit RawFinished("RX " + QString::fromStdString(ToHex(reply.value)) + "   |" + ascii + "|");
}

}  // namespace bt::gui
