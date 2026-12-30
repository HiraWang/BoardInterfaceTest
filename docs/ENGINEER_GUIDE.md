# 三板產線品質測試系統 工程說明書

> 本軟體目前僅於模擬主板（Mock）驗證，尚未經真實硬體與時序測試。首次連接真實主板，或主板韌體更新後，須先依 [上板測試流程](HARDWARE_TEST.md) 驗證，再提供產線使用。

## 1. 適用範圍

本文件供負責安裝、設定與故障分析的工程師使用。產線操作見 [使用說明書（測試員）](USER_GUIDE.md)。

參數、報告格式、config 欄位與各 `kind` 的判定規則以 [README](../README.md) 為準，本文件不重複列出。

## 2. 系統架構

```
電腦 ──USB（J34）── MB_MCU_V2.2 ──I2C5── DB_LED_DRIVER_V3.0
                                └─I2C1── DB_MCU_P_M_S_V3.0
```

電腦僅與主板通訊，子板由主板經 I2C 操作。主板無回應時，三塊板均無法測試。

| 程式 | 用途 |
|---|---|
| `boardtest_gui.exe` | 產線測試與一般故障分析 |
| `boardtest.exe` | 輔助工具：自我測試、自動化，以及 GUI 未提供的連線參數 |

兩者使用相同的 config、測項與判定規則，不可同時使用同一個 COM port。

## 3. 安裝

### 3.1 系統需求

- 64 位元 Windows 10（1809 以上）或 Windows 11。
- FT232RL 序列埠驅動程式（FTDI VCP）。
- 無須安裝 Qt、Visual Studio 或 VC++ Redistributable。

### 3.2 安裝步驟

1. 將釋出的壓縮檔完整解壓縮至可寫入的位置，不可置於 `C:\Program Files`。
2. 於程式資料夾執行自我測試，確認結果為 `RESULT: PASS`：

   ```powershell
   .\boardtest.exe selftest
   ```

3. 連接主板並查詢 COM port 編號：

   ```powershell
   .\boardtest.exe ports
   ```

4. 將編號填入 config 的 `uart_master.port`。
5. 確認主板通訊正常，預期回覆 `STATUS  0x00 (OK)`：

   ```powershell
   .\boardtest.exe send 0x10
   ```

### 3.3 版本更新

1. 備份原有的 `config` 與 `report` 資料夾。
2. 將新版解壓縮至新的資料夾。
3. 將 COM port 等現場設定填入新版 config。不可直接以舊檔覆蓋，新版的測項或判定範圍可能已變更。

## 4. 測試設定

設定檔為 `config/test_config_3boards.json`，編碼為 UTF-8。修改後，GUI 須重新載入（斷線後按「載入 JSON」）或重新啟動。

| 設定 | 欄位 |
|---|---|
| 連線參數 | `uart_master` 的 `port`、`baudrate`、`mod_id`、`mcu_id` |
| 判定範圍 | 各 component 的 `min`、`max` 等欄位 |
| 停用板卡或 IC | board 或 device 的 `enabled` 設為 `false` |

- 變更判定範圍或停用項目等同變更 QC 標準，須經核准後實施。
- 停用的項目為 SKIP，整體結果最多為「未完整測試」。僅測試部分板子且須判定 PASS 時，應使用不含其他板子的 config。`enabled` 的正式用途待確認，見 [待確認事項](OPEN_ITEMS.md) #45。

## 5. 命令列工具

一般測試與故障分析使用 GUI 即可。下列情況使用命令列：

- 執行自我測試（`selftest`），或以 `--inject-fault` 確認軟體可檢出異常。
- 變更逾時時間或 DTR / RTS（`--timeout`、`--dtr`、`--rts`）。
- 由腳本執行測試，並以退出碼判斷結果。

執行完整測試：

```powershell
.\boardtest.exe run --port COM22
```

將 `COM22` 換成實際編號；省略 `--port` 時使用 config 的設定。人工確認測項輸入 `y` 或 `n`。加上 `--verbose` 可顯示所有收發封包。

| 結果 | 退出碼 | 條件 |
|---|---|---|
| `PASS` | 0 | 所有測項通過 |
| `FAIL` | 1 | 任一測項失敗 |
| `INCOMPLETE` | 3 | 無失敗測項，但有測項為 SKIP |
| 無測試結果 | 2 | 參數、config 或連線錯誤 |

## 6. 測試涵蓋範圍

目前的 config 共 45 項：35 個零件測項（20 項為人工確認）與 10 項 IC 通訊檢查（`I2C_PING`）。判定 PASS 時，仍有下列限制：

| 項目 | 限制 |
|---|---|
| LIMIT_SW_GPB | 僅確認可讀取，不判定各限位開關的狀態（`OPEN_ITEMS.md` #30） |
| VALVE_CURR_0～3 | 範圍為 0～3300 mV，無法檢出多數閥門電路異常（#31） |
| LED CH5～CH7、VALVE_4～7、TEC 等 | 未列入測試（#33） |

## 7. 故障分析

### 7.1 錯誤訊息

| 訊息 | 意義 | 檢查方向 |
|---|---|---|
| `no valid reply within 2000 ms` | 逾時未收到正確回覆 | 主板電源、USB 線、COM port、baud、`mod_id` / `mcu_id` |
| `no I2C ACK from the IC` | IC 無回應 | 子板電源、排線、IC 焊接 |
| `STATUS 0x02 (ERR_HW)` | 主板回報硬體錯誤 | 同上 |
| `board answered OK=0` | 主板回報指令執行失敗 | 該 IC 與子板連接 |
| `out of range` | 量測值超出範圍 | 對應電源或感測器、config 範圍 |
| `status is not 0x00`、`bridge status is not 0x00` | 感測器狀態異常 | 感測器。良品的回傳值尚待上板確認（`OPEN_ITEMS.md` #37） |
| `turning on failed` | 開啟輸出失敗，未詢問測試員 | 依訊息後段的原因判斷 |
| `turning off failed` | 關閉輸出失敗，零件可能仍在動作 | 立即關閉電源，再依訊息後段的原因判斷 |
| `operator did not confirm the action` | 測試員選擇 NO 或關閉視窗 | 零件、接線與驅動電路 |

SKIP 的原因：

| 訊息 | 意義 |
|---|---|
| `not tested, the IC did not pass I2C_PING` | 所屬 IC 無回應 |
| `disabled in the config` | config 停用 |
| `not selected` | 執行單項測試時未選取 |
| `manual items are left out` | 未勾選「含人工確認」 |
| `not tested, the run was stopped`、`the run was stopped before the operator answered` | 測試中止 |

### 7.2 GUI 除錯功能

| 功能 | 用途 |
|---|---|
| 單測選取項 | 重複測試特定板卡、IC 或零件 |
| 顯示封包 | 勾選後，於 Log 區即時顯示收發封包 |
| UART 手動收發 | 傳送自訂封包並顯示回覆。例如以 HEX 模式並勾選「自動補 CRC」傳送 `6E 44 03 10 00 00`，可讀取電源狀態 |
| 模擬主板 | 無硬體時確認軟體功能，見 7.4 |

手動收發的內容不會寫入 `.log`，須保留時應自 Log 區複製。

### 7.3 分析步驟

1. 以已知良品測試。良品亦失敗時，檢查治具、接線與設定；良品通過時，檢查待測板。
2. 查看該次測試的 `.log`，確認收發封包。格式見 README 的「除錯 log」，判讀方式見 [上板測試流程](HARDWARE_TEST.md) 第五節。
3. 需要回報軟體問題時，提供 `.log`、`.xlsx`、所用的 config、主板韌體版本、異常現象與發生頻率。

### 7.4 模擬主板

無硬體時，可於 GUI 的 COM 選單選擇「模擬主板」，用於操作訓練或確認軟體功能。畫面與 `.xlsx` 標示「模擬」，報告資料夾與檔名為 `mock_report_<日期>_<時間>`，不可作為測試紀錄。
