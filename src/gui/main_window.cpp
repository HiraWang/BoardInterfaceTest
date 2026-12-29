#include "gui/main_window.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMargins>
#include <QScreen>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include "core/connection.h"
#include "core/report.h"
#include "gui/widgets/color.h"
#include "gui/widgets/cytesi_dialog.h"

namespace bt::gui {

namespace {

const char* const kWindowTitle = "三板產線品質測試系統";

// Beside the executable, the same folder boardtest uses.
QString ReportFolder() { return QDir(QCoreApplication::applicationDirPath()).filePath("report"); }

int CountItems(const ReportTable& table) { return table.pass + table.fail + table.skip; }

}  // namespace

MainWindow::MainWindow(const QString& configPath, QWidget* parent)
    : QMainWindow(parent), worker_(new QcWorker(ReportFolder())) {
    SetupUi();
    ConnectSignals();
    CenterOnScreen();
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start();
    LoadConfig(configPath);
}

MainWindow::~MainWindow() {
    // The item in progress is finished first, so that its output is turned off.
    worker_->RequestStop();
    thread_.quit();
    thread_.wait();
}

void MainWindow::SetupUi() {
    setWindowTitle(kWindowTitle);
    resize(1260, 880);
    QWidget* central = new QWidget(this);
    central->setObjectName("central");
    central->setStyleSheet(QString("#central { background: %1; }").arg(kColorGrayDark));
    setCentralWidget(central);

    connection_ = new ConnectionView(central);
    banner_ = new ResultBanner(central);
    tests_ = new TestTreeView(central);
    command_ = new CommandView(central);
    log_ = new LogView(central);

    QWidget* lower = new QWidget(central);
    QVBoxLayout* lowerLayout = new QVBoxLayout(lower);
    lowerLayout->setContentsMargins(0, 0, 0, 0);
    lowerLayout->setSpacing(8);
    lowerLayout->addWidget(command_);
    lowerLayout->addWidget(log_, 1);

    QSplitter* splitter = new QSplitter(Qt::Vertical, central);
    splitter->setHandleWidth(8);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(tests_);
    splitter->addWidget(lower);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({460, 230});

    QVBoxLayout* layout = new QVBoxLayout(central);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);
    layout->addWidget(connection_);
    layout->addWidget(banner_);
    layout->addWidget(splitter, 1);
}

void MainWindow::CenterOnScreen() {
    // Creates the native window, the size of its title bar and borders is not known before.
    winId();
    const QMargins frame = windowHandle()->frameMargins();
    const QRect available = screen()->availableGeometry();
    resize(size().boundedTo(available.marginsRemoved(frame).size()));
    const QRect outer = QRect(QPoint(0, 0), size()).marginsAdded(frame);
    move(available.x() + (available.width() - outer.width()) / 2,
         available.y() + (available.height() - outer.height()) / 2);
}

void MainWindow::ConnectSignals() {
    connect(connection_, &ConnectionView::OpenClicked, this, &MainWindow::OpenPort);
    connect(connection_, &ConnectionView::CloseClicked, this, [this]() {
        SetState(LinkState::Busy);
        worker_->Close();
    });
    connect(connection_, &ConnectionView::LoadConfigClicked, this, &MainWindow::ChooseConfig);
    connect(connection_, &ConnectionView::RunAllClicked, this, [this]() { StartRun({}); });
    connect(connection_, &ConnectionView::RunSelectedClicked, this, &MainWindow::RunSelected);
    connect(connection_, &ConnectionView::StopClicked, this, &MainWindow::StopRun);
    connect(connection_, &ConnectionView::ReportFolderClicked, this, &MainWindow::OpenReportFolder);
    connect(command_, &CommandView::SendRequested, this, &MainWindow::SendRaw);

    // From the worker thread: `this` as the context object makes these queued.
    connect(worker_, &QcWorker::OpenFinished, this, &MainWindow::OnOpenFinished);
    connect(worker_, &QcWorker::Closed, this, &MainWindow::OnClosed);
    connect(worker_, &QcWorker::ItemFinished, this, &MainWindow::OnItemFinished);
    connect(worker_, &QcWorker::PromptRequested, this, &MainWindow::OnPromptRequested);
    connect(worker_, &QcWorker::RunFinished, this, &MainWindow::OnRunFinished);
    connect(worker_, &QcWorker::RawFinished, this, &MainWindow::OnRawFinished);
    connect(worker_, &QcWorker::ReportSaved, log_, &LogView::Append);
    connect(worker_, &QcWorker::FrameTraced, log_, &LogView::AppendFrame);
}

void MainWindow::SetState(LinkState state) {
    state_ = state;
    connection_->SetState(state, config_ != nullptr);
    command_->SetSendEnabled(state == LinkState::Open);
}

// ---------------------------------------------------------------------------
// config
// ---------------------------------------------------------------------------
bool MainWindow::LoadConfig(const QString& path) {
    const QString shownPath = QDir::toNativeSeparators(path);
    QString error;
    Result<TestConfig> loaded;
    // Read here and not with LoadTestConfig(): QFile opens any Unicode path.
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        QByteArray text = file.readAll();
        if (text.startsWith("\xEF\xBB\xBF")) text.remove(0, 3);  // UTF-8 BOM
        loaded = ParseTestConfig(text.toStdString());
        if (!loaded.Ok()) error = QString::fromStdString(loaded.status.Describe());
    } else {
        error = file.errorString();
    }
    if (!error.isEmpty()) {
        log_->Append("載入 config 失敗：" + shownPath + "：" + error);
        CytesiDialog::ShowMessage(this, "載入 config 失敗", shownPath + "\n\n" + error);
        return false;
    }

    configPath_ = path;
    config_ = std::make_shared<const TestConfig>(loaded.value);
    ClearResults();
    connection_->ShowConnection(DefaultConnection(*config_));
    connection_->ShowConfigName(QFileInfo(path).fileName());
    log_->Append(QString("已載入 config：%1（%2，共 %3 項）")
                     .arg(shownPath, QString::fromStdString(config_->profileName))
                     .arg(itemCount_));
    SetState(state_);
    return true;
}

void MainWindow::ClearResults() {
    results_.clear();
    const ReportTable table = BuildReportTable(*config_, results_);
    itemCount_ = CountItems(table);
    tests_->SetTable(table);
    banner_->ShowReady();
}

void MainWindow::ChooseConfig() {
    const QString path =
        QFileDialog::getOpenFileName(this, "載入 JSON", QFileInfo(configPath_).absolutePath(), "JSON (*.json)");
    if (!path.isEmpty()) LoadConfig(path);
}

// ---------------------------------------------------------------------------
// connection
// ---------------------------------------------------------------------------
void MainWindow::OpenPort() {
    if (config_ == nullptr) {
        CytesiDialog::ShowMessage(this, "尚未載入 config", "請先載入測試 config。");
        return;
    }
    Connection conn = DefaultConnection(*config_);
    QString error;
    if (!connection_->ReadConnection(conn, error)) {
        CytesiDialog::ShowMessage(this, "連線設定", error);
        return;
    }
    const bool useMock = connection_->IsMock();
    if (useMock != simulated_) {
        // Results of a real and of a simulated board must not be mistaken for each other.
        simulated_ = useMock;
        banner_->SetSimulated(simulated_);
        ClearResults();
    }
    portText_ = QString::fromStdString(conn.serial.port);
    if (!useMock) portText_ += QString(" @ %1").arg(conn.serial.baud);
    SetState(LinkState::Busy);
    worker_->Open(conn, useMock, config_);
}

void MainWindow::OnOpenFinished(bool ok, const QString& error) {
    if (ok) {
        log_->Append("已連線：" + portText_);
        SetState(LinkState::Open);
        return;
    }
    SetState(LinkState::Closed);
    log_->Append("連線失敗：" + error);
    CytesiDialog::ShowMessage(this, "連線失敗", error);
}

void MainWindow::OnClosed() {
    log_->Append("已斷線");
    SetState(LinkState::Closed);
}

// ---------------------------------------------------------------------------
// test run
// ---------------------------------------------------------------------------
void MainWindow::StartRun(const std::vector<bool>& selected) {
    results_.clear();
    tests_->UpdateTable(BuildReportTable(*config_, results_), 0);
    banner_->ShowRunning(0, itemCount_);
    log_->Append(selected.empty() ? "開始全板測試" : "開始測試選取項");
    SetState(LinkState::Running);
    worker_->Start(config_, configPath_, selected, !connection_->WithManual());
}

void MainWindow::RunSelected() {
    const std::vector<bool> selected = tests_->SelectedItems();
    bool any = false;
    for (const bool flag : selected) any = any || flag;
    if (!any) {
        CytesiDialog::ShowMessage(this, "尚未選取", "請先在清單中選取要測試的板卡、IC 或零件。");
        return;
    }
    StartRun(selected);
}

void MainWindow::StopRun() {
    log_->Append("停止測試");
    worker_->RequestStop();
    if (!confirm_.isNull()) confirm_->close();
}

void MainWindow::OnItemFinished(const ItemResult& result) {
    results_.push_back(result);
    const int done = static_cast<int>(results_.size());
    // The runner works through the items in order, so the next one is in progress now.
    tests_->UpdateTable(BuildReportTable(*config_, results_), done < itemCount_ ? done : -1);
    banner_->ShowRunning(done, itemCount_);
}

void MainWindow::OnPromptRequested(const QString& item, const QString& question) {
    // Not exec(): the window must keep updating while the question is open.
    ConfirmDialog* dialog = new ConfirmDialog(item, question, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::finished, this, [this](int result) { worker_->Answer(result == QDialog::Accepted); });
    connect(dialog, &ConfirmDialog::StopRequested, this, &MainWindow::StopRun);
    confirm_ = dialog;
    dialog->open();
}

void MainWindow::OnRunFinished() {
    const ReportTable table = BuildReportTable(*config_, results_);
    tests_->UpdateTable(table, -1);
    tests_->ShowFirstFailure();
    banner_->ShowResult(table);
    for (const ItemResult& r : results_) {
        if (r.outcome != Outcome::Fail) continue;
        QString line = QString::fromStdString("[FAIL] " + r.id.board + " / " + r.id.device + " / " + r.id.component);
        if (!r.measured.empty()) line += "  " + QString::fromStdString(r.measured);
        log_->Append(line + "  -> " + QString::fromStdString(r.detail));
    }
    log_->Append("測試結束：" + QString::fromStdString(VerdictText(table, simulated_)));
    SetState(LinkState::Open);
}

void MainWindow::OpenReportFolder() {
    const QString folder = ReportFolder();
    QDir().mkpath(folder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

// ---------------------------------------------------------------------------
// raw exchange
// ---------------------------------------------------------------------------
void MainWindow::SendRaw(const Bytes& bytes) {
    log_->Append("手動送出 " + QString::fromStdString(ToHex(bytes)));
    SetState(LinkState::Busy);
    worker_->SendRaw(bytes);
}

void MainWindow::OnRawFinished(const QString& text) {
    log_->Append("手動收發 " + text);
    SetState(LinkState::Open);
}

}  // namespace bt::gui
