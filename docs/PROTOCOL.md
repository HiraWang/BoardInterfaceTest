# PC <-> Board 指令協定（暫定）

PC 對 Arduino 與 DUT 各用一條序列埠，使用同一套文字協定。

- 一行一個指令，以 `\n` 結尾（`\r\n` 也可）；每個指令回覆一行。
- 數字：十進位或 `0x` 開頭十六進位。
- 資料（payload）：十六進位字串，不加空白，例如 `DEADBEEF`；空資料以 `-` 表示。
- 回覆：`OK` 或 `OK <payload>`；失敗為 `ERR <CODE> [說明]`。
- `CODE`：`NACK`、`TIMEOUT`、`BAD_CMD`、`BAD_ARG`、`BUSY`、`NO_PEER` 等，PC 端只特別處理 `NACK`、`TIMEOUT`。
- 韌體應在收到 `RESET` 後回到乾淨狀態，並且每個指令都要有回覆（含錯誤），否則 PC 端會逾時。

| 指令 | 回覆 | 說明 |
|------|------|------|
| `PING` | `OK <韌體識別字串>` | 確認連線 |
| `RESET` | `OK` | 清除所有 slave 設定與接收緩衝 |
| `I2C_SPEED <hz>` | `OK` | 設定 I2C 速率 |
| `I2C_SLAVE_ARM <addr> [hex]` | `OK` | 以 7-bit 位址進入 slave 模式；`hex` 為 master 讀取時要回的資料 |
| `I2C_SLAVE_FETCH <timeout_ms>` | `OK <hex>` / `ERR TIMEOUT` | 取得 master 寫進來的資料（取出後清除） |
| `I2C_MASTER_WRITE <addr> <hex>` | `OK` / `ERR NACK` | 以 master 身分寫入 |
| `I2C_MASTER_READ <addr> <len>` | `OK <hex>` / `ERR NACK` | 以 master 身分讀取 `len` bytes |
| `RS485_CONFIG <baud>` | `OK` | 設定 RS485 baud rate |
| `RS485_RX_ARM` | `OK` | 開始接收，清空接收緩衝 |
| `RS485_SEND <hex>` | `OK` | 傳送一個 frame（韌體負責 DE/RE 切換） |
| `RS485_RX_FETCH <timeout_ms>` | `OK <hex>` / `ERR TIMEOUT` | 取得收到的 frame |
| USB | 未定義 | 待 DUT USB 角色確認 |

## 測試流程範例（Arduino master 寫入 DUT slave）

```
dut     > RESET                         OK
arduino > RESET                         OK
dut     > I2C_SLAVE_ARM 0x42            OK
arduino > I2C_MASTER_WRITE 0x42 DEADBEEF   OK
dut     > I2C_SLAVE_FETCH 500           OK DEADBEEF     <- PC 比對與送出內容一致
```
