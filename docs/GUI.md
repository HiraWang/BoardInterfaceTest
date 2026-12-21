# Qt GUI 需求

本文件記錄 Qt GUI 的需求與實作前要注意的事項。**目前不實作**，等命令列工具 `boardtest` 的功能確認可用（見第一節）後，再依本文件完成 GUI。

需求如有變更直接改本文件；需要合作工程師回答的問題仍放在 `docs/OPEN_ITEMS.md`，本文件只引用編號。

## 一、開始做 GUI 的前提

以下條件都滿足後才開始：

1. 合作工程師已回覆 `docs/OPEN_ITEMS.md` 第二節 A（封包格式 #1–#8）與 B（連線 #9–#12），PC 端的暫定做法已改成確認後的版本。
2. `boardtest run` 已接真實主板跑完整份 config，通訊與判定結果正確（不再只靠 Mock 驗證）。
3. #25（測試範圍）已有結論，測項的 `kind` 不會再大幅增減。
4. #23（失敗時繼續或停止）、#24（報告存檔、序號、操作員）已有結論；這兩項決定 GUI 的主要流程，沒有答案就無法定畫面。

## 二、範圍

- GUI 是 `boardtest run` 的操作介面，給產線操作員使用；判定邏輯全部沿用 `bt_core`，GUI 不自己組封包、不自己判定 PASS / FAIL。
- `send`、`--verbose`、`--inject-fault` 這類除錯功能留在 CLI；GUI 是否要提供除錯模式，等實際產線需求再決定。
- CLI 保留，GUI 與 CLI 共用同一份 `bt_core`，兩者的測試結果必須一致。

## 三、畫面與功能

### 1. 連線設定
- 選擇 config 檔（預設為執行檔旁的 `config/test_config_3boards.json`），載入失敗時顯示 `LoadTestConfig` 回傳的錯誤訊息（含檔名與行號）。
- COM port 下拉選單，內容來自 `SerialPort::ListPorts()`，提供「重新整理」按鈕。
- baud、mod_id、mcu_id 預設帶入 config 的 `uart_master`，可以修改（對應 CLI 的 `--port`、`--baud`、`--mod-id`、`--mcu-id`）。
- timeout、DTR / RTS：正確設定確認前（#9、#10）放在進階設定，預設值與 CLI 相同（1000 ms、兩者都不啟用）。
- 開 port 失敗時顯示錯誤訊息，不進入測試。

### 2. 測項清單
- 載入 config 後依 `QcRunner::Items()` 列出全部測項，版面依合作工程師提供的操作畫面範本：樹狀清單（板卡 → IC → 零件，可收合），欄位為「板卡 / 角色 / 零件、匯流排、IC / 類型、Addr、MUX、結果、STM32 回傳數值 / 判定說明」，與 `.xlsx` 報告相同（欄位來源與彙總規則見 `README.md` 的「測試報告」）。
- board 或 device 停用（`enabled = false`）的測項事先標示為 SKIP。
- 測試中即時更新每一列（`Logger` 每跑完一項呼叫一次），目前執行中的項目要有明顯標示。
- 失敗的列以顏色區分，點選後顯示 `ItemResult::detail`（失敗原因、收到的原始資料）。

### 3. 執行控制
- 「開始」：依 config 順序跑全部測項。
- 「停止」：中途中止（需要 core 修改，見第四節）。
- 失敗時繼續或停止：依 #23 的結論；目前 CLI 是跑完全部。
- 測試期間鎖住連線設定與 config 選擇。

### 4. 手動測項（操作員確認）
- 手動測項（`MANUAL_GPIO`、`MANUAL_PCA`、`MANUAL_MCP_OUT`）會先開啟輸出，再請操作員確認，最後關閉輸出。
- GUI 以對話框顯示 config 的中文提示，按鈕為 YES / NO；要大且清楚，方便產線操作。
- 對話框關閉或測試被停止時視為 NO（與 CLI 讀到 EOF 時相同），確保輸出會被關閉。

### 5. 結果與報告
- 測試結束後在畫面最上方顯示總結橫幅，與 `.xlsx` 報告相同：整體 PASS / FAIL（大字，綠底 / 紅底）與通過 / 失敗 / SKIP 數量。
- 列出失敗項目清單，內容與 CLI 最後的失敗列表相同。
- 報告存檔：與 CLI 相同，跑完呼叫 `WriteCsvReport()`、`WriteXlsxReport()`（`report.h`）存到執行檔旁的 `report/report_<日期>_<時間>.csv` / `.xlsx`；板子序號、操作員：依 #24 的結論。
- 換板重測：結束後可直接再按「開始」測下一塊板，不必重新選 config 或重開 port。

### 6. 通訊紀錄（選配）
- 用 `MainBoard::SetTrace` 把收發的封包顯示在可收合的紀錄區，相當於 CLI 的 `--verbose`；預設收合。

## 四、架構與 core 需要的修改

### 1. 執行緒
- `QcRunner::Run()` 是同步呼叫，會一路跑到最後一項；GUI 必須把整個測試放到 worker thread，否則測試期間視窗會停止回應。
- `MainBoard` 與 `SerialPort` 不是執行緒安全的：開 port、測試、關 port 都在同一個 worker thread 裡做，UI thread 不直接碰它們。
- `Logger` 與 `Trace` 是在 worker thread 被呼叫，要用 Qt 的 queued signal 把結果送回 UI thread 再更新畫面。

### 2. `Prompt` 的跨執行緒等待
- `Prompt` 在 worker thread 被呼叫，必須等操作員回答才能回傳。
- 做法：worker 送 signal 給 UI thread 顯示對話框，自己等待（例如 `Qt::BlockingQueuedConnection`，或 `QWaitCondition` 搭配 mutex），操作員按下按鈕後才回傳結果。
- 停止測試時要喚醒正在等待的 `Prompt` 並回傳 NO，否則 worker 會卡住。

### 3. 中途停止（core 要加）
- 目前 `QcRunner` 沒有中止機制。需要加一個可由其他執行緒設定的取消旗標（例如 `std::atomic<bool>`），`Run()` 在每一項開始前檢查，被取消時剩下的項目不執行。
- 正在執行的那一項要跑完（手動測項要確保輸出有關閉），不在一筆請求的中途中斷。
- 被取消時未執行的項目怎麼呈現（SKIP 或另外標示），屆時決定。
- core 依然不能有任何輸出，取消只透過 API 設定。

### 4. 從 `main.cpp` 移到 core 的程式
`main.cpp` 目前有幾段 GUI 也需要的邏輯，做 GUI 前先移到 `src/core/`，避免兩邊各寫一份：
- `ResolveConnection`：決定 port、baud、mod_id、mcu_id（config 預設值加上覆寫）。
- `OpenBoard`：依連線設定建立 `SerialPort` 或 Mock，並建立 `MainBoard`。
- `MakeMock`：建立模擬主板（GUI 若要提供不接硬體的展示模式時使用）。

搬移屬於功能不變的重構，`selftest`、`--inject-fault`、`--verbose` 的輸出要與搬移前逐位元組相同。

### 5. 建置
- 程式放在 `src/gui/`，只有 `BT_BUILD_GUI=ON` 時才建置（`CMakeLists.txt` 已預留，Qt 設定與 MCUControllerCPP 相同，Qt6 Widgets）。
- `bt_core` 維持不依賴 Qt。
- 主控台 UTF-8 的設定只跟 CLI 有關；GUI 要確認 config 的中文提示（UTF-8）轉成 `QString` 時正確顯示（`QString::fromUtf8`）。
