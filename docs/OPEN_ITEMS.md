# 待確認事項

細節確認後再回頭改程式，下列項目在程式中都已留好位置。

## 硬體（尚未確認）

| # | 項目 | 影響 | 程式中對應位置 |
|---|------|------|----------------|
| 1 | DUT 的 USB 是 device / host / OTG | 決定 USB 測試接法（PC 直連 DUT，或 Arduino 需要 USB host 能力） | `DeviceNode::usbSelfTest()`、`TestRunner::runUsb()`（目前回報 SKIP） |
| 2 | DUT 有無 ST-Link 虛擬 COM 或預留 debug UART，作為 PC 下指令的通道 | 決定 `--dut` 接哪個 COM port、baud 為何 | CLI 的 `--dut` / `--dut-baud` |
| 3 | Arduino 型號（是否 3.3V、是否有多組 UART / 足夠的 I2C） | 電壓準位、韌體可用的 Serial 與 Wire 數量 | 韌體端，PC 端不受影響 |
| 4 | RS485 實際協定（單純收發 or Modbus RTU）、DE/RE 控制方式、終端電阻 | 目前只假設「一方送 frame，另一方收 frame」 | `proto::rs485*`、`TestRunner::runRs485()` |
| 5 | I2C 位址與要測的速率 | 目前暫定 Arduino=0x30、DUT=0x42、不存在位址=0x6B；100k / 400k | `TestOptions` |

## 協定與測試項目（暫定，可改）

- 文字指令協定全部在 `src/core/protocol.h`，說明見 `docs/PROTOCOL.md`，韌體端照同一份實作即可。
- 尚未涵蓋的 I2C 項目：clock stretching（slave 故意延遲）、repeated start、bus 卡死後的恢復。
- 尚未涵蓋的 RS485 項目：長 frame、連續多 frame、收發切換時間（turnaround）、錯誤 baud 時的行為。
- 尚未決定的行為：測試中途失敗時是否中止，目前是繼續跑完並在最後統計。

## PC 端待辦

- Arduino 開 COM port 會觸發自動 reset，目前預設等待 2000 ms（`--reset-delay`），實際值待韌體開機時間確認。
- GUI：之後在 `src/gui` 以 Qt 實作，直接重用 `bt_core`（`BT_BUILD_GUI=ON`）。
- 目前序列埠只實作 Windows（Win32 API），其他平台僅能跑 `selftest` / `--mock`。
