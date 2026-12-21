# 待確認事項與進度

本檔是待確認事項的唯一正本。

| 節 | 內容 | 怎麼解決 |
|---|---|---|
| 一 | 已確認事項 | — |
| 二 | 待確認：通訊協定與 config（向合作工程師確認） | 寄給合作工程師 |
| 三 | 待確認：上機實測項目 | 接上真實主板後自行確認 |
| 四 | PC 端進度與待辦 | — |

## 一、已確認事項

- **專案方向**（2026-12-21 確認）：本專案改為 QC 測試軟體，只負責 PC 端。硬體與韌體（主板 STM32 端）全部由合作工程師負責。原本的 Arduino DUE 互測架構與韌體已移除。
- **第一階段範圍**（2026-12-21）：MB_MCU_V2.2、DB_LED_DRIVER_V3.0、DB_MCU_P_M_S_V3.0 三塊板子及其零件的檢測。
- **依據文件**（合作工程師提供，2026-12-15～12-18 版）：三塊板子的產品規格書、`IQC_PCB零件測試通訊協定_V1.0_1218`（整理於 `PROTOCOL.md`）、`test_config_3boards.json`（放在 `config/`）。
- **測試方式**：PC 只和主板 UART1 通訊；子板沒有 MCU，由主板透過 I2C 操作。config 的每一個 component 是一個測項，送出請求、依回覆內容判定，有錯就印出內容；全部通過代表板子與零件正常。
- **開發順序**：先完成命令列程式（`boardtest`），之後再用 Qt 做 GUI（重用 `bt_core`）。

## 二、待確認：通訊協定與 config（向合作工程師確認）

「PC 端目前做法」是確認前的暫定實作，確認後要回頭修改。

### A. 封包與傳輸

| # | 問題 | PC 端目前做法 | 影響位置 |
|---|------|---------------|----------|
| 1 | **LEN 的定義**：是 SCMD 到 payload 結尾的長度、只算 PAYLOAD，還是整包長度？請求與回應的算法是否相同？ | LEN = LEN 與 CRC 之間的 byte 數（請求 = 3 + payload，回應 = 4 + payload）。猜錯的話所有指令都會失敗 | `protocol.h`、`frame.cpp` |
| 2 | CRC16 的計算範圍是否從 ADDR 到 CRC 前一個 byte | 是 | `frame.cpp` |
| 3 | 回應是否一定帶回請求的 SEQ 與 SCMD；SEQ 的起始值與溢位規則有沒有要求 | 檢查兩者都要相同；SEQ 從 0 開始每次加 1 | `MainBoard::Transact()` |
| 4 | STATUS 只有 `0x00`、`0x02` 兩種嗎？STATUS = ERR_HW 時是否還有 RESP_PAYLOAD（例如錯誤碼） | 非 OK 一律 FAIL，有 payload 就原樣印出 | `MainBoard::Call()` |
| 5 | 帶 `OK(1/0)` 旗標的指令（`PCA9685_SET`、`MCP23017_SET`、`TCA9548_TEST`、`I2C_PING`）：晶片沒 ACK 時是回 STATUS_ERR_HW，還是 STATUS_OK 加 OK = 0？ | 兩種都判 FAIL | `QcRunner` |
| 6 | 主板收到位址不符、CRC 錯、LEN 錯、未知 SCMD 的封包時的行為（不回應或回錯誤） | 不回應就是逾時 FAIL | — |
| 7 | 各指令最長回應時間（MPRLS、ADS1015 需要轉換時間）；連續兩筆請求之間需不需要間隔 | 每筆等 1000 ms（`--timeout`），收到回應後立刻送下一筆 | `--timeout` |
| 8 | PC 端接哪一個介面：J34（USB-UART，FT232RL）或 J32（RS-485 轉接器）？`COM22` 是哪一個？若用 RS-485，轉接器會不會把 PC 自己送出的資料回送（echo） | 假設沒有 echo；有 echo 的話要加過濾 | `MainBoard::ReceiveFrame()` |
| 9 | J34 的 FT232RL 以 DTR / RTS 讓 STM32 進入 bootloader：開 COM port 時 DTR / RTS 應維持什麼狀態才不會重置或進入 bootloader？開 port 後要不要等主板開機 | DTR、RTS 都不拉起（可用 `--dtr`、`--rts` 改），開 port 後不等待 | `SerialPort::Open()` |
| 10 | 主板 `mod_id = 0x03`、`mcu_id = 0x10`（位址 0x6E）是否為產線固定值 | 從 config 讀取，可用 `--mod-id`、`--mcu-id` 覆寫 | config |

### B. 指令語意

| # | 問題 | PC 端目前做法 |
|---|------|---------------|
| 11 | `GPIO_WRITE` 與 `GPIO_READ` 的完整 bit 對照表（config 只用到 bit 0、2、5、12）。J11 的黃燈與蜂鳴器、LS1 板載蜂鳴器、PWR_EN 各在哪個 bit | 依 config 的 `bit` |
| 12 | `GPIO_WRITE` 的 MASK：是否只改 MASK 內的 bit、其餘保持不變 | 只送單一 bit 的 MASK |
| 13 | 人工確認項目（`MANUAL_*`）結束後要不要關掉輸出？由 PC 送關閉指令是否正確 | 開啟 → 問操作員 → 關閉（GPIO 寫 0、PCA duty 0、MCP 該 bit 寫 0）；關閉失敗也判 FAIL |
| 14 | `PCA9685_SET`、`MCP23017_SET` 每次都會「自動初始化」嗎？初始化會不會清掉其他通道或 OLATA 的其他 bit | 每項只動自己的通道或 bit |
| 15 | `PCA9685_SET` 的 DUTY = 0 是否為完全關閉 | 用 duty 0 關閉 |
| 16 | `MPRLS_READ` 的 STATUS byte 是感測器原始 status 嗎？哪些值代表良品（感測器手冊的正常值為 0x40）？要不要列入判定 | 只顯示，不判定 |
| 17 | `NPI_READ` 的 BRIDGE_ST 的意義與良品值 | 只顯示，不判定 |
| 18 | `ADS1015_READ_CH` 的 RAW12 是 12-bit 的有號值嗎 | 以 int16 顯示，不判定 |
| 19 | `TCA9548_TEST` 的 OK 是代表寫入 ACK，還是代表讀回值 = 0x00 | OK = 1 且 MASK_RB = 0x00 才 PASS |
| 20 | `MUX_ADDR = 0x00` 是否代表「不經過多工器」 | 是 |

### C. config 內容

| # | 問題 |
|---|------|
| 21 | **DB_LED 的多工器通道與規格書不一致**：規格書寫 MPR 壓力感測器在通道 0 與 5、SHT41 在通道 3；config 是 MPRLS_2 在通道 3、SHT41 在通道 5。以哪個為準？ |
| 22 | DB_LED PCA9685 的通道對照：規格書只寫 H0～H7 是 LED；config 的 PUMP_24V（CH8）、PUMP_A（CH15）、FAN_B（CH14）對應哪個接頭？FAN_B 的提示寫「FAN/PUMP_B (J20)」，但規格書 FANA / FANB 在 J21、PUMPA / PUMPB 在 J20 |
| 23 | 未列入 config 的零件是否刻意不測：DB_LED 的 LED CH5～CH7（對位光、相機補光、預留）、PUMP_B、FAN_A、VALVE_4～7；DB_P_M_S 的 GPOUT0～3；MB 的 ORIN 19V（`ORIN_V`、`ORIN_OK`）、TEC 四組（`TEC_READ`）、GPIO_READ 的輸入、I2C5 上的 EEPROM（CAT24C04） |
| 24 | `MCP_READ_GPB`（DB_LED 限位開關）沒有期望值，目前只顯示讀值、讀得到就 PASS。產線是否要接治具給固定輸入並比對期望值 |
| 25 | DB_P_M_S 的 `ADS1015_CH` 範圍 0～3300 mV 幾乎一定通過。規格書說閥門輸出經 9.1k / 2.4k 分壓（12V → 約 2.5V），建議改成「閥門 OFF 時約 2.5V、ON 時接近 0V」並與 `SOL_VALVE_x` 的開關連動自動判定，是否採用？需要時要定義新的 `kind` 或欄位 |
| 26 | `MPRLS` 範圍 10～20 psi 是以「不加壓、量大氣壓（約 14.7 psi）」為前提嗎？SHT41、NPI 的範圍是否已是產線條件 |
| 27 | 要不要用 `I2C_PING` 或 `I2C_SCAN` 先確認每顆晶片都有 ACK，再做功能測試 |
| 28 | config 有沒有 schema 文件：各 `kind` 必填欄位、`bus_type`、`bus`、`ic` 的用途（PC 端目前不讀取）、`enabled` 省略時的預設值（PC 端視為 true） |

### D. 產線流程

| # | 問題 |
|---|------|
| 29 | 測項失敗時要繼續跑完（目前做法）還是立即停止 |
| 30 | 測試報告要不要存檔（CSV / log）、要不要記錄板子序號、操作員、時間 |

## 三、待確認：上機實測項目（自行確認）

- Windows 序列埠只確認過能列出 COM port、開啟失敗時會正確回報錯誤，還沒接過真實 COM port 收發；921600 bps 需確認 USB-UART 驅動支援。
- 主控台輸出已切到 UTF-8（config 的提示是中文），需在實際使用的終端機（cmd、PowerShell、Windows Terminal）確認中文顯示正常。
- 預設逾時 1000 ms 是否合適（見 #7）。
- VS Code + `CMakePresets.json` 的建置流程尚未實際跑過。

## 四、PC 端進度與待辦

- **已完成（僅於模擬主板驗證）**：封包編解碼與 CRC、config 載入與檢查、10 種 `kind` 的測項、人工確認提示、`run` / `selftest` / `send` / `ports` 指令。g++ 與 MSVC 14.29.30133 編譯零警告，`selftest` 與 `--inject-fault` 結果正確。
- **尚未驗證**：真實主板與時序。第二節的暫定做法確認後要回頭修改，特別是 #1 LEN 的定義。
- **待辦**：Qt GUI（`src/gui`，`BT_BUILD_GUI=ON`，重用 `bt_core`）；依 #30 的答案決定報告存檔格式。
- 序列埠只實作 Windows（Win32 API），其他平台只能跑 `selftest` 與 `--mock`。
