# 待確認事項與進度

本檔是待確認事項的唯一正本。

| 節 | 內容 | 怎麼解決 |
|---|---|---|
| 一 | 已確認事項 | — |
| 二 | 待確認：會影響 QC 軟體（需要合作工程師回答） | 寄給合作工程師，回覆後修改程式 |
| 三 | 待確認：請合作工程師核對 config | 寄給合作工程師，由對方修改 config，程式不必改 |
| 四 | 待確認：上機實測項目 | 接上真實主板後自行確認 |
| 五 | PC 端進度與待辦 | — |

## 一、已確認事項

- **專案方向**（2026-12-21 確認）：本專案改為 QC 測試軟體，只負責 PC 端。硬體與韌體（主板 STM32 端）全部由合作工程師負責。原本的 Arduino DUE 互測架構與韌體已移除。
- **第一階段範圍**（2026-12-21）：MB_MCU_V2.2、DB_LED_DRIVER_V3.0、DB_MCU_P_M_S_V3.0 三塊板子及其零件的檢測。
- **依據文件**（合作工程師提供，2026-12-15～12-18 版）：三塊板子的產品規格書、`IQC_PCB零件測試通訊協定_V1.0_1218`（整理於 `PROTOCOL.md`）、`test_config_3boards.json`（放在 `config/`）。
- **測試方式**：PC 只和主板 UART1 通訊；子板沒有 MCU，由主板透過 I2C 操作。config 的每一個 component 是一個測項，送出請求、依回覆內容判定，有錯就印出內容；全部通過代表板子與零件正常。
- **開發順序**：先完成命令列程式（`boardtest`），之後再用 Qt 做 GUI（重用 `bt_core`）。

## 二、待確認：會影響 QC 軟體（需要合作工程師回答）

答案會決定程式怎麼寫；「PC 端目前做法」是確認前的暫定實作，確認後要回頭修改。

### A. 封包格式

| # | 問題 | PC 端目前做法 | 影響位置 |
|---|------|---------------|----------|
| 1 | **LEN 的定義與大小**：LEN 計算的是哪一段（只算 PAYLOAD、SCMD 到 payload 結尾，還是整包）？LEN 本身佔幾個 byte？請求與回應的算法是否相同？ | LEN 佔 1 byte，值為 LEN 與 CRC 之間的 byte 數（請求 = 3 + payload，回應 = 4 + payload）。猜錯的話所有指令都會失敗 | `protocol.h`、`frame.cpp` |
| 2 | **欄位型別記號**：協定文件的 `(B)`、`(H)`、`(h)`、`(i)` 文件中沒有定義。是否為 Python `struct` 的記法：`B` = uint8、`H` = uint16、`h` = int16、`i` = int32？`h`、`i` 是否為有號數（二補數）？ | 依此解讀（各指令標示的總長度都對得上，例如 GPIO_WRITE 的 `MASK(H) VAL(H)` 共 4B） | `main_board.cpp`、`PROTOCOL.md` 第 3 節 |
| 3 | CRC16 的計算範圍是否從 ADDR 到 CRC 前一個 byte | 是 | `frame.cpp` |
| 4 | 回應是否一定帶回請求的 SEQ 與 SCMD；SEQ 的起始值與溢位規則有沒有要求 | 檢查兩者都要相同；SEQ 從 0 開始每次加 1 | `MainBoard::Transact()` |
| 5 | STATUS 只有 `0x00`、`0x02` 兩種嗎？STATUS = ERR_HW 時是否還有 RESP_PAYLOAD（例如錯誤碼） | 非 OK 一律 FAIL，有 payload 就原樣印出 | `MainBoard::Call()` |
| 6 | **I2C 晶片沒 ACK 時的回應方式**（所有經過 I2C 的指令）：(1) 晶片或多工器（TCA9548）沒 ACK 時，是否**一律**回 STATUS_ERR_HW？會不會回 STATUS_OK，並附上預設值（如 0x00、0xFF）或上一次的資料？(2) 帶 `OK(1/0)` 旗標的指令（`PCA9685_SET`、`MCP23017_SET`、`TCA9548_TEST`、`I2C_PING`）：`OK = 0` 與 STATUS_ERR_HW 各在什麼情況下出現？晶片沒 ACK 時回哪一種？(3) STATUS_ERR_HW 時能不能分辨是多工器還是後面的晶片沒 ACK（與 #5 一併回答） | (1) 只要 STATUS_OK 就解析數值。`MCP_READ_GPB` 只顯示 GPB 值、不判定，若沒 ACK 卻回 STATUS_OK，會被判 PASS；其他量測項目只有在數值剛好落在範圍內時才會誤判。(2) STATUS_ERR_HW 與 OK = 0 都判 FAIL，只差在錯誤訊息；之後若用 `I2C_PING` 確認晶片是否存在（#26、#34），`ACK_OK = 0` 要顯示為「NACK / 無回應」，就必須能區分兩者。(3) 不區分，只印 STATUS 與原始 payload | `MainBoard::Call()`、`QcRunner` |
| 7 | 主板收到位址不符、CRC 錯、LEN 錯、未知 SCMD 的封包時的行為（不回應或回錯誤） | 不回應就是逾時 FAIL | — |
| 8 | 各指令最長回應時間（MPRLS、ADS1015 需要轉換時間）；連續兩筆請求之間需不需要間隔 | 每筆等 1000 ms（`--timeout`），收到回應後立刻送下一筆 | `--timeout` |

### B. PC 與主板的連線

| # | 問題 | PC 端目前做法 | 影響位置 |
|---|------|---------------|----------|
| 9 | **產線 PC 接主板的哪個接頭**：J34（USB-UART，FT232RL）還是 J32（RS-485 轉接器）？config 的 `COM22` 是哪一個？ | — | 決定 #10、#11 是否需要處理 |
| 10 | 若接 J34：FT232RL 以 DTR / RTS 讓 STM32 重開機或進入 bootloader，開 COM port 時 DTR / RTS 應啟用（assert）還是不啟用？（FT232RL 腳位為低電位有效：啟用 = 腳位低電位）開 port 後要不要等主板開機 | DTR、RTS 都不啟用（可用 `--dtr`、`--rts` 改），開 port 後不等待 | `SerialPort::Open()` |
| 11 | 若接 J32：RS-485 轉接器會不會把 PC 自己送出的資料回送（echo） | 假設沒有 echo；有的話要加過濾 | `MainBoard::ReceiveFrame()` |
| 12 | 主板 `mod_id = 0x03`、`mcu_id = 0x10`（位址 0x6E）是否為產線固定值 | 從 config 讀取，可用 `--mod-id`、`--mcu-id` 覆寫 | config |

### C. 指令語意

| # | 問題 | PC 端目前做法 |
|---|------|---------------|
| 13 | **`GPIO_WRITE` 的 MASK**：是否只改 MASK 標出的 bit、其餘 bit 維持原狀？若韌體忽略 MASK、把 VAL 寫進全部 16 支腳，PC 關閉單一輸出時（VAL = 0）會把其他輸出（可能含 PWR_EN）一起關掉 | 只送單一 bit 的 MASK |
| 14 | 人工確認項目（`MANUAL_*`）結束後要不要關掉輸出？由 PC 送關閉指令是否正確 | 開啟 → 問操作員 → 關閉（GPIO 寫 0、PCA duty 0、MCP 該 bit 寫 0）；關閉失敗也判 FAIL |
| 15 | `PCA9685_SET`、`MCP23017_SET` 每次都會「自動初始化」嗎？初始化會不會清掉其他通道或 OLATA 的其他 bit；`MCP23017_SET` 的 MASK_A 是否與 #13 相同，只改標出的 bit | 每項只動自己的通道或 bit |
| 16 | `PCA9685_SET` 的 DUTY = 0 是否為完全關閉 | 用 duty 0 關閉 |
| 17 | `MUX_ADDR = 0x00` 是否代表「不經過多工器」 | 是 |
| 18 | `TCA9548_TEST` 的 OK 是代表寫入 ACK，還是代表讀回值 = 0x00 | OK = 1 且 MASK_RB = 0x00 才 PASS |
| 19 | `MPRLS_READ` 的 STATUS byte 是感測器原始 status 嗎？哪些值代表良品（感測器手冊的正常值為 0x40）？要不要列入判定 | 只顯示，不判定 |
| 20 | `NPI_READ` 的 BRIDGE_ST 的意義與良品值 | 只顯示，不判定 |
| 21 | `ADS1015_READ_CH` 的 RAW12 是 12-bit 的有號值嗎 | 以 int16 顯示，不判定 |
| 22 | config 有沒有 schema 文件：各 `kind` 的必填欄位與意義、各 `kind` 對應哪個 SCMD、`enabled` 省略時的預設值、`bus_type`、`bus`、`ic` 的用途；`ADC_PWR` 的 `min` / `max` 是否以 V 為單位（POWER_STATUS 回應為 mV） | 依現有 config 推得各 `kind` 的欄位（見 `README.md`）；`kind` ↔ SCMD 由名稱與 `key` 推論（見 `PROTOCOL.md` 指令表最後一欄）；`ADC_PWR` 依 `unit: "V"` 把回應的 mV 除以 1000 再比對；`enabled` 省略視為 true；`bus_type`、`bus`、`ic` 只用於報告顯示 |

### D. 產線流程

| # | 問題 | PC 端目前做法 |
|---|------|---------------|
| 23 | 測項失敗時要繼續跑完還是立即停止 | 跑完全部再列出失敗項目 |
| 24 | 測試報告要不要存檔（CSV / log）、要不要記錄板子序號、操作員、時間 | 每次 `run` / `selftest` 存一份 CSV 與 .xlsx（執行檔旁的 `report/report_<日期>_<時間>.csv` / `.xlsx`，欄位見 `README.md`）；序號、操作員未記錄 |
| 25 | **產線 PC 的作業系統**：產線測試用的電腦是 Windows 嗎？版本（Windows 10 / 11、是否 LTSC）、64 位元？有沒有可能改用 Linux 工控機或 Raspberry Pi 當治具？能不能安裝 FTDI 驅動與執行環境（需不需要系統管理員權限） | 只支援 Windows（`SerialPort` 用 Win32 API）；其他平台要另外實作 `SerialPort`，其餘程式不必改 |

### E. 測試範圍

| # | 問題 | PC 端目前做法 |
|---|------|---------------|
| 26 | **QC 是否要涵蓋協定的全部 15 個指令？** 目前測項完全由 config 決定，只用到 10 個指令；`I2C_TRANSFER`（0x11）、`TEC_READ`（0x13）、`GPIO_READ`（0x15）、`I2C_SCAN`（0x17）、`I2C_PING`（0x18）沒有任何 config 項目使用。若要測，請說明每個指令要對哪些對象測（bus、晶片位址、暫存器、TEC 通道）、送什麼參數、回應什麼值才算 PASS，以及要在 config 用什麼 `kind` 與欄位描述。另外，合作工程師提供的操作畫面範本中，IC 列有自己的結果（「I2C ACK OK」/「NACK / 無回應」），且 IC 判 FAIL 時底下的零件沒有測：是否要在測零件前先對每個 IC 送 `I2C_PING`，失敗就跳過該 IC 的零件 | 只測 config 列出的項目；報告的 IC 列結果由底下零件彙總，不另外測；這 5 個指令只能用 `boardtest send` 手動送出，不解析回應 |

## 三、待確認：請合作工程師核對 config

QC 軟體只照 config 填的值送出指令，這些問題不影響程式，但 config 若有誤，好的板子會被判 FAIL（看起來像軟體問題），或壞的板子會被判 PASS。

| # | 問題 |
|---|------|
| 27 | **DB_LED 的多工器通道與規格書不一致**：規格書寫 MPR 壓力感測器在通道 0 與 5、SHT41 在通道 3；config 是 MPRLS_2 在通道 3、SHT41 在通道 5。以哪個為準？ |
| 28 | **主板 `GPIO_WRITE` / `GPIO_READ` 的 bit 對照表**：config 只從 component 名稱看得出 bit 0 = `LED_R (J11)`、2 = `LED_G (J11)`、5 = `E_LOCK (J15)`、12 = `FAN_1 (GPO3)`，請確認是否正確；J11 的黃燈與蜂鳴器、LS1 板載蜂鳴器、PWR_EN 各在哪個 bit |
| 29 | DB_LED PCA9685 的通道對照：規格書只寫 H0～H7 是 LED；config 的 PUMP_24V（CH8）、PUMP_A（CH15）、FAN_B（CH14）對應哪個接頭？FAN_B 的提示寫「FAN/PUMP_B (J20)」，但規格書 FANA / FANB 在 J21、PUMPA / PUMPB 在 J20 |
| 30 | `LIMIT_SW_GPB (J40~47)`（`MCP_READ_GPB`，讀 DB_LED 8 路限位開關的狀態）沒有期望值，目前讀得到就 PASS，只能證明 MCP23017 有回應、抓不到某一路輸入壞掉。產線是否要用治具給固定的開關狀態並比對期望值 |
| 31 | DB_P_M_S 的 `ADS1015_CH` 範圍 0～3300 mV 幾乎一定通過。規格書說閥門輸出經 9.1k / 2.4k 分壓（12V → 約 2.5V），建議改成「閥門 OFF 時約 2.5V、ON 時接近 0V」並與 `SOL_VALVE_x` 的開關連動判定，是否採用？採用的話要定義新的 `kind` 或欄位，PC 端要配合修改 |
| 32 | `MPRLS` 範圍 10～20 psi 是以「不加壓、量大氣壓（約 14.7 psi）」為前提嗎？SHT41、NPI 的範圍是否已是產線條件 |
| 33 | 未列入 config 的零件是否刻意不測：DB_LED 的 LED CH5～CH7（對位光、相機補光、預留）、PUMP_B、FAN_A、VALVE_4～7；DB_P_M_S 的 GPOUT0～3；主板的 ORIN 19V（`ORIN_V`、`ORIN_OK`）、TEC 四組（`TEC_READ`）、`GPIO_READ` 的輸入、I2C5 上的 EEPROM（CAT24C04）（`TEC_READ`、`GPIO_READ` 與 #26 一併回答） |
| 34 | 要不要用 `I2C_PING` 或 `I2C_SCAN` 先確認每顆晶片都有 ACK，再做功能測試（需要的話要定義對應的 `kind`；與 #26 一併回答） |

## 四、待確認：上機實測項目（自行確認）

- Windows 序列埠只確認過能列出 COM port、開啟失敗時會正確回報錯誤，還沒接過真實 COM port 收發；921600 bps 需確認 USB-UART 驅動支援。
- 主控台輸出已切到 UTF-8（config 的提示是中文），需在實際使用的終端機（cmd、PowerShell、Windows Terminal）確認中文顯示正常。
- 預設逾時 1000 ms 是否合適（見 #8）。

## 五、PC 端進度與待辦

- **已完成（僅於模擬主板驗證）**：封包編解碼與 CRC、config 載入與檢查、10 種 `kind` 的測項、人工確認提示、`run` / `selftest` / `send` / `ports` 指令、CSV 與 .xlsx 測試報告。g++ 與 MSVC 14.29.30133 編譯零警告，`selftest` 與 `--inject-fault` 結果正確。
- **尚未驗證**：真實主板與時序。第二節的暫定做法確認後要回頭修改，特別是 #1 LEN 的定義與 #2 欄位型別。
- **待辦**：Qt GUI（`src/gui`，`BT_BUILD_GUI=ON`，重用 `bt_core`）；依 #24 的答案補上序號、操作員等報告欄位。
- 序列埠只實作 Windows（Win32 API），其他平台只能跑 `selftest` 與 `--mock`。
