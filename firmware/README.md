# 板子端韌體

依 `docs/PROTOCOL.md` 回應 PC 的指令。協定處理寫成共用程式，各板子只實作自己的硬體層。

> **狀態**：DUE 第一輪（基本收發）已完成，只做過編譯與 PC 端模擬測試（協定解析），**尚未燒進真實板子測試**。STM32 版尚未開始。

## 結構

```
firmware/
├─ common/                  共用的協定處理（Arduino library 格式，函式庫名稱 bt_common）
│   ├─ library.properties
│   └─ src/
│       ├─ bt_cmd.h / .c    收一行指令、解析參數、分派、回覆 OK / ERR（標準 C，不碰硬體）
│       └─ bt_hw.h          各板子要實作的硬體函式（I2C、RS485、計時）
└─ due/bt_due/              Arduino DUE 的 sketch
    ├─ bt_due.ino           setup() / loop()：把 PC 送來的字元交給 bt_cmd
    ├─ bt_due_config.h      腳位、baud、速率上下限（接線不同時改這裡）
    └─ bt_hw_due.cpp        bt_hw.h 的 DUE 實作（Wire、Serial1）
```

之後的 STM32 版會共用 `common/`，只需要另外實作 `bt_hw.h`。

## 第一輪支援的指令

| 指令 | DUE 的支援情況 |
|---|---|
| `PING` | 回 `OK BT-DUE/0.1.0-basic` |
| `RESET` | I2C 回到 master、100 kHz、取消 slave；RS485 回到 115200 8N1、停止接收 |
| `I2C_SPEED` | 10 kHz～400 kHz，超出回 `ERR BAD_ARG` |
| `I2C_SLAVE_ARM`、`I2C_SLAVE_FETCH` | 回覆資料最多 32 bytes |
| `I2C_MASTER_WRITE` | 最多 32 bytes；資料為 `-` 時送只有位址的探測 |
| `I2C_MASTER_READ` | 最多 32 bytes，超出回 `ERR BAD_ARG` |
| `RS485_CONFIG` | 只接受 `8N1`，其他格式回 `ERR BAD_ARG` |
| `RS485_RX_ARM`、`RS485_SEND`、`RS485_RX_FETCH` | frame 最長 255 bytes |
| `I2C_MASTER_WRITE_READ`、`RS485_ECHO` | **尚未實作**，回 `ERR BAD_CMD` |

所以用這一版跑 `boardtest run` 時，下列測項**預期會 FAIL**，不代表接線或板子有問題：

- `i2c write-read`：指令尚未實作。
- `rs485 format`：只支援 8N1。加 `--rs485-formats 8N1` 可以只測 8N1。
- `rs485 echo`：指令尚未實作。

## 接線（DUE）

腳位定義在 `bt_due_config.h`。

| 用途 | DUE 腳位 | 接到 |
|---|---|---|
| PC 控制埠 | Programming port（USB） | PC |
| I2C SDA | 20（SDA） | 對方的 SDA |
| I2C SCL | 21（SCL） | 對方的 SCL |
| RS485 送出 | 18（TX1） | 收發器 DI |
| RS485 接收 | 19（RX1） | 收發器 RO |
| RS485 方向 | 2 | 收發器 DE 與 /RE（兩腳接在一起；HIGH = 送出） |
| 地線 | GND | 對方的 GND（I2C 與 RS485 都要共地） |

- DUE 是 3.3V，RS485 收發器要用 3.3V 的型號（例如 MAX3485、SP3485）。收發器之間 A 接 A、B 接 B，線的兩端各接一顆 120 Ω 終端電阻（短線測試可以先不接）。
- DUE 的 pin 20/21 板上已有 1.5 kΩ 上拉電阻。兩塊 DUE 互接時上拉會並聯成約 750 Ω，比 I2C 規範建議的小，短線測試通常沒問題，若波形異常要先懷疑這點。
- 開啟 programming port 會讓 DUE 自動 reset，PC 端用 `--reset-delay`（預設 2000 ms）等待開機。

## 建置與燒錄

板子選 **Arduino Due (Programming Port)**，需要先安裝 Arduino SAM Boards 核心（開發時使用 1.6.12）。

### Arduino IDE

`bt_common` 要讓 IDE 找得到。在 repo 根目錄用 PowerShell 建一個 junction 連到 `firmware/common`（不需要系統管理員權限，之後修改 repo 內的檔案 IDE 會直接看到）：

```powershell
New-Item -ItemType Junction -Path "$env:USERPROFILE\Documents\Arduino\libraries\bt_common" -Target (Resolve-Path .\firmware\common)
```

之後開啟 `firmware/due/bt_due/bt_due.ino`，選好板子與 COM port 後上傳即可。

### arduino-cli

Arduino IDE 內附的 arduino-cli 位於 `%LOCALAPPDATA%\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe`。在 repo 根目錄執行：

```powershell
& "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" compile --fqbn arduino:sam:arduino_due_x_dbg --library firmware/common --warnings all firmware/due/bt_due
```

加上 `--upload -p COMx` 就會在編譯後直接燒錄。

## 燒進板子後的第一步

```powershell
boardtest send --port COMx --reset-delay 2000 PING
```

應該回 `OK BT-DUE/0.1.0-basic`。接著依 `docs/OPEN_ITEMS.md` 第二節做基準驗證。

## DUE（SAM 核心 1.6.12）的已知限制

以下是讀 SAM 核心原始碼得到的結論，尚未在硬體上確認：

- **沒有 repeated start**：`Wire.endTransmission(false)` 的參數被忽略，一定會送 STOP。所以 `I2C_MASTER_WRITE_READ` 之後要改用 TWI 的 internal address 功能（最多 3 bytes）或直接操作暫存器。
- **零長度寫入**：`Wire.endTransmission()` 在沒有資料時仍會送出 1 個 byte，所以探測改用 TWI 硬體的 quick command 直接操作暫存器。
- **slave 回覆資料不夠時**：master 讀的長度超過 `I2C_SLAVE_ARM` 給的資料時，後面的 byte 會送 `'x'`（0x78）。
- **Wire 緩衝區 32 bytes**：單次 I2C 傳輸最多 32 bytes。
- **RS485 收發切換**：`Serial1.flush()` 會等到最後一個 bit 送完才返回，之後才把方向腳切回接收。送出期間收發器的接收端關閉，期間 RX 收到的雜訊會被丟掉。
- **RS485 frame 結束判定**：收不到資料超過 10 個字元時間（最少 2 ms）就視為一個 frame 結束。
