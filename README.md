# BoardInterfaceTest

PC 端測試程式：透過序列埠分別對 Arduino DUE（測試板）與待測 STM32 板（DUT）下指令，讓兩者互為 master / slave，
驗證 I2C、RS485（USB 待定）收發是否正確。C++20，CMake + Ninja + MSVC，環境與 MCUControllerCPP 相同。

## 結構

```
src/core/   不依賴 Qt 的核心函式庫 bt_core（GUI 之後直接重用）
  status.h / hex.*        錯誤型別、hex 工具
  transport.h             ITransport：位元組通道
  serial_port.*           Win32 序列埠（ITransport 實作）
  line_channel.*          一行指令 / 一行回覆
  protocol.h              指令字串（唯一定義處，韌體需對照）
  device_node.*           單一板子的 API：I2cMasterWrite()、Rs485Send() ...
  test_runner.*           雙向測試流程、隨機 payload、統計
  mock_device.*           模擬板子，沒有硬體也能跑完整流程
src/cli/main.cpp          命令列程式 boardtest
docs/                     PROTOCOL.md（指令協定）、OPEN_ITEMS.md（待確認事項）
firmware/                 板子端韌體：common/（共用協定處理）、due/（Arduino DUE），說明見 firmware/README.md
```

## 建置（VS Code）

用 VS Code 開啟此資料夾即可，`.vscode/settings.json` 與 `CMakePresets.json` 沿用 MCUControllerCPP 的設定
（Ninja、MSVC 14.29.30133、x64-release）。Qt 在 `BT_BUILD_GUI=ON` 時才會被尋找，目前不需要。
執行檔在 `out/build/x64-release/boardtest.exe`。

## 使用方法

| 指令 | 用途 |
|---|---|
| `boardtest ports` | 列出電腦上的 COM port |
| `boardtest selftest [--inject-fault]` | 用兩塊模擬板跑完整測試，不需硬體；加 `--inject-fault` 會故意製造錯誤，確認測試抓得到 |
| `boardtest send --port COMx <指令>` | 對單一板子送一行原始指令（例如 `PING`），印出回覆 |
| `boardtest run --arduino COMx --dut COMy` | 正式測試，跑完印出報告 |
| `boardtest shell --arduino COMx --dut COMy` | 互動模式，輸入 `arduino <指令>`、`dut <指令>`、`run [i2c,rs485,usb]`、`quit` |
| `boardtest help` | 顯示所有參數 |

`run` 和 `shell` 加上 `--mock` 就改用模擬板，不用接硬體。

常見流程：

```
boardtest selftest                                   # 沒有硬體，先確認程式本身正常
boardtest ports                                      # 找出 COM 編號
boardtest send --port COM7 PING                      # 確認某塊板子有回應
boardtest run --arduino COM5 --dut COM7              # 全部測項
boardtest run --arduino COM5 --dut COM7 --iface i2c  # 只測 I2C
boardtest shell --arduino COM5 --dut COM7 --verbose  # 手動一步一步排查
```

### 連線與執行參數（`run`、`shell`）

| 參數 | 預設 | 說明 |
|---|---|---|
| `--baud N` | 115200 | 兩個控制埠的 baud |
| `--arduino-baud N`、`--dut-baud N` | 同 `--baud` | 個別覆寫 |
| `--reset-delay MS` | 2000 | 開啟 Arduino 的 port 後等待，因為它會自動 reset；DUT 不等待 |
| `--no-dtr` | 關 | 開 port 時不拉起 DTR |
| `--iface i2c,rs485,usb` | 全部 | 要測的介面 |
| `--iterations N` | 20 | 每個測項重複次數 |
| `--seed N` | 1 | 隨機資料種子，相同種子重現相同資料 |
| `--max-len N` | 32 | 隨機資料的最大長度 |
| `--timeout MS` | 500 | 等待 slave 端資料的時間 |
| `--verbose` | 關 | 印出每一行送出與收到的指令 |

`send` 的 `--reset-delay` 預設是 0，連 Arduino 時如果它會被 reset，要自己加上；`send` 的 `--timeout` 是等待回覆的時間，預設 1000 ms。

### 測試設定參數

全部都有預設值，不需要先確認 DUT 規格。

| 參數 | 預設 |
|---|---|
| `--i2c-addr-arduino`、`--i2c-addr-dut`、`--i2c-addr-absent` | 0x30、0x42、0x6B |
| `--i2c-sweep-addrs A,A,...` | 0x08,0x2A,0x55,0x77 |
| `--i2c-speeds HZ,HZ,...` | 100000,400000 |
| `--i2c-lengths N,N,...` | 1,2,7,8,9,15,16,17,31,32 |
| `--rs485-baud N` | 115200 |
| `--rs485-bauds N,N,...` | 9600,115200 |
| `--rs485-formats F,F,...` | 8N1,8E1,8O1,8N2 |
| `--rs485-lengths N,N,...` | 1,8,32,64,128,255 |
| `--pattern-len N` | 16 |
| `--burst N` | 100 |

### 退出碼

0 全部通過、1 有測試失敗、2 用法或連線錯誤。USB 的 SKIP 不算失敗。

## 測項

每項都測「Arduino 當 master」與「DUT 當 master」兩個方向，預設共 44 項加 1 項 SKIP。

### 開頭檢查

| 測項 | 內容 |
|---|---|
| ping | 兩塊板子各送 `PING`，沒回應就中止，不測後面的項目 |

### I2C：每個速率各跑一次

| 測項 | 內容 |
|---|---|
| write | master 寫入隨機資料，slave 收到後比對 |
| read | master 讀取，比對 slave 準備好的資料 |
| write-read | 寫入後接 repeated start 再讀取（暫存器讀取模式） |
| length | 依長度清單逐一測寫入與讀取 |
| pattern | 固定圖樣：全 00、全 FF、0x55、0xAA、遞增、逐位元移動的 1、逐位元移動的 0 |

### I2C：每個方向只跑一次

| 測項 | 內容 |
|---|---|
| nack | 對不存在的位址寫入，必須得到 NACK |
| probe | 零長度寫入：存在的位址要 ACK、不存在的要 NACK（類似 I2C scan） |
| addr-sweep | 依位址清單逐一當作 slave 位址測寫入 |
| burst | slave 只設定一次，之後連續大量寫入 |

### RS485

| 測項 | 內容 |
|---|---|
| send | 每個 baud 各送隨機 frame，對方收到後比對 |
| length | 依長度清單逐一測 |
| pattern | 同 I2C 的固定圖樣 |
| format | 資料位元、同位、停止位元的各種組合 |
| echo | 對端收到後立刻把資料反相送回，測收發切換 |
| baud-mismatch | 負向對照：兩端 baud 故意不同，資料不應完整到達；若到達代表測試環境抓不到錯誤 |

### USB

未定義，報告顯示 SKIP。

## 尚未涵蓋或未驗證

- **尚未涵蓋**：資料 byte 中途 NACK、clock stretching、bus 卡死恢復、RS485 錯誤注入與多節點、USB，以及 DUT 上其他介面。詳見 `docs/OPEN_ITEMS.md`。
- **尚未驗證**：以上測項全部只在模擬板上驗證過，真實板子還沒接過。Windows 序列埠只確認過能列出 COM port、開啟失敗時會正確回報錯誤，還沒接過真實的 COM port 收發。
- **已驗證**：MSVC 14.29.30133 編譯零警告，`selftest` 與 `--inject-fault` 結果正確（透過 vcvars 加 Ninja 建置，VS Code + `CMakePresets.json` 的流程尚未實際跑過）。
- **韌體**：Arduino DUE 第一輪（基本收發）已完成，只做過編譯，尚未燒進板子測試；`i2c write-read`、`rs485 format`、`rs485 echo` 尚未支援，跑這一版時這三項預期會 FAIL（見 `firmware/README.md`）。STM32 韌體尚未開始（UNO 暫不考慮）。
- **注意**：Arduino 的 `Wire` 緩衝區只有 32 bytes，I2C 長度清單預設最大只到 32。
