# Qt GUI 需求

本文件記錄 Qt GUI 的需求與實作前要注意的事項。**目前不實作**，等命令列工具 `boardtest` 的功能確認可用（見第一節）後，再依本文件完成 GUI。

**初版範本**：合作工程師的 Python 測試程式 `qc_tester_3boards_full.py`（tkinter，放在 `../BoardInterfaceTest Doc/qc_tester_3boards_full/`，以下稱「範本」）。畫面配置與操作以它為準；通訊與判定仍以 `bt_core` 和 `OPEN_ITEMS.md` 的結論為準，不照抄範本的程式。

需求如有變更直接改本文件；需要合作工程師回答的問題仍放在 `docs/OPEN_ITEMS.md`，本文件只引用編號。

## 一、開始做 GUI 的前提

以下條件都滿足後才開始：

1. **已完成**：`docs/OPEN_ITEMS.md` #1～#44 已全部回覆（2026-12-22）。
2. **未完成**：`boardtest run` 已接真實主板跑完整份 config，通訊與判定結果正確（不再只靠 Mock 驗證）。
3. **已完成**：測試範圍以協定文件與 config 為準（#26、#40）；範本多出的 `kind` 不納入，需要時由合作工程師提供新版文件。
4. **已完成**：失敗時繼續跑完（#23）；報告存 CSV / .xlsx，序號與操作員暫不加（#24）。

## 二、範圍

- GUI 是 `boardtest run` 的操作介面，給產線操作員使用；判定邏輯全部沿用 `bt_core`，GUI 不自己組封包、不自己判定 PASS / FAIL。
- **初版**：先完成命令列工具已有的功能（選 port、執行測試、人工確認、報告、手動送指令），畫面樣式以範本為準（第三節 1～6）。
- **低優先度，初版不做**：除錯工具（MB RESET、MOD_ID 掃描、I2C 掃描；第三節 7、第四節 5）。初版完成後再決定要不要做。
- `--inject-fault` 只留在 CLI。
- CLI 保留，GUI 與 CLI 共用同一份 `bt_core`，兩者的測試結果必須一致。

## 三、畫面與功能

範本視窗為 1260×880，標題「三板產線品質測試系統」，由上到下分為六區：

```
┌ 1. 連線與測試控制 ─────────────────────────────────────────────┐
│ COM▼ [刷新] Baud MOD MCU [開啟 UART1/斷線] [載入 JSON]            │
│ ☑含人工確認  [▶ 全板測試] [▶ 單測選取項] [匯出報告]                │
├ 1.5 主板控制與匯流排掃描工具（初版不做）──────────────────────────────────┤
│ [MB RESET] │ [MOD_ID 掃描] │ I2C Bus▼(ALL/1/2/5) [I2C 掃描]       │
├ 總結果橫幅 ────────────────────────────────────────────────────┤
│ READY / TESTING... / PASS (通過 n / 失敗 0) / FAIL (通過 n / 失敗 m)│
├ 2. 品質檢測樹狀清單（板卡 → IC → 零件），佔用剩餘高度 ──────────┤
├ 3. UART Command W/D ───────────────────────────────────────────┤
│ 模式▼(HEX/ASCII) TX [__________] ☑ASCII 加 \r\n [發送並讀取]       │
├ 4. Log（含時間）                                    [清除 Log]   ┤
└────────────────────────────────────────────────────────────────┘
```

| 狀態 | 底色 | 文字色 |
|---|---|---|
| 橫幅 READY | `#e9ecef` | `#495057` |
| 橫幅 TESTING... | `#fff3cd` | `#664d03` |
| 橫幅 PASS | `#198754` | `#ffffff` |
| 橫幅 FAIL | `#dc3545` | `#ffffff` |
| 清單列 PASS | `#d1e7dd` | `#0f5132` |
| 清單列 FAIL | `#f8d7da` | `#842029` |
| 清單板卡列（尚無結果） | — | `#0d6efd` |

範本沒有 SKIP 狀態，GUI 沿用 `.xlsx` 報告的灰色。

### 1. 連線設定
- 開啟程式時自動載入預設 config；port 以「開啟 UART1」按鈕開啟，再按一次斷線。
- 選擇 config 檔（預設為執行檔旁的 `config/test_config_3boards.json`），載入失敗時顯示 `LoadTestConfig` 回傳的錯誤訊息（含檔名與行號）。
- COM port 下拉選單，內容來自 `SerialPort::ListPorts()`，提供「重新整理」按鈕。
- baud、mod_id、mcu_id 預設帶入 config 的 `uart_master`，可以修改（對應 CLI 的 `--port`、`--baud`、`--mod-id`、`--mcu-id`）。
- timeout 與 DTR / RTS 不放在畫面上，與 CLI 預設相同（timeout 2000 ms，見 #8；DTR / RTS 都不啟用，見 #10）。範本依 pyserial 預設會啟用兩者，不要照抄（#41）。
- 開 port 失敗時顯示錯誤訊息，不進入測試。

### 2. 測項清單
- 載入 config 後依 `QcRunner::Items()` 列出全部測項，版面依合作工程師提供的操作畫面範本：樹狀清單（板卡 → IC → 零件，可收合），欄位為「板卡 / 角色 / 零件、匯流排、IC / 類型、Addr、MUX、結果、STM32 回傳數值 / 判定說明」，與 `.xlsx` 報告相同（欄位來源與彙總規則見 `README.md` 的「測試報告」）。
- board 或 device 停用（`enabled = false`）的測項事先標示為 SKIP。
- 測試中即時更新每一列（`Logger` 每跑完一項呼叫一次），目前執行中的項目要有明顯標示。
- 失敗的列以顏色區分，點選後顯示 `ItemResult::detail`（失敗原因、收到的原始資料）。

### 3. 執行控制
- 「全板測試」：依 config 順序跑全部測項。
- 「單測選取項」：只測清單中選取的板卡、IC 或零件；選到上層就包含底下全部，沒有選取時提示。需要 core 修改（第四節 3）。
- 「含人工確認」：預設勾選；取消時跳過 `MANUAL_*` 測項。範本跳過時不留結果，GUI 要標示為 SKIP，避免誤以為整板都測過。
- 「停止」：中途中止（範本沒有；需要 core 修改，見第四節 3）。
- 測項失敗時繼續跑完（#23）。每個 IC 先送 `I2C_PING`，失敗就跳過底下的零件（#36，core 已實作）；結果顯示在 IC 列，不另外列出一列。
- 測試期間鎖住連線設定、config 選擇、開始按鈕與手動收發（範本沒有鎖，重複按會同時跑兩次測試）。

### 4. 手動測項（操作員確認）
- 手動測項（`MANUAL_GPIO`、`MANUAL_PCA`、`MANUAL_MCP_OUT`）會先開啟輸出，再請操作員確認，最後關閉輸出。
- GUI 以對話框顯示 config 的中文提示，按鈕為 YES / NO；要大且清楚，方便產線操作。
- 對話框關閉或測試被停止時視為 NO（與 CLI 讀到 EOF 時相同），確保輸出會被關閉。

### 5. 結果與報告
- 測試結束後在總結果橫幅（工具列與清單之間）顯示結果，與 `.xlsx` 報告相同：整體 PASS / FAIL（大字，綠底 / 紅底）與通過 / 失敗 / SKIP 數量。
- 列出失敗項目清單，內容與 CLI 最後的失敗列表相同。
- 報告存檔：與 CLI 相同，跑完呼叫 `WriteCsvReport()`、`WriteXlsxReport()`（`report.h`）存到執行檔旁的 `report/report_<日期>_<時間>.csv` / `.xlsx`；板子序號、操作員暫不加（#24）。範本的「匯出報告」是手動存 CSV 與 JSON；GUI 已自動存檔，按鈕改成開啟報告資料夾。
- 換板重測：結束後可直接再按「開始」測下一塊板，不必重新選 config 或重開 port。

### 6. Log 與手動收發
- Log 區顯示連線、測試與手動收發的訊息，每行加時間，可清除；另可用 `MainBoard::SetTrace` 顯示收發的封包，相當於 CLI 的 `--verbose`。
- UART Command W/D：把輸入的 HEX 或 ASCII 原樣送出，顯示收到的內容（範本最多等 500 ms，收到資料後 80 ms 沒有新資料就結束）。
- HEX 模式不會自動補 CRC；範本預設的 `01 41 03 01 00 01` 也沒有 CRC。GUI 要在畫面上註明，或提供自動補 CRC 的選項。

### 7. 除錯工具（低優先度，初版不做）
- **MB RESET**：範本先關閉 port 再重開，DTR 不啟用、RTS 啟用 200 ms 後放開，等待約 0.5 秒後重新連線。時序與重置後要等多久尚未確認，實作前要問合作工程師。
- **MOD_ID 掃描**：對 MOD 0～7 × MCU 0～30 逐一送 FUNC 0x41 / SCMD 0x01（每筆等 35 ms，全部約 9 秒），列出有回應的裝置及 APP / BOOT 模式，並把第一個帶入 MOD / MCU 欄位。FUNC 0x41 不在協定文件中，實作前要先取得定義。位址公式取 `MOD_ID % 7`，MOD 7 與 MOD 0 位址相同，GUI 只掃 0～6。
- **I2C 掃描**：對選取的 bus 送 `I2C_SCAN`（0x17），列出找到的位址；範本每條 bus 等 2.5 秒。

## 四、架構與 core 需要的修改

### 1. 執行緒
- `QcRunner::Run()` 是同步呼叫，會一路跑到最後一項；GUI 必須把整個測試放到 worker thread，否則測試期間視窗會停止回應。
- `MainBoard` 與 `SerialPort` 不是執行緒安全的：開 port、測試、關 port 都在同一個 worker thread 裡做，UI thread 不直接碰它們。
- `Logger` 與 `Trace` 是在 worker thread 被呼叫，要用 Qt 的 queued signal 把結果送回 UI thread 再更新畫面。

### 2. `Prompt` 的跨執行緒等待
- `Prompt` 在 worker thread 被呼叫，必須等操作員回答才能回傳。
- 做法：worker 送 signal 給 UI thread 顯示對話框，自己等待（例如 `Qt::BlockingQueuedConnection`，或 `QWaitCondition` 搭配 mutex），操作員按下按鈕後才回傳結果。
- 停止測試時要喚醒正在等待的 `Prompt` 並回傳 NO，否則 worker 會卡住。

### 3. 中途停止與選擇測項（core 要加）
- 目前 `QcRunner` 沒有中止機制。需要加一個可由其他執行緒設定的取消旗標（例如 `std::atomic<bool>`），`Run()` 在每一項開始前檢查，被取消時剩下的項目不執行。
- 正在執行的那一項要跑完（手動測項要確保輸出有關閉），不在一筆請求的中途中斷。
- 被取消時未執行的項目怎麼呈現（SKIP 或另外標示），屆時決定。
- core 依然不能有任何輸出，取消只透過 API 設定。
- `Run()` 目前固定跑全部測項，需要能指定要測哪些項目（單測選取項），以及跳過 `MANUAL_*`（含人工確認）。

### 4. 從 `main.cpp` 移到 core 的程式
`main.cpp` 目前有幾段 GUI 也需要的邏輯，做 GUI 前先移到 `src/core/`，避免兩邊各寫一份：
- `ResolveConnection`：決定 port、baud、mod_id、mcu_id（config 預設值加上覆寫）。
- `OpenBoard`：依連線設定建立 `SerialPort` 或 Mock，並建立 `MainBoard`。
- `MakeMock`：建立模擬主板（GUI 若要提供不接硬體的展示模式時使用）。

搬移屬於功能不變的重構，`selftest`、`--inject-fault`、`--verbose` 的輸出要與搬移前逐位元組相同。

### 5. 除錯工具與手動收發需要的 core 修改
除「手動收發」外，都等到要做除錯工具時再修改。

- `I2C_SCAN`：`MainBoard` 加上對應的方法。
- MOD_ID 掃描：`MainBoard::Transact()` 的 FUNC 固定為 0x44，要能送 0x41，且位址要能逐筆更換。
- MB RESET：`SerialPort` 加上控制 DTR / RTS 的方法。
- 手動收發：直接使用 `ITransport` 收發原始 byte，不經過 `MainBoard`。
- 以上都在 worker thread 執行，與測試共用同一個 port，不能同時進行。

### 6. 建置
- 程式放在 `src/gui/`，只有 `BT_BUILD_GUI=ON` 時才建置（`CMakeLists.txt` 已預留，Qt 設定與 MCUControllerCPP 相同，Qt6 Widgets）。
- `bt_core` 維持不依賴 Qt。
- 主控台 UTF-8 的設定只跟 CLI 有關；GUI 要確認 config 的中文提示（UTF-8）轉成 `QString` 時正確顯示（`QString::fromUtf8`）。
