# 呼叫流程：從命令列到封包

本文件以 config 的第一個測項 `MB_MCU_V2.2 / POWER_ADC / 24V_DET (PB1)`（kind `ADC_PWR`）為例，說明 `boardtest run` 如何把一個測項變成送出的封包，以及回覆如何被讀取、解析並判定。其他 `kind` 走同一條路，只有第 7、8 步（測項邏輯與 `MainBoard` 方法）不同。

文中的封包是以 `boardtest selftest --verbose` 實際跑出來的（`mod_id 0x03`、`mcu_id 0x10`）。**僅於模擬主板（Mock）驗證，尚未經真實硬體與時序測試。**

位置只標檔案與函式名稱，不標行號，以免程式修改後失準。

## 一、流程總覽

```
boardtest run --port COM22
 └ main() ─ ParseArgs ─ CmdRun                          main.cpp
     ├ LoadConfig  → LoadTestConfig(JSON)               test_config.cpp   JSON → TestConfig
     ├ ResolveConnection                                main.cpp          uart_master + CLI overrides
     ├ OpenBoard                                        main.cpp          compute ADDR, open port, build MainBoard
     └ RunQc → QcRunner                                 main.cpp
         ├ QcRunner constructor                         qc_runner.cpp     flatten config into TestItem list
         └ Run → RunItem → RunAdcPower                  qc_runner.cpp
             └ MainBoard::ReadPowerStatus()             main_board.cpp
                 └ Call(0x10, {}, 11, payload)          main_board.cpp
                     └ Transact(0x10, {})               main_board.cpp
                         │ ── send ──
                         ├ EncodeRequestBody            frame.cpp         → 10 00 00
                         ├ EncodeFrame                  frame.cpp         → 6E 44 03 10 00 00 F9 1B
                         ├ DiscardInput / trace("TX") / Write             SerialPort / MockTransport
                         │ ── receive ──
                         ├ ReceiveFrame()               main_board.cpp    loop until one complete frame or timeout
                         │   ├ drop leading bytes ≠ 0x6E                  noise / stale data
                         │   ├ ScanFrame(buffer)        frame.cpp         read LEN, compute frame size, check CRC
                         │   │   ├ NeedMore → transport_->Read() for remaining time, append, loop
                         │   │   ├ Bad      → Err::Protocol "CRC mismatch ..."
                         │   │   └ Complete → Frame{addr, func, body}, trace("RX")
                         │   └ deadline passed → Err::Timeout "no complete reply within N ms"
                         │ ── check the frame ──
                         ├ func == 0x44 ?                                 else Err::Protocol
                         ├ DecodeResponseBody(body)     frame.cpp         → Response{scmd, seq, status, payload}
                         │                                                body < 4 bytes → Err::Protocol
                         ├ scmd == 0x10 ?  seq == sent seq ?              else Err::Protocol
                         └ return Response
                     ├ status == 0x00 (OK) ?                              else Err::Device "STATUS 0x02 (ERR_HW)"
                     ├ payload.size() == 11 ?                             else Err::Protocol
                     └ payload = RESP_PAYLOAD (11 bytes)
                 ├ decode Big-Endian                    main_board.cpp    ReadU16 ×5 + 1 byte
                 └ return PowerReading{v24Mv, v12Mv, v5Mv, v3v3Mv, orinMv, orinOk}
             ├ pick field by key "v24" → v24Mv          qc_runner.cpp
             ├ mV / 1000 → volts, fill r.measured       "24.010 V [22.8, 25.2]"
             └ InRange(min, max) ?                      out of range → Fail(r, ...)
         ├ onResult(r) → PrintResult                    main.cpp          one report line per item
         ├ results → count PASS/FAIL/SKIP, exit code    main.cpp          0 all pass, 1 any FAIL
         └ WriteCsvReport / WriteXlsxReport(results)    report.cpp        report/report_<date>_<time>.csv / .xlsx
```

## 二、送出：逐步說明

**1. 解析命令列**（`main()` → `ParseArgs()` → `CmdRun()`，`main.cpp`）
`--port COM22` 這類參數存進 `Args.options`，`--verbose` 這類旗標存進 `Args.flags`。

**2. 讀 config**（`LoadConfig()` → `LoadTestConfig()`，`test_config.cpp`）
JSON 解析成 `TestConfig`。這個測項對應的內容：

```json
"components": [{ "name": "24V_DET (PB1)", "kind": "ADC_PWR", "key": "v24", "min": 22.8, "max": 25.2 }]
```

字串 `"ADC_PWR"` 在這一步轉成 `ComponentKind::AdcPower`。

**3. 決定連線參數**（`ResolveConnection()`，`main.cpp`）
先取 config 的 `uart_master`（`COM22`、`921600`、`mod_id 0x03`、`mcu_id 0x10`），命令列有給的話再覆寫。

**4. 建立 MainBoard**（`OpenBoard()`，`main.cpp`）
- 計算 slave 位址：`proto::SlaveAddress(0x03, 0x10)` = `(1 + 3×31 + 16) & 0xFF` = **0x6E**，就是封包的 ADDR。
- 開啟序列埠（`--mock` 時改用模擬主板），建立 `MainBoard(transport, 0x6E)`。
- 設定 timeout；有 `--verbose` 時設定 trace，印出每個 TX / RX 封包。

**5. 把 config 攤平成測項清單**（`QcRunner` 建構子，`qc_runner.cpp`）
依序走過 `boards` → `devices` → `components`，每個 component 變成一個 `TestItem`。24V_DET 是第一個。

**6. 分派測項**（`Run()` → `RunItem()`，`qc_runner.cpp`）
先確認 board 與 device 都是 enabled，再依 `kind` 用 `switch` 分派。`AdcPower` 會呼叫 `RunAdcPower(c, r)`。

**7. 測項邏輯**（`RunAdcPower()`，`qc_runner.cpp`）
呼叫 `board_.ReadPowerStatus()`。拿到回覆後，依 `key == "v24"` 取出 `v24Mv`，換算成伏特，再和 `[min, max]` 比對。

**8. 選指令與預期長度**（`MainBoard::ReadPowerStatus()`，`main_board.cpp`）

```cpp
Call(proto::scmd::kPowerStatus /*0x10*/, Bytes{} /*no payload*/, proto::resp_size::kPowerStatus /*11*/, payload);
```

POWER_STATUS 不需要參數，所以 PAYLOAD 是空的。

**9. 組封包並送出**（`Call()` → `Transact()`，`main_board.cpp`）
- `Request{scmd = 0x10, seq = seq_++ (0), payload = {}}`
- `EncodeRequestBody` 產生 body：`10 00 00`（SCMD、SEQ_H、SEQ_L）
- `Frame{addr = 0x6E, func = 0x44, body}`
- `EncodeFrame` 加上 LEN 與 CRC，產生完整封包
- `DiscardInput()` 清空接收緩衝，再 `Write()` 送出

送出的封包：

```
TX  6E 44 03 10 00 00 F9 1B
    │  │  │  │  └─┬─┘ └─┬─┘
    │  │  │  │    │     └ CRC16 Modbus (0x1BF9, low byte first)
    │  │  │  │    └ SEQ = 0
    │  │  │  └ SCMD = 0x10 POWER_STATUS
    │  │  └ LEN = 3 (body length)
    │  └ FUNC = 0x44
    └ ADDR = 0x6E (mod_id 0x03, mcu_id 0x10)
```

## 三、接收：讀取回覆與解析

**10. 收齊一個封包**（`MainBoard::ReceiveFrame()`，`main_board.cpp`）
在 timeout 內反覆執行：
- 丟掉開頭不是自己 slave 位址（0x6E）的 byte，視為雜訊或舊資料。
- 用 `ScanFrame()`（`frame.cpp`）檢查緩衝區開頭：讀 LEN 算出整個封包長度，收齊後驗 CRC。
  - `NeedMore`：還沒收齊，用剩下的時間呼叫 `transport_->Read()` 再讀一批。
  - `Bad`：CRC 錯誤，回傳 `Err::Protocol`。
  - `Complete`：得到 `Frame{addr, func, body}`。
- 時間用完仍未收齊，回傳 `Err::Timeout`，並附上已收到的 byte。

**11. 檢查封包**（`Transact()`，`main_board.cpp`）
- FUNC 必須是 0x44。
- `DecodeResponseBody()`（`frame.cpp`）拆出 `Response{scmd, seq, status, payload}`；body 少於 4 byte 則為錯誤。
- SCMD 與 SEQ 必須和請求一致，確認這是這次請求的回覆。

**12. 檢查狀態與長度**（`Call()`，`main_board.cpp`）
- STATUS 必須是 `0x00`（OK），否則回傳 `Err::Device`，例如 `STATUS 0x02 (ERR_HW)`。
- RESP_PAYLOAD 長度必須等於 `proto::resp_size` 的定義（POWER_STATUS 為 11）。

**13. 解碼數值**（`ReadPowerStatus()`，`main_board.cpp`）
以 Big-Endian 讀出 5 個 uint16（mV）與 1 個 uint8，回傳 `PowerReading`。

**14. 判定與報告**（`RunAdcPower()` → `RunQc()`）
`RunAdcPower` 依 key 取值、換算伏特、與範圍比對；`Run()` 每完成一個測項就透過 `onResult` 呼叫 `PrintResult` 印出一行，全部跑完後統計 PASS / FAIL / SKIP 並決定退出碼，最後以 `WriteCsvReport()`、`WriteXlsxReport()`（`report.cpp`）把所有結果寫成 `report/report_<日期>_<時間>.csv` 與 `.xlsx`。

實際的回覆封包：

```
RX  6E 44 0F | 10 00 00 00 | 5D CA 2E F4 13 92 0C E4 4A 38 01 | 04 0F
    │  │  │    │  └─┬─┘ │     └──────────── RESP_PAYLOAD (11) ─┘   └ CRC16
    │  │  │    │    │   └ STATUS = 0x00 OK
    │  │  │    │    └ SEQ = 0 (matches the request)
    │  │  │    └ SCMD = 0x10 (matches the request)
    │  │  └ LEN = 15 = 4 fixed fields + 11 payload
    │  └ FUNC = 0x44
    └ ADDR = 0x6E (ReceiveFrame only accepts a frame that starts with our address)

PAYLOAD  5D CA  2E F4  13 92  0C E4  4A 38  01
         V24    V12    V5     V3V3   ORIN_V ORIN_OK
         24010  12020  5010   3300   19000  1      (mV, Big-Endian)
```

`RunAdcPower` 換算得 24.010 V，落在 [22.8, 25.2] 內，結果為 PASS。

## 四、錯誤在哪一層被攔下

| 層 | 檢查 | 失敗時 |
|---|---|---|
| `ReceiveFrame` / `ScanFrame` | 時間內是否收齊、CRC 是否正確 | `Timeout` / `Protocol` |
| `Transact` | FUNC、body 長度、SCMD、SEQ | `Protocol` |
| `Call` | STATUS 是否為 OK、payload 長度是否等於 `resp_size` | `Device` / `Protocol` |
| `RunAdcPower` | 數值是否落在 `[min, max]` | 測項 FAIL，原因 `out of range` |

前三層的錯誤以 `Status` 往上傳，最後由 `RunAdcPower` 以 `Fail(r, reading.status.Describe())` 寫進該測項的 `detail`。任何一層出錯都只讓這一個測項 FAIL，`QcRunner` 會繼續跑下一個測項。

## 五、備註

- 每個 component 是一個測項，所以 4 個 `ADC_PWR` 測項會各送一次 POWER_STATUS（SEQ 0～3），拿回的是同一組電壓。功能上沒有問題；是否改成只讀一次，取決於協定是否要求每次讀取都即時。
- `boardtest send <SCMD> [PAYLOAD]` 不經過 `QcRunner` 與 `Call()`，直接呼叫 `MainBoard::Transact()`，因此只做到第 11 步的檢查，STATUS 與 payload 直接印出。
