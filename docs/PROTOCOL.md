# PC <-> Board 指令協定（暫定）

PC 對 Arduino 與 DUT 各用一條序列埠，使用同一套文字協定。

- 一行一個指令，以 `\n` 結尾（`\r\n` 也可）；每個指令回覆一行。
- 數字：十進位或 `0x` 開頭十六進位。
- 資料（payload）：十六進位字串，不加空白，例如 `DEADBEEF`；空資料以 `-` 表示。
- 回覆：`OK` 或 `OK <payload>`；失敗為 `ERR <CODE> [說明]`。
- `CODE`：`NACK`、`TIMEOUT`、`BAD_CMD`（不認得的指令）、`BAD_ARG`（參數缺少或超出範圍）等，PC 端只特別處理 `NACK`、`TIMEOUT`，其他代碼一律視為板子錯誤。
  - `NO_PEER` 只有模擬板（MockDevice）會回，代表匯流排另一端沒有板子，韌體不需要實作。
  - `BUSY` 是保留給韌體使用的代碼，PC 端目前沒有用到。
  - `HW_ERROR`：韌體遇到 NACK、逾時以外的硬體錯誤（例如 I2C 匯流排錯誤、只讀到部分資料、RS485 frame 超過 255 bytes）。
  - 指令合乎協定、但超出該板子的硬體能力時回 `BAD_ARG`（例如 DUE 的 I2C 單次最多 32 bytes、速率最高 400 kHz）。
- PC 端的指令名稱與錯誤代碼統一定義在 `src/core/protocol.h`（`proto::cmd`、`proto::errcode`），韌體的拼寫以那裡為準。
- 韌體應在收到 `RESET` 後回到乾淨狀態，並且每個指令都要有回覆（含錯誤），否則 PC 端會逾時。
- 指令行最長可達約 520 字元（255 bytes 的資料以 hex 表示），韌體的接收緩衝要足夠，或收到字元就立刻處理。

| 指令 | 回覆 | 說明 |
|------|------|------|
| `PING` | `OK <韌體識別字串>` | 確認連線 |
| `RESET` | `OK` | 清除所有 slave 設定、接收緩衝，RS485 回到 115200 8N1、關閉 echo |
| `I2C_SPEED <hz>` | `OK` | 設定 I2C 速率 |
| `I2C_SLAVE_ARM <addr> [hex]` | `OK` | 以 7-bit 位址進入 slave 模式；`hex` 為 master 讀取時要回的資料 |
| `I2C_SLAVE_FETCH <timeout_ms>` | `OK <hex>` / `ERR TIMEOUT` | 取得 master 寫進來的資料（取出後清除）；master 寫入 0 byte 時回 `OK -` |
| `I2C_MASTER_WRITE <addr> <hex>` | `OK` / `ERR NACK` | 以 master 身分寫入；資料為 `-` 時是只送位址的探測（零長度寫入） |
| `I2C_MASTER_READ <addr> <len>` | `OK <hex>` / `ERR NACK` | 以 master 身分讀取 `len` bytes；`len` 範圍 1～255，超出回 `ERR BAD_ARG` |
| `I2C_MASTER_WRITE_READ <addr> <hex> <len>` | `OK <hex>` / `ERR NACK` | 寫入後接 repeated start（中間不送 STOP），再讀 `len` bytes；`len` 範圍 1～255，超出回 `ERR BAD_ARG` |
| `RS485_CONFIG <baud> [fmt]` | `OK` | 設定 baud 與格式，`fmt` = 資料位元（5 到 9）、同位（N/E/O）、停止位元（1/2），預設 `8N1` |
| `RS485_RX_ARM` | `OK` | 開始接收，清空接收緩衝 |
| `RS485_SEND <hex>` | `OK` | 傳送一個 frame（韌體負責 DE/RE 切換） |
| `RS485_RX_FETCH <timeout_ms>` | `OK <hex>` / `ERR TIMEOUT` | 取得收到的 frame |
| `RS485_ECHO <0\|1>` | `OK` | 設為 1 時，板子收到 frame 後立刻把每個 byte 反相（bitwise NOT）再送回去；用來測收發切換時間。此模式下收到的 frame 不放進 `RS485_RX_FETCH` |
| USB | 未定義 | 待 DUT USB 角色確認 |

## 韌體需要注意的行為

- **RS485 半雙工**：送出時不可把自己送出的資料當成收到的資料（接收端在送出期間要關閉或忽略）。
- **frame 邊界**：RS485 沒有標頭，約定以「資料中斷一段時間（idle）」判定一個 frame 結束，idle 時間由韌體依 baud 決定。
- **`RS485_CONFIG` 兩端必須相同**：兩端設定不同時，接收端應收不到完整資料（測試用這點確認測試能抓到錯誤）。
- **`I2C_MASTER_WRITE_READ`**：寫與讀之間必須是 repeated start，不是 STOP 後再 START。

## 測試流程範例（Arduino master 寫入 DUT slave）

```
dut     > RESET                         OK
arduino > RESET                         OK
dut     > I2C_SLAVE_ARM 0x42            OK
arduino > I2C_MASTER_WRITE 0x42 DEADBEEF   OK
dut     > I2C_SLAVE_FETCH 500           OK DEADBEEF     <- PC 比對與送出內容一致
```
