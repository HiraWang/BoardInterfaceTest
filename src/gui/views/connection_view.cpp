#include "gui/views/connection_view.h"

#include <QHBoxLayout>

#include "core/hex.h"
#include "core/serial_port.h"

namespace bt::gui {

namespace {

const char* const kMockPort = "模擬主板";

bool ReadNumber(const CytesiLineEdit* field, const QString& name, uint32_t max, uint32_t& value, QString& error) {
    if (ParseUint(field->text().trimmed().toStdString(), value) && value <= max) return true;
    error = QString("%1 的值不正確：%2").arg(name, field->text());
    return false;
}

}  // namespace

ConnectionView::ConnectionView(QWidget* parent)
    : CytesiCard("連線與測試控制", parent),
      port_(new CytesiComboBox(this)),
      refresh_(new CytesiButton("重新整理", CytesiButton::Kind::Normal, this)),
      baud_(new CytesiLineEdit(this)),
      modId_(new CytesiLineEdit(this)),
      mcuId_(new CytesiLineEdit(this)),
      open_(new CytesiButton("開啟 UART1", CytesiButton::Kind::Normal, this)),
      loadConfig_(new CytesiButton("載入 JSON", CytesiButton::Kind::Normal, this)),
      configName_(new QLabel(this)),
      withManual_(new CytesiCheckBox("含人工確認", this)),
      runAll_(new CytesiButton("▶ 全板測試", CytesiButton::Kind::Positive, this)),
      runSelected_(new CytesiButton("▶ 單測選取項", CytesiButton::Kind::Normal, this)),
      stop_(new CytesiButton("■ 停止", CytesiButton::Kind::Negative, this)),
      reportFolder_(new CytesiButton("開啟報告資料夾", CytesiButton::Kind::Normal, this)) {
    port_->setObjectName("port");
    open_->setObjectName("open");
    loadConfig_->setObjectName("loadConfig");
    withManual_->setObjectName("withManual");
    runAll_->setObjectName("runAll");
    runSelected_->setObjectName("runSelected");
    stop_->setObjectName("stop");
    baud_->setObjectName("baud");

    port_->setMinimumWidth(130);
    baud_->setFixedWidth(90);
    modId_->setFixedWidth(64);
    mcuId_->setFixedWidth(64);
    refresh_->setMinimumWidth(90);
    open_->setMinimumWidth(120);
    loadConfig_->setMinimumWidth(100);
    runAll_->setMinimumWidth(140);
    runSelected_->setMinimumWidth(140);
    stop_->setMinimumWidth(100);
    reportFolder_->setMinimumWidth(140);
    configName_->setTextFormat(Qt::PlainText);
    withManual_->setChecked(true);

    QHBoxLayout* settings = new QHBoxLayout();
    settings->setSpacing(8);
    settings->addWidget(new QLabel("COM", this));
    settings->addWidget(port_);
    settings->addWidget(refresh_);
    settings->addWidget(new QLabel("Baud", this));
    settings->addWidget(baud_);
    settings->addWidget(new QLabel("MOD", this));
    settings->addWidget(modId_);
    settings->addWidget(new QLabel("MCU", this));
    settings->addWidget(mcuId_);
    settings->addWidget(open_);
    settings->addSpacing(12);
    settings->addWidget(loadConfig_);
    settings->addWidget(configName_, 1);
    Content()->addLayout(settings);

    QHBoxLayout* actions = new QHBoxLayout();
    actions->setSpacing(8);
    actions->addWidget(withManual_);
    actions->addSpacing(8);
    actions->addWidget(runAll_);
    actions->addWidget(runSelected_);
    actions->addWidget(stop_);
    actions->addStretch(1);
    actions->addWidget(reportFolder_);
    Content()->addLayout(actions);

    connect(refresh_, &QPushButton::clicked, this, [this]() { RefreshPorts(port_->currentText()); });
    connect(open_, &QPushButton::clicked, this, [this]() {
        if (state_ == LinkState::Closed) {
            emit OpenClicked();
        } else {
            emit CloseClicked();
        }
    });
    connect(loadConfig_, &QPushButton::clicked, this, &ConnectionView::LoadConfigClicked);
    connect(runAll_, &QPushButton::clicked, this, &ConnectionView::RunAllClicked);
    connect(runSelected_, &QPushButton::clicked, this, &ConnectionView::RunSelectedClicked);
    connect(stop_, &QPushButton::clicked, this, &ConnectionView::StopClicked);
    connect(reportFolder_, &QPushButton::clicked, this, &ConnectionView::ReportFolderClicked);

    RefreshPorts(QString());
    SetState(LinkState::Closed, false);
}

void ConnectionView::RefreshPorts(const QString& wanted) {
    port_->clear();
    for (const std::string& name : SerialPort::ListPorts()) port_->addItem(QString::fromStdString(name));
    const bool anyPort = port_->count() != 0;
    port_->addItem(kMockPort);
    // Never fall back to another port or to the simulated board silently: with an unknown port nothing is chosen.
    port_->setCurrentIndex(port_->findText(wanted));
    port_->setPlaceholderText(anyPort ? "請選擇" : "找不到 COM");
}

void ConnectionView::SetState(LinkState state, bool hasConfig) {
    state_ = state;
    const bool closed = state == LinkState::Closed;
    port_->setEnabled(closed);
    refresh_->setEnabled(closed);
    baud_->setEnabled(closed);
    modId_->setEnabled(closed);
    mcuId_->setEnabled(closed);
    loadConfig_->setEnabled(closed);
    open_->setEnabled(state == LinkState::Closed || state == LinkState::Open);
    open_->setText(closed ? "開啟 UART1" : "斷線");
    const bool canRun = state == LinkState::Open && hasConfig;
    runAll_->setEnabled(canRun);
    runSelected_->setEnabled(canRun);
    withManual_->setEnabled(state != LinkState::Running);
    stop_->setEnabled(state == LinkState::Running);
}

void ConnectionView::ShowConnection(const Connection& conn) {
    RefreshPorts(QString::fromStdString(conn.serial.port));
    baud_->setText(QString::number(conn.serial.baud));
    modId_->setText(QString::fromStdString(HexByte(conn.modId)));
    mcuId_->setText(QString::fromStdString(HexByte(conn.mcuId)));
}

void ConnectionView::ShowConfigName(const QString& name) { configName_->setText(name); }

bool ConnectionView::IsMock() const { return port_->currentText() == kMockPort; }

bool ConnectionView::ReadConnection(Connection& conn, QString& error) const {
    if (port_->currentIndex() < 0) {
        error = "請先選擇 COM port。";
        return false;
    }
    uint32_t baud = 0;
    uint32_t modId = 0;
    uint32_t mcuId = 0;
    if (!ReadNumber(baud_, "Baud", 0x7FFFFFFF, baud, error)) return false;
    if (!ReadNumber(modId_, "MOD", 255, modId, error)) return false;
    if (!ReadNumber(mcuId_, "MCU", 255, mcuId, error)) return false;
    conn.serial.port = port_->currentText().toStdString();
    conn.serial.baud = baud;
    conn.modId = static_cast<uint8_t>(modId);
    conn.mcuId = static_cast<uint8_t>(mcuId);
    return true;
}

}  // namespace bt::gui
