# BoardInterfaceTest

PC 端測試程式：透過序列埠分別對 Arduino（測試板）與待測 STM32 板下指令，讓兩者互為 master / slave，
驗證 I2C、RS485（USB 待定）收發是否正確。C++20，CMake + Ninja + MSVC，環境與 MCUControllerCPP 相同。

## 結構

```
src/core/   不依賴 Qt 的核心函式庫 bt_core（GUI 之後直接重用）
  status.h / hex.*        錯誤型別、hex 工具
  transport.h             ITransport：位元組通道
  serial_port.*           Win32 序列埠（ITransport 實作）
  line_channel.*          一行指令 / 一行回覆
  protocol.h              指令字串（唯一定義處，韌體需對照）
  device_node.*           單一板子的 API：i2cMasterWrite()、rs485Send() ...
  test_runner.*           雙向測試流程、隨機 payload、統計
  mock_device.*           模擬板子，沒有硬體也能跑完整流程
src/cli/main.cpp          命令列程式 boardtest
docs/                     PROTOCOL.md（指令協定）、OPEN_ITEMS.md（待確認事項）
```

## 建置（VS Code）

用 VS Code 開啟此資料夾即可，`.vscode/settings.json` 與 `CMakePresets.json` 沿用 MCUControllerCPP 的設定
（Ninja、MSVC 14.29.30133、x64-release）。Qt 在 `BT_BUILD_GUI=ON` 時才會被尋找，目前不需要。

## 使用

```
boardtest ports                                      列出 COM port
boardtest selftest                                   用模擬板跑完整流程（不需硬體）
boardtest selftest --inject-fault                    故意製造錯誤，確認測試能抓到
boardtest send  --port COM5 PING                     送一行原始指令
boardtest run   --arduino COM5 --dut COM7            正式測試
boardtest shell --arduino COM5 --dut COM7            互動模式（--mock 可不接硬體）
```

退出碼：0 全部通過、1 有測試失敗、2 用法或連線錯誤。

## 測項

I2C：write、read、write-read（repeated start）、length、pattern、nack、probe（零長度）、addr-sweep、burst。
RS485：send、length、pattern、format（資料位元 / 同位 / 停止位元）、echo（收發切換）、baud-mismatch（負向對照）。
USB 尚未定義。全部測項都兩個方向各跑一次，所有位址、速率、長度、格式都能用命令列參數調整（`boardtest help`），
不需要先確認 DUT 規格。詳見 `docs/OPEN_ITEMS.md`。
