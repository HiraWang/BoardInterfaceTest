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
     ├ OpenBoard → OpenMainBoard                        connection.cpp    compute ADDR, open port, build MainBoard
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
                         └ ReceiveResponse(request)     main_board.cpp    loop until the matching reply or timeout
                             ├ for every position holding 6E 44            anything else is noise / log text
                             │   ├ ScanFrame(candidate) frame.cpp         read LEN, compute frame size, check CRC
                             │   │   ├ NeedMore / Bad → try the next position
                             │   │   └ Complete → Frame{addr, func, body}
                             │   └ CheckReply           main_board.cpp    DecodeResponseBody → Response, scmd / seq match ?
                             │       ├ no  → try the next position
                             │       └ yes → trace("RX"), return Response
                             ├ no match → transport_->Read() for remaining time, append, loop
                             └ deadline passed → Err::Timeout "no valid reply within N ms, <reason>, received ..."
                     ├ status == 0x00 (OK) ?                              else Err::Device "STATUS 0x02 (ERR_HW)"
                     ├ payload.size() >= 11 ?                             else Err::Protocol
                     └ payload = RESP_PAYLOAD (11 bytes)
                 ├ decode Big-Endian                    main_board.cpp    ReadU16 ×5 + 1 byte
                 └ return PowerReading{v24Mv, v12Mv, v5Mv, v3v3Mv, orinMv, orinOk}
             ├ pick field by key "v24" → v24Mv          qc_runner.cpp
             ├ mV / 1000 → volts, fill r.measured       "24.010 V [22.8, 25.2]"
             └ InRange(min, max) ?                      out of range → Fail(r, ...)
         ├ onResult(r) → PrintResult                    main.cpp          one report line per item
         ├ results → count PASS/FAIL/SKIP, exit code    main.cpp          0 all pass, 1 any FAIL, 3 no FAIL but SKIP
         └ WriteCsvReport / WriteXlsxReport(results)    report.cpp        report/<name>/<name>.csv / .xlsx, name = report_<date>_<time>
         （RunLog 從開始到結束逐行寫入同名的 .log：onItemStart、trace、Prompt、onResult       run_log.cpp）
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

**4. 建立 MainBoard**（`OpenBoard()`，`main.cpp` → `OpenMainBoard()`，`connection.cpp`）
- 計算 slave 位址：`proto::SlaveAddress(0x03, 0x10)` = `(1 + 3×31 + 16) & 0xFF` = **0x6E**，就是封包的 ADDR。
- 開啟序列埠（`--mock` 時改用模擬主板），建立 `MainBoard(transport, 0x6E)`。
- 設定 timeout；有 `--verbose` 時設定 trace，印出每個 TX / RX 封包。

**5. 把 config 攤平成測項清單**（`QcRunner` 建構子，`qc_runner.cpp`）
依序走過 `boards` → `devices` → `components`，每個 component 變成一個 `TestItem`；`bus_type` 為 `"I2C"` 的板卡，每個 device 前面會多一個 `I2C_PING` 測項。24V_DET 是第一個。

**6. 分派測項**（`Run()` → `RunItem()`，`qc_runner.cpp`）
先確認 board 與 device 都是 enabled，再依 `kind` 用 `switch` 分派（`I2C_PING` 測項走 `RunAckCheck()`；失敗時 `Run()` 把該 device 底下的零件標為 SKIP）。`AdcPower` 會呼叫 `RunAdcPower(c, r)`。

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

**10. 找出一個封包**（`MainBoard::ReceiveResponse()`，`main_board.cpp`）
在 timeout 內反覆執行：
- 在收到的資料中逐一檢查每個 `6E 44`（自己的 slave 位址與 FUNC）的位置，其他 byte 視為雜訊、log 文字或舊資料。
- 用 `ScanFrame()`（`frame.cpp`）檢查該位置：讀 LEN 算出整個封包長度，收齊後驗 CRC。還沒收齊（`NeedMore`）或 CRC 錯誤（`Bad`）就試下一個位置；`Complete` 得到 `Frame{addr, func, body}`，進入第 11 步。
- 都沒有符合的，用剩下的時間呼叫 `transport_->Read()` 再讀一批。
- 時間用完仍沒有正確的回覆，回傳 `Err::Timeout`，並附上最後一次不符的原因與已收到的 byte。

**11. 確認是這次的回覆**（`CheckReply()`，`main_board.cpp`）
- `DecodeResponseBody()`（`frame.cpp`）拆出 `Response{scmd, seq, status, payload}`；body 少於 4 byte 則不符。
- SCMD 與 SEQ 必須和請求一致；不符（例如上一筆逾時後才晚到的回覆）就略過，繼續找。

**12. 檢查狀態與長度**（`Call()`，`main_board.cpp`）
- STATUS 必須是 `0x00`（OK），否則回傳 `Err::Device`，例如 `STATUS 0x02 (ERR_HW)`。
- RESP_PAYLOAD 長度至少要有 `proto::resp_size` 定義的 byte 數（POWER_STATUS 為 11），多出的 byte 忽略。

**13. 解碼數值**（`ReadPowerStatus()`，`main_board.cpp`）
以 Big-Endian 讀出 5 個 uint16（mV）與 1 個 uint8，回傳 `PowerReading`。

**14. 判定與報告**（`RunAdcPower()` → `RunQc()`）
`RunAdcPower` 依 key 取值、換算伏特、與範圍比對；`Run()` 每完成一個測項就透過 `onResult` 呼叫 `PrintResult` 印出一行，全部跑完後統計 PASS / FAIL / SKIP 並決定退出碼，最後以 `WriteCsvReport()`、`WriteXlsxReport()`（`report.cpp`）把所有結果寫進 `report/report_<日期>_<時間>/` 資料夾，檔名與資料夾相同，副檔名為 `.csv` 與 `.xlsx`（模擬主板為 `mock_report_…`）。測試期間 `RunLog`（`run_log.cpp`）同時把每筆 TX / RX、操作員回答與判定逐行寫入同名的 `.log`，供除錯使用。

實際的回覆封包：

```
RX  6E 44 0F | 10 00 00 00 | 5D CA 2E F4 13 92 0C E4 4A 38 01 | 04 0F
    │  │  │    │  └─┬─┘ │     └──────────── RESP_PAYLOAD (11) ─┘   └ CRC16
    │  │  │    │    │   └ STATUS = 0x00 OK
    │  │  │    │    └ SEQ = 0 (matches the request)
    │  │  │    └ SCMD = 0x10 (matches the request)
    │  │  └ LEN = 15 = 4 fixed fields + 11 payload
    │  └ FUNC = 0x44
    └ ADDR = 0x6E (ReceiveResponse only accepts a frame that starts with our address)

PAYLOAD  5D CA  2E F4  13 92  0C E4  4A 38  01
         V24    V12    V5     V3V3   ORIN_V ORIN_OK
         24010  12020  5010   3300   19000  1      (mV, Big-Endian)
```

`RunAdcPower` 換算得 24.010 V，落在 [22.8, 25.2] 內，結果為 PASS。

## 四、錯誤在哪一層被攔下

| 層 | 檢查 | 失敗時 |
|---|---|---|
| `ReceiveResponse` / `ScanFrame` / `CheckReply` | 時間內是否收到位址、FUNC、CRC、body 長度、SCMD、SEQ 都正確的回覆 | `Timeout` |
| `Call` | STATUS 是否為 OK、payload 長度是否至少為 `resp_size` | `Device` / `Protocol` |
| `RunAdcPower` | 數值是否落在 `[min, max]` | 測項 FAIL，原因 `out of range` |

前兩層的錯誤以 `Status` 往上傳，最後由 `RunAdcPower` 以 `Fail(r, reading.status.Describe())` 寫進該測項的 `detail`。任何一層出錯都只讓這一個測項 FAIL，`QcRunner` 會繼續跑下一個測項。

## 五、備註

- 每個 component 是一個測項，所以 4 個 `ADC_PWR` 測項會各送一次 POWER_STATUS（SEQ 0～3），拿回的是同一組電壓。功能上沒有問題；是否改成只讀一次，取決於協定是否要求每次讀取都即時。
- `boardtest send <SCMD> [PAYLOAD]` 不經過 `QcRunner` 與 `Call()`，直接呼叫 `MainBoard::Transact()`，因此只做到第 11 步的檢查，STATUS 與 payload 直接印出。
