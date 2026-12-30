# BoardInterfaceTest

PC 端 QC 測試程式：依測試 config（JSON）透過序列埠對主板 MB_MCU_V2.2 下指令，檢測主板與子板 DB_LED_DRIVER_V3.0、DB_MCU_P_M_S_V3.0 的電源與零件。通訊協定為合作工程師提供的 IQC 協定（FUNC 0x44，見 `docs/PROTOCOL.md`）；硬體與主板韌體由合作工程師負責。C++20，CMake + Ninja + MSVC，環境與 MCUControllerCPP 相同。

## 結構

```
src/core/   不依賴 Qt 的核心函式庫 bt_core（之後的 Qt GUI 直接重用）
  status.h / hex.*        錯誤型別、hex 工具
  transport.h             ITransport：位元組通道
  serial_port.*           Win32 序列埠（ITransport 實作）
  protocol.*              指令代碼、狀態碼、回覆長度、slave 位址公式（唯一定義處）
  frame.*                 封包編解碼、Modbus CRC16
  main_board.*            主板 API：ReadPowerStatus()、Pca9685Set() ...，一次呼叫 = 一筆請求與回應
  json.*                  簡易 JSON 解析
  test_config.*           載入並檢查測試 config
  qc_runner.*             依 config 逐項測試、判定 PASS / FAIL / SKIP
  report.*                測試結果輸出成 CSV 與 .xlsx 報告
  run_log.*               除錯用的 .log：邊測邊寫入設定、每筆封包、操作員回答與判定
  xlsx_writer.*           最小的 .xlsx 輸出（不壓縮的 zip + XML），欄寬依資料長度調整
  crc32.*                 CRC-32（.xlsx 的 zip 與 log 裡的 config 檢查碼）
  mock_main_board.*       模擬主板，沒有硬體也能跑完整流程
  connection.*            連線設定，開啟真實或模擬主板（命令列與之後的 GUI 共用）
src/cli/main.cpp          命令列程式 boardtest
src/gui/                  Qt GUI boardtest_gui（main_window、qc_worker、views/ 畫面區塊、widgets/ 共用元件）
config/                   測試 config（test_config_3boards.json，合作工程師提供）
cmake/                    建置時產生程式版本（git commit），供 .log 使用
resources/                cytesi.ico、cytesi.rc（執行檔與視窗的圖示，由 CYTESI logo 產生）
docs/                     PROTOCOL.md（通訊協定）、OPEN_ITEMS.md（待確認事項）、GUI.md（GUI 需求與設計）、FLOW.md（呼叫流程：命令列到封包）、HARDWARE_TEST.md（上板測試流程）、USER_GUIDE.md（使用說明書：測試員）、ENGINEER_GUIDE.md（工程說明書：安裝、設定、故障分析）
```

## 建置（VS Code）

用 VS Code 開啟此資料夾即可，`.vscode/settings.json` 與 `CMakePresets.json` 沿用 MCUControllerCPP 的設定（Ninja、MSVC 14.29.30133、x64-release）。Qt 在 `BT_BUILD_GUI=ON` 時才會被尋找，預設只建置命令列程式。執行檔在 `out/build/x64-release/boardtest.exe`；每次 build 都會把專案的 `config/` 複製到執行檔旁邊（`out/build/x64-release/config/`），所以要改 config 請改專案根目錄那份，執行檔旁的會被覆蓋。

### 建置 GUI

需要 Qt 6.5.3（msvc2019_64）。在 VS Code 按 `Ctrl+Shift+P` 執行「CMake: Edit CMake Cache (UI)」，勾選 `BT_BUILD_GUI` 後存檔，再建置一次。設定會留在 build 目錄，不需每次設定。執行檔是 `out/build/x64-release/boardtest_gui.exe`，Qt 的 DLL 會自動複製到旁邊，可以直接點兩下執行。

## GUI（boardtest_gui）

與 `boardtest` 使用相同的測項、判定、config 與報告資料夾。兩者不能同時開啟同一個 COM port。

1. 選擇 COM port，按「開啟 UART1」。沒有主板時選「模擬主板」，可以操作完整流程。
2. 按「全板測試」；或在清單選取板卡、IC、零件（可用 Ctrl / Shift 多選）後按「單測選取項」。
3. 人工確認項目會跳出對話框，按 YES 或 NO；關閉對話框視為 NO。
4. 橫幅顯示結果，報告自動存到 `report/` 下該次測試的資料夾。沒有失敗、但有任何項目 SKIP（只測一部分、中途停止、config 停用等）時顯示「未完整測試」，不會顯示 PASS。

| 參數 | 說明 |
|---|---|
| `--config FILE` | 啟動時載入的 config，預設為執行檔旁的 `config/test_config_3boards.json` |

「模擬主板」固定列在 COM port 選單最後，不會自動選到。使用時橫幅與 `.xlsx` 報告都標示「模擬」（例如「模擬 PASS」），報告資料夾與檔名為 `mock_report_<日期>_<時間>`，不會與真實測試的報告混淆。`.csv` 只從檔名區分。

## 釋出給 QC 廠商

在 VS Code 以 x64-release 建置後，在專案根目錄執行：

```
cmake --install out/build/x64-release
```

會產生 `out/install/x64-release/`（preset 的 `installDir`），整個資料夾給廠商即可，不需要專案的其他檔案：

```
boardtest.exe
boardtest_gui.exe、Qt 的 DLL 與外掛資料夾（有建置 GUI 時）
msvcp140.dll、vcruntime140.dll、vcruntime140_1.dll 等 10 個 MSVC runtime DLL
config/test_config_3boards.json
```

- runtime 維持動態連結（`/MD`，之後的 Qt GUI 也必須用 `/MD`），DLL 直接放在 exe 旁邊，廠商電腦不必安裝 VC++ Redistributable。DLL 取自 vcvars 指向的 redist 資料夾（`VCToolsRedistDir`，本機為 14.51）；較新的 runtime 可執行 14.29 編譯的程式。找不到時 CMake configure 會顯示 warning。
- 廠商通常只需要改 `config/` 裡的 `uart_master.port`（每台電腦的 COM 編號不同），或執行時加 `--port COMx`。測項與判定範圍也在 config 裡，改了就會改變 QC 標準。
- 報告寫在資料夾內的 `report/`，所以資料夾要放在可寫入的位置（不要放在 `C:\Program Files`）。
- 出新版時若整包覆蓋，廠商改過的 config 會被蓋掉，要先保留。

## 使用方法

預設 config 與報告都放在**執行檔所在的資料夾**，不管從哪個目錄執行都一樣：預設 config 是 `<執行檔資料夾>/config/test_config_3boards.json`，報告存到 `<執行檔資料夾>/report/`。`--config` 指定的路徑則和一般命令列一樣，相對於目前目錄。

| 指令 | 用途 |
|---|---|
| `boardtest ports` | 列出電腦上的 COM port |
| `boardtest run` | 正式測試：依 config 逐項測試，人工確認項目會停下來問操作員（輸入 `y` / `n`） |
| `boardtest selftest [--inject-fault]` | 用模擬主板跑完整個 config，不需硬體；人工確認項目自動回答 YES。加 `--inject-fault` 會故意製造錯誤，確認測試抓得到 |
| `boardtest send <SCMD> [PAYLOAD]` | 送一筆請求並印出回覆，PAYLOAD 是不含空白的 hex，例如 `send 0x10`、`send 0x26 0570` |
| `boardtest help` | 顯示所有參數 |

常見流程：

```
boardtest selftest                       # 沒有硬體，先確認程式本身與 config 正常
boardtest ports                          # 找出 COM 編號
boardtest send --port COM22 0x10         # 確認主板有回應（讀電源）
boardtest run --port COM22               # 全部測項
boardtest run --port COM22 --verbose     # 印出每一筆 TX / RX 封包，排查用
```

### 參數（`run`、`send`；`selftest` 只用 `--config`、`--inject-fault`、`--verbose`）

連線設定預設取自 config 的 `uart_master`，命令列可覆寫。

| 參數 | 預設 | 說明 |
|---|---|---|
| `--config FILE` | 執行檔旁的 `config/test_config_3boards.json` | 測試 config |
| `--port COMx` | `uart_master.port` | COM port |
| `--baud N` | `uart_master.baudrate` | 921600 |
| `--mod-id N`、`--mcu-id N` | `uart_master.mod_id`、`mcu_id` | 決定主板 slave 位址 |
| `--timeout MS` | 2000 | 每筆請求等待回覆的時間 |
| `--dtr`、`--rts` | 不啟用 | 開 port 後啟用（assert）DTR / RTS；FT232RL 的 DTR# / RTS# 腳為低電位有效，啟用時腳位為低電位（主板 USB-UART 以這兩條線控制 bootloader，見 `docs/OPEN_ITEMS.md` #9、#10） |
| `--mock` | 關 | 改用模擬主板 |
| `--verbose` | 關 | 印出每一筆 TX / RX 封包（`send` 一律印出） |

### 測試報告

`run` 與 `selftest`（含 `--inject-fault`）每次測試都會在 `<執行檔資料夾>/report/` 下建立一個資料夾 `report_<YYYYMMDD>_<HHMMSS>/`，裡面是三個與資料夾同名的檔案：`.csv`（給程式讀取）、`.xlsx`（給人看）與 `.log`（除錯用，見下方「除錯 log」）。使用模擬主板時（`selftest`、`run --mock`、GUI 的「模擬主板」），資料夾與檔名改為 `mock_report_…`，`.xlsx` 橫幅標示「模擬」。時間為該次測試開始的本機時間，`report/` 不存在時會自動建立，已列入 `.gitignore`。

版面依合作工程師提供的操作畫面範本，依 config 順序排成三層樹狀：板卡 → IC（device）→ 零件（component，即測項）。

| 欄位 | 板卡列 | IC 列 | 零件列 |
|---|---|---|---|
| 板卡 / 角色 / 零件 | `board` | `role` | `name` |
| 匯流排 | board 的 `bus` | board 的 `bus` | - |
| IC / 類型 | board 的 `bus_type` | `ic` | `kind` |
| Addr | - | `addr`（0x00 顯示 -） | - |
| MUX | - | `mux_addr = 0x00` 顯示「直連」，否則如 `0x70 CH3` | - |
| 結果 | 彙總（另有 `未完整`） | 彙總（另有 `未完整`） | `PASS`、`FAIL`、`SKIP` |
| STM32 回傳數值 / 判定說明 | 彙總說明 | 彙總說明 | 讀到的數值與判定範圍；失敗或 SKIP 時以 `; ` 接上原因 |

- 板卡與 IC 列的結果由底下的零件彙總：有任何 FAIL 就是 FAIL（「有不良項目」），測過的都通過就是 PASS（「全部通過」），全部 SKIP 時為 SKIP（「未測試」）。沒有 FAIL、但有項目 SKIP（不論原因：沒選取、跳過人工確認、中途停止或 config 停用）時為「未完整」（「已測項目通過，部分項目未測」；只有 `I2C_PING` 通過、零件都沒測時為「零件未測試」），不會顯示 PASS。整體結果用同一規則：有 FAIL 就是 FAIL，沒有 FAIL 但有 SKIP（包含全部 SKIP）就是「未完整測試」，全部通過才是 PASS；命令列的 `RESULT` 依序顯示 `FAIL`、`INCOMPLETE`、`PASS`。I2C 板卡的 IC 列另包含 `I2C_PING` 的結果，說明欄前面會加上「I2C ACK OK」或「NACK / 無回應」。
- `.xlsx`：最上方是整體結果的橫幅（PASS 綠底、FAIL 紅底、「未完整測試」黃底，括號內為測項（含 `I2C_PING`）的通過 / 失敗數，有 SKIP 時一併列出），接著是標題列與欄位名稱（捲動時固定）；每列依結果著色（PASS 綠、FAIL 紅、SKIP 灰、未完整黃），名稱依層級縮排，IC 與零件列可用 Excel 左側的 +/- 收合；各欄欄寬依該欄最長的資料調整（中文字算兩個字元寬）。
- CSV：與 `.xlsx` 表格相同的列與欄，最前面多一個「層級」欄（板卡、IC、零件），沒有橫幅、標題與顏色。UTF-8（含 BOM，Excel 直接開啟中文不會亂碼）、CRLF 換行，含逗號或引號的欄位依 RFC 4180 加上引號。
- 數值與原因的文字與終端機相同（英文）。寫檔失敗只在 stderr 顯示 warning，不影響退出碼。板子序號、操作員尚未記錄（見 `docs/OPEN_ITEMS.md` #24）。

### 除錯 log

`.log` 用來分析結果為何與預期（例如合作工程師的 Python 測試程式）不同，PASS / FAIL 仍以 CSV / `.xlsx` 為準。測試進行中逐行寫入，程式中途當掉也會保留到最後一行；結尾沒有 `result` 代表該次測試沒有跑完。

```
[1] MB_MCU_V2.2 / POWER_ADC / 24V_DET (PB1)  kind=ADC_PWR
09:09:11.785  TX  SCMD=0x10 (POWER_STATUS) SEQ=0 PAYLOAD=[-]  RAW=6E 44 03 10 00 00 F9 1B
09:09:11.785  RX  SCMD=0x10 (POWER_STATUS) SEQ=0 STATUS=0x00 (OK) PAYLOAD=[5D CA ...]  RAW=6E 44 0F ...  after 0 ms
09:09:11.786  PASS  24.010 V [22.8, 25.2]
```

- 檔頭：程式版本（git commit，`-dirty` 表示建置時有未提交的修改）、開始時間、config 路徑與 CRC32（內容相同則相同，不含 BOM）、port 與 baud、slave 位址、DTR / RTS（模擬主板不列）、timeout、測試範圍。
- 每個測項：編號與 I2C 位址，接著是每筆 TX / RX、人工確認的問題與回答（`ASK`、`ANSWER`）、判定結果。`after N ms` 是從送出請求或提問開始算的時間；PC 端收完並找到正確回覆才記錄 RX，所以包含接收時間。
- `RX (dropped)`：正確回覆之前略過的雜訊或其他封包。`NO VALID REPLY`：逾時，後面是這段時間收到的全部內容。`NOTHING RECEIVED`：完全沒有收到資料。送出前清掉的殘留資料不會記錄。
- 和 Python 測試程式比對時，比較 SCMD、PAYLOAD、STATUS 即可，不要直接比 RAW：兩邊的 SEQ 起始值不同（PC 端 0、Python 1），CRC 也就不同。其他已知差異：逾時 2000 ms 與 800 ms、DTR / RTS 不啟用與啟用、Python 不檢查回覆的 SEQ、不因人工項目的指令失敗而判 FAIL、`MPRLS` / `NPI` 的 STATUS 只顯示不判定。
- 與報告相同，寫檔失敗只顯示 warning，不影響測試與退出碼。`send` 與 GUI 的手動收發不會存 log。

### 退出碼

0 全部通過、1 有測項失敗、2 用法、config 或連線錯誤、3 未完整測試（沒有失敗，但有項目 SKIP）。

## 測試 config

結構為 `boards[] → devices[] → components[]`，**每個 component 是一個測項**（I2C 板卡的每個 device 另有一個 `I2C_PING` 測項），依檔案順序執行。`board` 或 `device` 的 `enabled` 為 `false` 時，底下的測項顯示 SKIP，整體結果最多為「未完整測試」；只測部分板子時若要得到 PASS，要使用不含其他板子的 config。device 提供 `bus_id`、`addr`、`mux_addr`、`mux_ch`（`mux_addr = 0x00` 表示不經過多工器）；數字可寫成 JSON 數字或字串（`"0x40"`）。`bus_type`（board）為 `"I2C"` 時，底下每個 device 會先測 `I2C_PING`，省略或其他值則不測。`bus`（board）與 `ic`（device）只用於報告顯示，可省略。config 有錯（缺欄位、超出範圍、未知 `kind`）時程式直接停止並指出位置。

## 測項

依 component 的 `kind` 決定送出的指令與判定方式。雜訊、CRC 錯誤或不是這筆請求的回覆（SCMD、SEQ 不符）會略過並繼續等待，逾時仍沒有正確回覆才算通訊失敗。任何測項只要通訊失敗、payload 太短或 STATUS 不是 OK，就判 FAIL 並印出收到的內容。

`bus_type` 為 `"I2C"` 的板卡，每個 device 會先送 `I2C_PING` 確認 IC 有回應（測項名稱 `I2C_PING`，ACK_OK = 1 為 PASS）。失敗時該項 FAIL，底下的零件不測，標示為 SKIP。

| `kind` | 指令 | 判定 | 必要欄位 |
|---|---|---|---|
| `ADC_PWR` | POWER_STATUS | `key` 指定的電壓（V）在 `min`～`max` | `key`（v24、v12、v5、v3v3、orin_v）、`min`、`max` |
| `MANUAL_GPIO` | GPIO_WRITE | 開啟該 bit → 操作員回答 y → 關閉 | `bit`（0～15）、`prompt` |
| `MANUAL_PCA` | PCA9685_SET | 設定 duty、OK = 1 → 操作員回答 y → duty 0 | `ch`（0～15）、`duty`（0～100）、`prompt` |
| `MANUAL_MCP_OUT` | MCP23017_SET | GPA 該 bit 寫 1、OK = 1 → 操作員回答 y → 寫 0 | `bit`（0～7）、`prompt` |
| `MCP_READ_GPB` | MCP23017_READ_IN | 讀得到就 PASS，只顯示 GPB 值 | — |
| `MPRLS` | MPRLS_READ | 壓力（psi）在 `min`～`max`，且 STATUS = 0x00 | `min`、`max` |
| `SHT41` | SHT41_READ | 溫度在 `t_min`～`t_max`，且濕度在 `rh_min`～`rh_max` | 四個都要 |
| `NPI` | NPI_READ | 14-bit 原始值在 `raw_min`～`raw_max`，且 BRIDGE_ST = 0x00 | `raw_min`、`raw_max` |
| `TCA9548_INIT` | TCA9548_TEST | OK = 1；讀回的 mask 只顯示 | —（多工器位址取 device 的 `addr`） |
| `ADS1015_CH` | ADS1015_READ_CH | 電壓（mV）在 `min_mv`～`max_mv` | `ch`（0～3）、`min_mv`、`max_mv` |

`MANUAL_PCA`、`MANUAL_MCP_OUT`、`MCP_READ_GPB`、`TCA9548_INIT` 的指令沒有多工器欄位，device 的 `mux_addr` 必須是 0x00。

目前的 `config/test_config_3boards.json` 共 45 項：35 個零件（主板 8、DB_LED 18、DB_P_M_S 9）加 10 個 IC 的 `I2C_PING`（DB_LED 7、DB_P_M_S 3），其中 20 項需要人工確認。

## 現況

- **尚未驗證**：全部測項只在模擬主板上驗證過，尚未接真實主板與時序。協定問題已由合作工程師全部回覆，見 `docs/OPEN_ITEMS.md`。
- **已驗證**：g++（Qt MinGW 11.2）與 MSVC 14.29.30133 編譯零警告，`selftest` 與 `--inject-fault` 結果正確。VS Code（`CMakePresets.json` + `.vscode/settings.json`）與命令列（vcvars 加 Ninja）兩種建置方式都能正常建置與執行。
- **GUI**：初版已完成，只以模擬主板操作過；真實主板先用 `boardtest` 測過後再用 GUI。設計見 `docs/GUI.md`。
