# Qt GUI 需求與設計

本文件記錄 Qt GUI（`boardtest_gui`）的需求與設計。**初版已完成，僅於模擬主板（Mock）驗證，尚未經真實硬體與時序測試。** 建置與使用方式見 `README.md`。開發順序見第一節。

**初版範本**：合作工程師的 Python 測試程式 `qc_tester_3boards_full.py`（tkinter，放在 `../BoardInterfaceTest Doc/qc_tester_3boards_full/`，以下稱「範本」）。畫面配置與操作以它為準；通訊與判定仍以 `bt_core` 和 `OPEN_ITEMS.md` 的結論為準，不照抄範本的程式。

需求如有變更直接改本文件；需要合作工程師回答的問題仍放在 `docs/OPEN_ITEMS.md`，本文件只引用編號。

## 一、前提與開發順序

- `docs/OPEN_ITEMS.md` #1～#44 已全部回覆（2026-12-22），測試範圍以協定文件與 config 為準（#26、#40），範本多出的 `kind` 不納入。
- 先以模擬主板開發，不等真實主板。**`boardtest run` 在真實主板上跑完整份 config、通訊與判定都正確之後，GUI 才能給產線使用。**

1. **已完成**：`bt_core` 的修改（第五節 3、4），命令列工具的輸出不變。
2. **已完成**：以模擬主板完成 GUI 初版。
3. **未完成**：主板到了先用 `boardtest` 測，通過後再用 GUI 測。

## 二、範圍

- GUI 是 `boardtest run` 的操作介面，給產線操作員使用；判定邏輯全部沿用 `bt_core`，GUI 不自己組封包、不自己判定 PASS / FAIL。
- **初版**：先完成命令列工具已有的功能（選 port、執行測試、人工確認、報告、手動送指令），畫面樣式以範本為準（第四節 1～6）。
- **低優先度，初版不做**：除錯工具（MB RESET、MOD_ID 掃描、I2C 掃描；第四節 7、第五節 5）。初版完成後再決定要不要做。
- `--inject-fault` 只留在 CLI。
- CLI 保留，GUI 與 CLI 共用同一份 `bt_core`，兩者的測試結果必須一致。

## 三、開發方式與視覺風格

- **Qt 6.5.3 + QtWidgets**，以 C++ 手寫布局；不用 QML、Qt Quick 與 `.ui` 檔。
- **分工**：畫面區塊、配置與操作依範本（第四節）；配色與外觀參考 `MCUControllerCPP` 的 `widgets/color.h`、`widgets/`、`views/`。
- **只參考風格，元件全部重新寫**：不複製 `MCUControllerCPP` 的程式碼與圖示，不使用 MET 的 logo。
- **目錄**：`src/gui/main.cpp`、`src/gui/main_window.*`、`src/gui/views/`（畫面區塊）、`src/gui/widgets/`（共用元件與 `color.h`）、`src/gui/qc_worker.*`（在 worker thread 執行測試，以 signal 回報）。
- **命名**：共用元件的類別以 `Cytesi` 開頭，例如 `CytesiButton`、`CytesiTree`；其餘依 `CLAUDE.md` 的命名慣例。
- **外觀**：深灰底、淺灰圓角卡片、黑色邊框、滑過與按下時會變色的按鈕。按鈕與核取方塊的邊框為 2px，用鍵盤（Tab）移到時加粗為 3px；按鈕在滑鼠滑過與按下時也加粗為 3px，滑鼠離開後還原，粗細與底色都以 150 ms 動畫變化。捲軸用 `CytesiScrollBar`，滑塊為白色（含邊框），只有靠外框的兩個角是圓角，與清單、Log 外框（半徑 5px）的內緣貼合，滑過與按下時內部變色，軌道為深灰、靠內容的一側有 2px 黑框，有捲動區域的元件都以 `CytesiScrollBar::Install()` 套用。下拉選單（`CytesiComboBox`）的清單在元件下方展開。
- **圖示**：執行檔、視窗與工作列使用 `resources/cytesi.ico`（白底，只放 CYTESI logo 的字母「C」，因為完整 logo 縮小後無法辨識），`boardtest` 也使用同一個圖示。
- **視窗可縮放**：初始大小同範本（1260×880，螢幕放不下時縮小），開啟時置中於螢幕，不固定全螢幕；測項清單隨視窗伸縮，元件避免寫死尺寸。

| 用途 | 顏色 |
|---|---|
| 視窗底色、清單欄位標題、捲軸軌道 | `#585858` |
| 卡片、清單底色 | `#c8c8c8` |
| 次要底色、按下的按鈕 | `#919191` |
| 文字 | `#000000`，深色底上用 `#ffffff` |
| PASS（橫幅、按鈕） | `#13ae4b`，滑過 `#119c43`，按下 `#0f8b3c` |
| FAIL（橫幅、按鈕） | `#d44646`，滑過 `#be3f3f`，按下 `#a93838` |
| 測試中（橫幅、執行中的列） | `#fff3cd`，文字 `#664d03` |
| 清單列 PASS | `#d1e7dd`，文字 `#0f5132` |
| 清單列 FAIL | `#f8d7da`，文字 `#842029` |
| 清單列 SKIP | `#eeeeee`，文字 `#6c757d` |
| 清單列未完整（IC、板卡） | 與測試中相同的黃色 |

清單列用淺色，因為整列使用飽和的紅、綠會太刺眼；這幾個顏色取自範本與 `.xlsx` 報告。

## 四、畫面與功能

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

顏色見第三節。範本沒有 SKIP 狀態，GUI 以灰色表示。

### 1. 連線設定
- 開啟程式時自動載入預設 config；port 以「開啟 UART1」按鈕開啟，再按一次斷線。
- 選擇 config 檔（預設為執行檔旁的 `config/test_config_3boards.json`），載入失敗時顯示錯誤訊息（含檔名與行號），原本的 config 繼續使用。連線中不能更換 config，要先斷線。
- COM port 下拉選單，內容來自 `SerialPort::ListPorts()`，提供「重新整理」按鈕。config 指定的 port 不存在時不自動改選別的 port，由操作員選擇。
- port 選單最後固定有「模擬主板」，不接硬體也能操作；不會自動選到。使用時橫幅、Log 結果與 `.xlsx` 橫幅標示「模擬」，報告檔名為 `mock_report_<日期>_<時間>`。在真實與模擬主板之間切換時，畫面上的舊結果會清除。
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
- 「單測選取項」：只測清單中選取的板卡、IC 或零件；選到上層就包含底下全部，沒有選取時提示。見第五節 3。
- 「含人工確認」：預設勾選；取消時跳過 `MANUAL_*` 測項。範本跳過時不留結果，GUI 要標示為 SKIP，避免誤以為整板都測過。
- 「停止」：中途中止（範本沒有；見第五節 3）。人工確認對話框開著時按不到主視窗，所以對話框上也有「停止測試」。
- 測項失敗時繼續跑完（#23）。每個 IC 先送 `I2C_PING`，失敗就跳過底下的零件（#36，core 已實作）；結果顯示在 IC 列，不另外列出一列。
- 測試期間鎖住連線設定、config 選擇、開始按鈕與手動收發（範本沒有鎖，重複按會同時跑兩次測試）。

### 4. 手動測項（操作員確認）
- 手動測項（`MANUAL_GPIO`、`MANUAL_PCA`、`MANUAL_MCP_OUT`）會先開啟輸出，再請操作員確認，最後關閉輸出。
- GUI 以對話框顯示 config 的中文提示，按鈕為 YES / NO；要大且清楚，方便產線操作。
- 對話框關閉或測試被停止時視為 NO（與 CLI 讀到 EOF 時相同），確保輸出會被關閉。

### 5. 結果與報告
- 測試結束後在總結果橫幅（工具列與清單之間）顯示結果，與 `.xlsx` 報告相同：整體 PASS / FAIL（大字，綠底 / 紅底）與通過 / 失敗 / SKIP 數量。
- 只測一部分或中途停止、且沒有 FAIL 時，橫幅顯示黃底的「未完整測試」，不顯示 PASS；`.xlsx` 報告相同。
- 失敗項目列在 Log，內容與 CLI 最後的失敗列表相同；清單自動捲到第一個 FAIL。
- 報告存檔：與 CLI 相同，跑完呼叫 `WriteCsvReport()`、`WriteXlsxReport()`（`report.h`）存到執行檔旁的 `report/report_<日期>_<時間>.csv` / `.xlsx`；板子序號、操作員暫不加（#24）。範本的「匯出報告」是手動存 CSV 與 JSON；GUI 已自動存檔，按鈕改成開啟報告資料夾。
- 除錯 log：與 CLI 相同，測試時由 `QcWorker` 以 `RunLog`（`run_log.h`）邊測邊寫入同名的 `.log`，格式見 `README.md`；只測選取項、中途停止時也會存。
- 換板重測：結束後可直接再按「開始」測下一塊板，不必重新選 config 或重開 port。

### 6. Log 與手動收發
- Log 區顯示連線、測試與手動收發的訊息，每行加時間，可清除；另可用 `MainBoard::SetTrace` 顯示收發的封包，相當於 CLI 的 `--verbose`。
- UART Command W/D：把輸入的 HEX 或 ASCII 原樣送出，顯示收到的內容（範本最多等 500 ms，收到資料後 80 ms 沒有新資料就結束）。
- HEX 模式預設「自動補 CRC」，可以取消；ASCII 模式可選擇是否加 `\r\n`。範本的 HEX 模式不補 CRC。

### 7. 除錯工具（低優先度，初版不做）
- **MB RESET**：範本先關閉 port 再重開，DTR 不啟用、RTS 啟用 200 ms 後放開，等待約 0.5 秒後重新連線。時序與重置後要等多久尚未確認，實作前要問合作工程師。
- **MOD_ID 掃描**：對 MOD 0～7 × MCU 0～30 逐一送 FUNC 0x41 / SCMD 0x01（每筆等 35 ms，全部約 9 秒），列出有回應的裝置及 APP / BOOT 模式，並把第一個帶入 MOD / MCU 欄位。FUNC 0x41 不在協定文件中，實作前要先取得定義。位址公式取 `MOD_ID % 7`，MOD 7 與 MOD 0 位址相同，GUI 只掃 0～6。
- **I2C 掃描**：對選取的 bus 送 `I2C_SCAN`（0x17），列出找到的位址；範本每條 bus 等 2.5 秒。

## 五、架構與 core 的修改

### 1. 執行緒
- `QcRunner::Run()` 是同步呼叫，會一路跑到最後一項；GUI 必須把整個測試放到 worker thread，否則測試期間視窗會停止回應。
- `MainBoard` 與 `SerialPort` 不是執行緒安全的：開 port、測試、關 port 都在同一個 worker thread 裡做，UI thread 不直接碰它們。
- `Logger` 與 `Trace` 是在 worker thread 被呼叫，要用 Qt 的 queued signal 把結果送回 UI thread 再更新畫面。

### 2. `Prompt` 的跨執行緒等待
- `Prompt` 在 worker thread 被呼叫，必須等操作員回答才能回傳。
- 做法（`QcWorker::AskOperator()`）：worker 送 signal 給 UI thread 顯示對話框，自己以 `QWaitCondition` 等待，操作員按下按鈕後才回傳結果。
- 停止測試時要喚醒正在等待的 `Prompt` 並回傳 NO，否則 worker 會卡住。

### 3. 中途停止與選擇測項（已完成）
`QcRunner::Run()` 的第二個參數 `RunOptions`；全部用預設值時與命令列工具相同，跑全部測項。
- `selected`：要測哪些項目，與 `Items()` 一一對應。選取零件時會自動先測該 IC 的 `I2C_PING`。
- `skipManual`：跳過 `MANUAL_*`。
- `cancel`：由 UI thread 設為 `true` 即停止。執行中的那一項會跑完並關閉輸出，不在一筆請求的中途中斷。
- 沒有執行的項目一律回報為 SKIP，`detail` 寫明原因。操作員回答前就停止的測項也是 SKIP，不算 FAIL。
- 結果固定與 `Items()` 一一對應，`Logger` 也依序呼叫，所以 GUI 由已收到的筆數就知道目前執行到哪一項。
- 沒有 FAIL、但有項目因為沒選取、跳過人工確認或停止而沒測時，`ItemResult::leftOut` 為 `true`，`ReportTable::verdict` 為 `Incomplete`；所屬的 IC 與板卡列有 PASS 時，`ReportRow::incomplete` 為 `true`，顯示黃底「未完整」，不顯示 PASS。範本在這種情況顯示 PASS（板卡為「整板良品」），這裡刻意不同。config 停用的項目不算。

### 4. 連線（已完成）
原本在 `main.cpp` 的連線程式已移到 `src/core/connection.*`，命令列工具與 GUI 共用：
- `DefaultConnection()`：由 config 的 `uart_master` 取得連線設定，再由前端覆寫個別欄位。
- `OpenMainBoard()`：開啟序列埠並建立 `MainBoard`。
- `OpenMockMainBoard()`：建立模擬主板，供開發與展示使用。

### 5. 除錯工具與手動收發需要的 core 修改
除「手動收發」外，都等到要做除錯工具時再修改。

- `I2C_SCAN`：`MainBoard` 加上對應的方法。
- MOD_ID 掃描：`MainBoard::Transact()` 的 FUNC 固定為 0x44，要能送 0x41，且位址要能逐筆更換。
- MB RESET：`SerialPort` 加上控制 DTR / RTS 的方法。
- 手動收發（已完成）：`MainBoard::ExchangeRaw()`，原樣送出，不加位址與 CRC。
- 以上都在 worker thread 執行，與測試共用同一個 port，不能同時進行。

### 6. 建置
- 程式放在 `src/gui/`，只有 `BT_BUILD_GUI=ON` 時才建置（Qt 設定與 MCUControllerCPP 相同）。建置後以 `windeployqt` 把 Qt 的 DLL 放到執行檔旁。
- `bt_core` 維持不依賴 Qt。
- `bt_core` 的文字是 UTF-8，用 `QString::fromStdString` 轉換；檔案路徑則是系統編碼（`toLocal8Bit`）。
- 清單與報告共用同一份資料：`BuildReportTable()`（`report.h`），GUI 不自己彙總結果。
