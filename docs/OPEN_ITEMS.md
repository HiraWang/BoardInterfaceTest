# 待確認事項（pending）

DUT 的規格與數量確認前，PC 端先把「不需要 DUT 規格」的測項全部做完（見最下方）。下列項目都先 pending，程式中已留好位置，確認後再回頭改。

## 一、硬體（尚未確認）

| # | 項目 | 影響 | 程式中對應位置 |
|---|------|------|----------------|
| 1 | DUT 板上實際有哪些介面、各有幾組（USB、I2C、RS485，以及有無 UART、SPI、CAN、GPIO、ADC 等） | 決定測試範圍；目前協定只假設每塊板各有 1 組 I2C 與 1 組 RS485，多組時要加通道編號 | `protocol.h`、`DeviceNode`、`TestRunner` |
| 2 | DUT 的 USB 是 device / host / OTG，以及 USB 類別（CDC、HID、MSC…） | 決定 USB 測試接法（PC 直連 DUT，或 Arduino 需要 USB host 能力） | `DeviceNode::usbSelfTest()`、`TestRunner::runUsb()`（目前回報 SKIP） |
| 3 | DUT 有無 ST-Link 虛擬 COM 或預留 debug UART，作為 PC 下指令的通道 | 決定 `--dut` 接哪個 COM port、baud 為何 | CLI 的 `--dut` / `--dut-baud` |
| 4 | RS485 實際協定（單純收發 or Modbus RTU）、DE/RE 控制方式、終端電阻 | 目前只假設「一方送 frame，另一方收 frame」 | `proto::rs485*`、`TestRunner::runRs485()` |
| 5 | I2C 位址、速率、DUT 的 I2C 規格限制 | 預設值為暫定，可用命令列參數覆寫 | `TestOptions`、`--i2c-*` |
| 6 | RS485 的 baud、資料格式、最大 frame 長度 | 同上 | `TestOptions`、`--rs485-*` |

## 二、測試環境的基準驗證（pending）

目的：先證明「測試環境本身沒問題」，之後 DUT 出現的失敗才能偏向歸因給 DUT。

- 用手邊兩塊 Arduino（DUE、UNO）互測：`boardtest run --arduino <DUE 的 COM> --dut <UNO 的 COM>`。通過就表示 PC 程式、協定、接線、上拉電阻都正常。
  - I2C：UNO 是 5V、DUE 是 3.3V，中間要加雙向 I2C level shifter。
  - RS485：UNO 只有一條硬體 UART，只能用 `SoftwareSerial`，基準測試大概只能做低 baud。
- 若有第二塊 DUT，用同一套測試做對照。
- 失敗時的歸因：
  - 兩個方向都失敗：共用問題（接線、共地、上拉、準位、終端電阻）。
  - 只有 DUT 當接收或 slave 時失敗：DUT 的接收路徑。
  - 只有 DUT 當送出或 master 時失敗：DUT 的發送路徑。
  - 只在特定速率或長度失敗：時序或緩衝區問題（硬體或韌體設定）。
- 測試只能指出「介面沒有正常運作」，分不出是 DUT 硬體、STM32 測試韌體或接線的問題；STM32 端韌體盡量直接用 ST 官方 HAL 範例的初始化方式。

## 三、尚未實作的測項（需要規格或特殊韌體能力，pending）

- I2C：資料 byte 中途被 slave NACK、clock stretching、bus 卡死後恢復、arbitration／multi-master、10-bit 位址、general call、1 MHz（Fast-mode Plus）。
- RS485：錯誤注入（framing / parity 錯誤、碰撞）、多節點匯流排、Modbus RTU 實際流程。
- USB、以及 DUT 上其他介面：等第一節的答案。
- 電氣層面（準位、上升時間、實際 SCL 頻率、終端電阻、長線纜）：需要示波器或邏輯分析儀，無法用軟體測。
- 長時間穩定性（soak）測試與錯誤統計：目前只能用 `--iterations` 加大次數。

## 四、已實作的測項（不需要 DUT 規格）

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

## 五、PC 端其他待辦

- Arduino 開 COM port 會觸發自動 reset，目前預設等待 2000 ms（`--reset-delay`），實際值待韌體開機時間確認。
- GUI：之後在 `src/gui` 以 Qt 實作，直接重用 `bt_core`（`BT_BUILD_GUI=ON`）。
- 目前序列埠只實作 Windows（Win32 API），其他平台僅能跑 `selftest` / `--mock`。
- Windows 上的序列埠、MSVC 編譯尚未驗證，第一次編譯或接上真實 COM port 時若有問題要回報。

## 六、韌體（尚未開始）

- Arduino（UNO / DUE）測試韌體：尚未實作，需依 `docs/PROTOCOL.md` 實作指令處理。這是第二節「基準驗證」的前提，且不需要 DUT 規格，可先進行。
- STM32（DUT）測試韌體：尚未實作，需等第一節的硬體規格確認。初始化方式盡量沿用 ST 官方 HAL 範例。
  - PC 端與協定的 I2C 位址一律為 7-bit；STM32 HAL 的位址參數慣例是左移 1 bit（實際以所用 HAL 版本為準，尚未查證）。

### 實作順序（硬體細節確認後）

1. 先只實作基本測項，以及對應的 Arduino 與 DUT 韌體；基本測項清單先列出並確認後再動手。
2. 打通整套流程：確認 PC ↔ Arduino ↔ DUT 實際連線可正常執行。
3. 整套流程確定能用之後，再逐項增加測項。
