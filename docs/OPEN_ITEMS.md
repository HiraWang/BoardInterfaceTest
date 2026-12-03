# 待確認事項與進度

DUT 的規格與數量確認前，PC 端先把「不需要 DUT 規格」的測項全部做完（見第五節）。下列待確認項目都先 pending，程式中已留好位置，確認後再回頭改。

| 節 | 內容 | 怎麼解決 |
|---|---|---|
| 一 | 已確認事項 | — |
| 二 | 待確認：硬體資訊與測試資源 | 向工程師確認，或查原 firmware |
| 三 | 待確認：上機實測項目 | 燒進板子、接上真實 COM port 後自行確認 |
| 四 | 測試環境的基準驗證 | 有硬體後執行 |
| 五 | 測項（已實作／尚未實作） | — |
| 六 | 韌體進度與實作順序 | — |
| 七 | PC 端進度與待辦 | — |

## 一、已確認事項

- **測試目的**（2026-12-01 確認）：只確認 DUT 上的介面硬體能正常使用，不驗收原產品的功能或行為。因此 DUT 一律燒錄測試專用 firmware，原 firmware 只當作查詢硬體資訊的參考。
- **Arduino 板型**（2026-12-01 確認）：以 Arduino DUE 為優先，UNO 暫不考慮。DUE 與 STM32 同為 3.3V，可直接互接，不需要 level shifter。
- **基準驗證方式**（2026-12-01 確認）：優先用兩塊 DUE 互測；無法準備第二塊 DUE 時，跳過基準驗證，直接以 DUE 測 DUT。不考慮用單塊 DUE 自己對接（見第四節）。

## 二、待確認：硬體資訊與測試資源（需向工程師確認）

A～D 類的「原 firmware 可得知」欄：拿到原 firmware 的**原始碼或 CubeMX 專案（`.ioc`）**後，能不能查到這項資訊。

- ✅：可以查到
- △：只能查到一部分，其餘要看線路圖或實物
- ✗：查不到，要看線路圖、實物，或接上 ST-Link 讀取

只拿到燒錄檔（`.bin` / `.hex`）的話，下列資訊幾乎都查不到。

### A. 介面與接線

| # | 項目 | 影響 | 程式中對應位置 | 原 firmware 可得知 |
|---|------|------|----------------|--------------------|
| 1 | DUT 板上實際有哪些介面、各有幾組（USB、I2C、RS485，以及有無 UART、SPI、CAN、GPIO、ADC 等） | 決定測試範圍；目前協定只假設每塊板各有 1 組 I2C 與 1 組 RS485，多組時要加通道編號 | `protocol.h`、`DeviceNode`、`TestRunner` | △ 只看得到有初始化的周邊；板上實際接出哪些介面要看線路圖 |
| 2 | DUT 的 I2C、RS485 從哪個連接器或排針拉出來，腳位如何排列 | 決定測試線怎麼接；#1 只問有哪些介面，#11 是晶片腳位，都不等於板上的接點 | 接線（不影響 PC 端程式） | ✗ 看板子或線路圖 |
| 3 | DUT 的 USB 是 device / host / OTG，以及 USB 類別（CDC、HID、MSC…） | 決定 USB 測試接法（PC 直連 DUT，或 Arduino 需要 USB host 能力） | `DeviceNode::UsbSelfTest()`、`TestRunner::RunUsb()`（目前回報 SKIP） | ✅ USB middleware 的設定 |
| 4 | DUT 有無 ST-Link 虛擬 COM 或預留 debug UART，作為 PC 下指令的通道 | 決定 `--dut` 接哪個 COM port、baud 為何 | CLI 的 `--dut` / `--dut-baud` | △ 可看出 debug 輸出用哪個 UART 與 baud；有沒有 ST-Link 虛擬 COM 要看板子 |
| 5 | RS485 實際協定（單純收發 or Modbus RTU）、DE/RE 控制方式、終端電阻 | 目前只假設「一方送 frame，另一方收 frame」 | `proto::Rs485*`、`TestRunner::RunRs485()` | △ 協定與 DE/RE 控制方式可查到；終端電阻要看線路圖 |
| 6 | DUT 板上有沒有 RS485 收發器晶片、收發器供電是 3.3V 還是 5V、A/B 從哪裡拉出來 | 只拉出 UART 的 TX/RX、沒有收發器時，DUT 端也要外接收發器；收發器為 5V 時，要確認與 DUE 端 3.3V 收發器能否互通（RS485 差動訊號通常可以，依規格為準） | 接線（不影響 PC 端程式） | △ 可從 DE/RE 控制看出有沒有收發器；型號、供電與接點要看線路圖或實物 |

### B. 測試參數

| # | 項目 | 影響 | 程式中對應位置 | 原 firmware 可得知 |
|---|------|------|----------------|--------------------|
| 7 | I2C 位址、速率、DUT 的 I2C 規格限制；DUT 的 I2C bus 上是否另有其他晶片（EEPROM、感測器等）及其位址 | 預設值為暫定，可用命令列參數覆寫。`--i2c-addr-absent`（預設 0x6B）與 `--i2c-sweep-addrs` 不可與 bus 上的其他晶片撞號，否則 `nack`、`probe` 會誤判，`addr-sweep` 會寫到真實晶片 | `TestOptions`、`--i2c-*` | ✅ 可查到原產品用的位址與速率（不代表硬體上限）；△ 板上其他 I2C 晶片的位址可從原 firmware 查到一部分，實際接了哪些要看線路圖 |
| 8 | RS485 的 baud、資料格式、最大 frame 長度 | 同上。低 baud 傳長 frame 時，傳送時間加上 idle 判定可能超過 `--timeout`（預設 500 ms；例如 9600 baud、8N1 傳 255 bytes 約需 266 ms），需依實測調整 | `TestOptions`、`--rs485-*`、`--timeout` | ✅ 可查到原產品用的設定（不代表硬體上限） |

### C. 撰寫 STM32 測試 firmware 所需

| # | 項目 | 影響 | 程式中對應位置 | 原 firmware 可得知 |
|---|------|------|----------------|--------------------|
| 9 | STM32 確切型號 | 決定 HAL 套件與 CubeMX 設定 | STM32 測試 firmware | ✅（也可直接看晶片標示，或用 ST-Link 讀取） |
| 10 | 外部石英震盪器頻率與 clock 設定 | 設錯會讓 UART baud、I2C 速率全部偏掉 | 同上 | ✅ `SystemClock_Config()`、`HSE_VALUE`；實際石英頻率以線路圖或元件標示為準 |
| 11 | I2C、USART、USB 各用哪一組周邊、接在哪些腳位 | 測試 firmware 的初始化 | 同上 | ✅ `.ioc` 或各 `HAL_xxx_MspInit()` |
| 12 | RS485 的 DE/RE 接在哪個腳位，有沒有用 USART 的硬體 DE | 收發切換的實作方式（與 #5 相關） | 同上 | ✅ |
| 13 | 其他腳位接了什麼（繼電器、馬達、電源開關等） | 避免測試 firmware 設錯腳位而驅動到不該動的元件；沒用到的腳位一律設為 analog 或 input | 同上 | △ 可看出腳位設定與命名；實際接到哪個元件要看線路圖 |
| 14 | 能不能取得原 firmware 的原始碼或 CubeMX 專案（`.ioc`） | 決定本表（C 類）各項能不能直接查到；拿得到的話可直接沿用它的 clock 與腳位設定 | 同上 | —（查詢其他項目的前提） |

### D. 燒錄與備份

| # | 項目 | 影響 | 程式中對應位置 | 原 firmware 可得知 |
|---|------|------|----------------|--------------------|
| 15 | 燒錄方式：有沒有 SWD 接點（SWDIO、SWCLK、GND、NRST），或要用 BOOT0 進入 STM32 內建 bootloader（UART／USB DFU） | 決定燒錄工具與接線 | 燒錄流程（不影響 PC 端程式） | ✗ 看板子或線路圖 |
| 16 | 晶片讀取保護（RDP）等級 | Level 0：可以備份原 firmware；Level 1：讀不出來，解除保護時會清空整個 Flash；Level 2：永久鎖住，無法再燒錄 | 同上 | ✗ 用 STM32CubeProgrammer 讀 option bytes |
| 17 | 有沒有自訂 bootloader | 整片清除 Flash 時會一起被刪掉 | 同上 | ✅ linker script 的 Flash 起始位址不是 `0x08000000`，或另有 bootloader 專案 |

燒錄測試 firmware 前，建議先用 ST-Link 加 STM32CubeProgrammer 備份整個 Flash 與 option bytes，並先在其中一塊 DUT 上進行。

### E. 測試資源（手邊有沒有）

| # | 項目 | 必要程度 | 影響 |
|---|------|----------|------|
| 18 | 有沒有 ST-Link（燒錄器／除錯器） | 必要 | 燒錄測試 firmware、燒錄前備份原 firmware 與讀 RDP（#16）、開發 STM32 測試 firmware 時除錯。沒有時只能用內建 bootloader 燒錄（需能拉 BOOT0，見 #15），且無法除錯。DUT 也要有 SWD 接點（#15）才接得上 |
| 19 | DUE 端用的 3.3V RS485 收發器模組（例如 MAX3485、SP3485）與 120 Ω 終端電阻 | 必要（RS485 測項才需要） | DUE 本身沒有 RS485 收發器，沒有就無法測 RS485。接線見 `firmware/README.md` |
| 20 | USB 轉 UART 線 | 視 PC 對 DUT 的控制線而定（#4） | DUT 沒有 ST-Link 虛擬 COM、也不用 DUT 自己的 USB（CDC）當控制線時才是必要；若用 DUT 的 USB 當控制線，建議仍準備作為備用控制線，USB 測項失敗時還能測 I2C 與 RS485 |
| 21 | 能否再準備一塊 DUE | 選用 | 有兩塊才能做第四節的基準驗證。無法準備時就跳過基準驗證，直接以 DUE 測 DUT；代價是失敗時較難判斷是測試環境還是 DUT 的問題 |
| 22 | 可以燒錄測試 firmware 的 DUT 有幾塊 | 必要 | 燒錄前建議先在其中一塊上進行；只有一塊時，燒錄或解除讀取保護（#16）出問題就沒有備品。有第二塊才能做第四節的 DUT 對照 |

## 三、待確認：上機實測項目（自行確認）

這些不需要問工程師，燒進板子或接上真實 COM port 後自行確認。

### PC 端與控制埠

- Windows 序列埠只確認過能列出 COM port、開啟失敗時會正確回報錯誤；尚未接真實的 COM port 收發，第一次接上時若有問題要回報。
- VS Code + `CMakePresets.json` 的建置流程尚未實際跑過，第一次用時若有問題要回報。
- Arduino 開 COM port 會觸發自動 reset，目前預設等待 2000 ms（`--reset-delay`），實際值待韌體開機時間確認。
- DUT 的控制埠若使用 ST-Link 虛擬 COM，開埠時 DTR 是否會影響 DUT 尚未確認；有影響時改用 `--no-dtr`。

### Arduino DUE 韌體

- SAM 核心的 `Wire.endTransmission(false)` 不會做 repeated start（讀原始碼確認，參數被忽略）。第二輪的 `I2C_MASTER_WRITE_READ` 要改用 TWI internal address 或直接操作暫存器。
- 零長度寫入（`probe` 測項）改用 TWI 的 quick command 直接操作暫存器，因為 `Wire.endTransmission()` 沒有資料時仍會送 1 byte。
- DUE 當 I2C slave 時的行為（`onReceive`／`onRequest`），以及收到零長度寫入時是否會呼叫 `onReceive`。
- RS485 收發切換時序與 frame 結束判定（idle 10 個字元時間，最少 2 ms）。
- DUE（SAM 核心）序列接收緩衝為 128 bytes（`SERIAL_BUFFER_SIZE`，已查證），韌體在主迴圈與等待 FETCH 時持續讀出，255 bytes 的 frame 不會因緩衝不足而掉資料（尚未實測）。
- DUE 的 SDA/SCL（pin 20/21）板上已有上拉電阻（SDA1/SCL1 沒有），兩塊互接等於上拉並聯；接 DUT 時若 DUT 端也有上拉，情況相同。實際接線時要確認合併後的阻值不會過低（依 DUE 官方資料，尚未在實物上確認）。

### STM32 韌體

- PC 端與協定的 I2C 位址一律為 7-bit；STM32 HAL 的位址參數慣例是左移 1 bit（實際以所用 HAL 版本為準，尚未查證）。

## 四、測試環境的基準驗證（pending）

目的：先證明「測試環境本身沒問題」，之後 DUT 出現的失敗才能偏向歸因給 DUT。

- 優先用兩塊 DUE 互測，兩塊燒同一份 Arduino 測試韌體：`boardtest run --arduino <DUE1 的 COM> --dut <DUE2 的 COM>`。通過就表示 PC 程式、協定、接線、上拉電阻都正常；之後把其中一塊換成 DUT，就是正式測試的接法。
  - 能否再準備一塊 DUE 尚待確認（#21）。
  - 兩塊 DUE 都是 3.3V，可直接互接；RS485 使用硬體 UART，`format` 測項（8E1、8O1、8N2）可完整執行。
  - 互接時的 I2C 上拉並聯問題見第三節。
  - 不採用：單塊 DUE 用兩組 I2C（Wire／Wire1）與 UART 自己對接。PC 端架構是兩塊板子各一個 COM，為此改架構不划算。
- 若有第二塊 DUT（#22），用同一套測試做對照。
- 失敗時的歸因：
  - 兩個方向都失敗：共用問題（接線、共地、上拉、準位、終端電阻）。
  - 只有 DUT 當接收或 slave 時失敗：DUT 的接收路徑。
  - 只有 DUT 當送出或 master 時失敗：DUT 的發送路徑。
  - 只在特定速率或長度失敗：時序或緩衝區問題（硬體或韌體設定）。
- 測試只能指出「介面沒有正常運作」，分不出是 DUT 硬體、STM32 測試韌體或接線的問題；STM32 端韌體盡量直接用 ST 官方 HAL 範例的初始化方式。

## 五、測項

### 已實作（不需要 DUT 規格）

位址、速率、長度、格式等全部有預設值，可用命令列參數覆寫（`boardtest help`）。每項都測「Arduino 當 master」與「DUT 當 master」兩個方向。

I2C（每個速率各跑一次）：

| 測項 | 內容 |
|---|---|
| write | master 寫入隨機資料，slave 收到後比對 |
| read | master 讀取，比對 slave 準備的資料 |
| write-read | 寫入後 repeated start 再讀取（暫存器讀取模式） |
| length | 依長度清單逐一測（預設 1、2、7、8、9、15、16、17、31、32） |
| pattern | 固定圖樣：全 00、全 FF、0x55、0xAA、遞增、逐位元移動 1、逐位元移動 0 |

I2C（每個方向只跑一次）：

| 測項 | 內容 |
|---|---|
| nack | 對不存在的位址寫入，必須得到 NACK |
| probe | 零長度寫入：存在的位址 ACK、不存在的位址 NACK（I2C scan 的行為） |
| addr-sweep | 依位址清單逐一當 slave 位址測寫入 |
| burst | slave 只 arm 一次，連續大量寫入（預設 100 次） |

RS485：

| 測項 | 內容 |
|---|---|
| send | 每個 baud 各送隨機 frame |
| length | 依長度清單逐一測（預設 1、8、32、64、128、255） |
| pattern | 同 I2C 的固定圖樣 |
| format | 資料位元、同位、停止位元組合（預設 8N1、8E1、8O1、8N2） |
| echo | 對端收到後立刻反相回送，測收發切換 |
| baud-mismatch | 負向對照：兩端 baud 不同時資料不應完整到達；若到達，代表測試抓不到錯誤 |

USB：未定義，報告顯示 SKIP。

### 尚未實作（需要規格或特殊韌體能力，pending）

- I2C：資料 byte 中途被 slave NACK、clock stretching、bus 卡死後恢復、arbitration／multi-master、10-bit 位址、general call、1 MHz（Fast-mode Plus）。
- RS485：錯誤注入（framing / parity 錯誤、碰撞）、多節點匯流排、Modbus RTU 實際流程。
- USB、以及 DUT 上其他介面：等第二節 A 類（#1、#3）的答案。
- 電氣層面（準位、上升時間、實際 SCL 頻率、終端電阻、長線纜）：需要示波器或邏輯分析儀，無法用軟體測。
- 長時間穩定性（soak）測試與錯誤統計：目前只能用 `--iterations` 加大次數。

## 六、韌體

說明與接線見 `firmware/README.md`。

- 共用協定處理 `firmware/common`（`bt_cmd.c`）：第一輪完成，只用 PC 端的假硬體層測過指令解析與回覆格式。
- Arduino DUE 測試韌體 `firmware/due/bt_due`（UNO 暫不考慮）：**第一輪（基本收發）完成，只做過編譯，尚未燒進板子測試**。
  - 第一輪範圍（2026-12-03 確認）：`PING`、`RESET`、`I2C_SPEED`、`I2C_SLAVE_ARM`／`FETCH`、`I2C_MASTER_WRITE`／`READ`、`RS485_CONFIG`（只接受 8N1）、`RS485_RX_ARM`／`SEND`／`RX_FETCH`。
  - 延後到第二輪：`I2C_MASTER_WRITE_READ`、`RS485_ECHO`、8N1 以外的 RS485 格式。因此第一輪跑 `boardtest run` 時，`i2c write-read`、`rs485 format`、`rs485 echo` 預期會 FAIL。
  - 待實機確認的項目見第三節。
  - 控制埠 baud 要與 PC 端 `--arduino-baud`（預設 115200）一致。
  - 控制埠：韌體目前使用 **Programming port**（`Serial`），開埠時會 reset，需要 `--reset-delay`。若改用 **Native USB port**，一般開埠不會 reset（可用 `--reset-delay 0`），但要把 `bt_due.ino` 的 `Serial` 改成 `SerialUSB`。
  - `Wire` 緩衝區上限 32 bytes，I2C 長度不可超過（`--i2c-lengths`、`--max-len` 預設已是 32），超過時韌體回 `ERR BAD_ARG`。
- STM32（DUT）測試韌體：尚未實作，需等第二節的硬體資訊確認（特別是 C 類 #9～#14）。初始化方式盡量沿用原 firmware 的 CubeMX 設定（若拿得到）或 ST 官方 HAL 範例。待查證的 I2C 位址轉換見第三節。

### 實作順序（硬體細節確認後）

1. 先只實作基本測項，以及對應的 Arduino 與 DUT 韌體；基本測項清單先列出並確認後再動手。
2. 打通整套流程：確認 PC ↔ Arduino ↔ DUT 實際連線可正常執行。
3. 整套流程確定能用之後，再逐項增加測項。

## 七、PC 端進度與待辦

- MSVC 14.29.30133 編譯已驗證（零警告，`selftest` 與 `--inject-fault` 結果正確）；VS Code 建置流程與真實 COM port 收發尚未驗證，見第三節。
- 目前序列埠只實作 Windows（Win32 API），其他平台僅能跑 `selftest` / `--mock`。
- GUI：之後在 `src/gui` 以 Qt 實作，直接重用 `bt_core`（`BT_BUILD_GUI=ON`）。
