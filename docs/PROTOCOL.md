# IQC PCB 零件測試通訊協定（V1.0）

整理自合作工程師提供的《IQC_PCB零件測試通訊協定_V1.0_1218》，適用 MB_MCU_V2.2、DB_LED_DRIVER_V3.0、DB_MCU_P_M_S_V3.0 的產線品質測試。原文件沒寫清楚的地方已由合作工程師回覆，問題與回覆見 `OPEN_ITEMS.md` 第二、四節。

PC 端的指令代碼、狀態碼與回覆長度統一定義在 `src/core/protocol.h`，封包編解碼在 `src/core/frame.cpp`。

## 1. 實體層與位址

- 介面：主板 UART1，經 RS-485（J32）或 USB-UART（J34，FT232RL）連到 PC。
- 921600 bps，8N1，無流量控制。
- 多 byte 欄位一律 **Big-Endian**；只有 CRC16 是 Little-Endian（低位元組先送）。
- 主板 slave 位址：`ADDR = (1 + (MOD_ID % 7) * 31 + (MCU_ID % 31)) & 0xFF`
  - 範例：config 的 `mod_id = 0x03`、`mcu_id = 0x10` → `1 + 3*31 + 16 = 110 = 0x6E`。
- FUNC 固定為 `0x44`（FUNC_FLOW_APP）。

## 2. 封包格式

請求（PC → MCU）：

```
[ADDR][0x44][LEN][SCMD][SEQ_H][SEQ_L][PAYLOAD...][CRC16_L][CRC16_H]
```

回應（MCU → PC）：

```
[ADDR][0x44][LEN][SCMD][SEQ_H][SEQ_L][STATUS][RESP_PAYLOAD...][CRC16_L][CRC16_H]
```

- **LEN**（已確認，`OPEN_ITEMS.md` #35）：LEN 與 CRC 之間的 byte 數，也就是 `SCMD` 起算到最後一個 payload byte。請求為 `3 + PAYLOAD 長度`，回應為 `4 + RESP_PAYLOAD 長度`。
- **CRC16**：標準 Modbus RTU CRC16（多項式 0xA001、初值 0xFFFF）。計算範圍為 `ADDR` 起到 CRC 前一個 byte。
- **SEQ**（計算方式由 PC 端自訂）：PC 每送一筆請求就加 1（16-bit，從 0 開始，溢位後回到 0）；回應必須帶回同一個 SEQ 與 SCMD，否則 PC 端略過該封包，繼續等待到逾時。
- **STATUS**：`0x00` = STATUS_OK、`0x02` = STATUS_ERR_HW。其他值 PC 端一律視為錯誤並印出數值。`MPRLS_READ` 的 STATUS 與 `NPI_READ` 的 BRIDGE_ST 使用相同的狀態碼（`OPEN_ITEMS.md` #37）。STATUS 不是 OK 時，PC 端不解析 RESP_PAYLOAD，有內容的話原樣印出。

範例（`boardtest send --mock 0x10` 的實際輸出，LEN 依上述算法）：

```
TX 6E 44 03 10 00 00 F9 1B
RX 6E 44 0F 10 00 00 00 5D CA 2E F4 13 92 0C E4 4A 38 01 04 0F
```

## 3. 欄位型別

`(B)`、`(H)` 等記號與 `Big-Endian (>)` 都是 Python `struct` 的記法（合作工程師已確認，`OPEN_ITEMS.md` #2）。例如 GPIO_WRITE 的 `MASK(H) VAL(H)` 共 4B、POWER_STATUS 的 5 個 `(H)` 加 1 個 `(B)` 共 11B。

| 記號 | 型別 | 大小 |
|---|---|---|
| `B` | uint8 | 1 |
| `H` | uint16 | 2 |
| `h` | int16 | 2 |
| `i` | int32 | 4 |

## 4. 指令一覽

| SCMD | 名稱 | Request PAYLOAD | Response RESP_PAYLOAD | STM32 動作 | PC 端使用者（config `kind`） |
|---|---|---|---|---|---|
| `0x10` | POWER_STATUS | 無（0B） | `V24(H) V12(H) V5(H) V3V3(H) ORIN_V(H) ORIN_OK(B)`（11B，電壓單位 mV） | 主板 5 路電源 ADC 量測 | `ADC_PWR` |
| `0x11` | I2C_TRANSFER | `BUS IS_W ADDR7 REG_H REG_L ADDR_SZ LEN WDATA...` | 讀取時 `RDATA...`；寫入時空 | 通用 I2C 讀寫 | 未使用 |
| `0x13` | TEC_READ | `CH(0..3)`（1B） | `EN(B) DUTY(B) TEMP_C10(h) CURR_MA(H) R_MOHM(H) FAN(B)`（9B） | 主板 TEC 溫度、電流、內阻 | 未使用 |
| `0x14` | GPIO_WRITE | `MASK(H) VAL(H)`（4B） | 無（0B） | 主板 LED、Buzzer、E-Lock、Fan、PWR_EN | `MANUAL_GPIO` |
| `0x15` | GPIO_READ | 無（0B） | `INPUT_BITS(H)`（2B） | 主板 ID、Lock_Stat、Orin_Stat、Cam_PWR | 未使用 |
| `0x17` | I2C_SCAN | `BUS(1,2,5)`（1B） | `CNT(B) ADDR0...` | 掃描整條 bus | 未使用 |
| `0x18` | I2C_PING | `BUS MUX_ADDR MUX_CH ADDR7`（4B） | `ACK_OK(1/0)`（1B） | 單一晶片 ACK 良品檢測 | I2C 板卡的每個 device（不需 `kind`） |
| `0x20` | PCA9685_SET | `BUS ADDR7 CH(0..15) DUTY(0..100)`（4B） | `OK(1/0)`（1B） | 自動初始化 PCA9685 並設 PWM duty | `MANUAL_PCA` |
| `0x21` | MCP23017_SET | `BUS ADDR7 MASK_A VAL_A`（4B） | `OK(1/0)`（1B） | 自動初始化 GPA = 輸出、GPB = 輸入，寫 OLATA | `MANUAL_MCP_OUT` |
| `0x22` | MCP23017_READ_IN | `BUS ADDR7`（2B） | `GPB_VAL(B)`（1B） | 讀 GPIOB（限位、液位狀態） | `MCP_READ_GPB` |
| `0x23` | MPRLS_READ | `BUS MUX_ADDR MUX_CH ADDR7`（4B） | `PSI_x100(i) STATUS(B)`（5B） | 切 MUX → 量測 MPRLS → 轉成 psi×100 | `MPRLS` |
| `0x24` | SHT41_READ | `BUS MUX_ADDR MUX_CH ADDR7`（4B） | `TEMP_x100(h) RH_x100(H)`（4B） | 切 MUX → 量測 SHT41 → 轉成 T、RH ×100 | `SHT41` |
| `0x25` | NPI_READ | `BUS MUX_ADDR MUX_CH ADDR7`（4B） | `RAW14(H) BRIDGE_ST(B)`（3B） | 切 MUX → 讀 NPI 14-bit 原始值 | `NPI` |
| `0x26` | TCA9548_TEST | `BUS MUX_ADDR7`（2B） | `OK(1/0) MASK_RB(B)`（2B） | 寫入 0x00（全關）並讀回確認 | `TCA9548_INIT` |
| `0x27` | ADS1015_READ_CH | `BUS MUX_ADDR MUX_CH ADDR7 CH(0..3)`（5B） | `MV(h) RAW12(h)`（4B） | 單次轉換（±4.096 V、1600 SPS），讀 mV | `ADS1015_CH` |

`ADS1015_READ_CH` 的 RAW12 原文件記為 `(h)`，合作工程師確認是 12-bit unsigned（`OPEN_ITEMS.md` #42）；0～4095 以 int16 解析結果相同。

共同欄位：

- `BUS`：主板的 I2C bus 編號（1、2、5，對應 J16 I2C1、J18 I2C2、J19 I2C5）。
- `ADDR7`、`MUX_ADDR`：7-bit I2C 位址。`MUX_ADDR = 0x00` 表示晶片不在 TCA9548 多工器後面（已確認，`OPEN_ITEMS.md` #17）。
- `MUX_CH`：TCA9548 通道 0～7。
- 「未使用」的指令可以用 `boardtest send <SCMD> [PAYLOAD]` 手動送出，PC 端不解析其內容。

## 5. PC 端的判定方式

每一個 config 的 component 是一個測項；`bus_type` 為 `"I2C"` 的板卡，每個 device 另有一個 `I2C_PING` 測項，失敗時底下的零件不測（SKIP）。在逾時內沒有收到正確的回覆（CRC、SCMD、SEQ 都相符）、payload 比上表短（多出的 byte 忽略），或 STATUS 不是 OK 時，該測項 FAIL，並印出收到的原始資料。各 `kind` 的判定條件見 `README.md` 的「測項」一節。
