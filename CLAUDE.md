# CLAUDE.md

## 1. 專案概覽與溝通規範
- **語言**：與使用者溝通、撰寫文件（`README.md`、`docs/`）一律使用**繁體中文**；程式碼與註解一律使用**英文**。
- **目標**：PC 端 C++20 測試程式，透過序列埠控制兩塊 Arduino（UNO / DUE）互為 master/slave，驗證 STM32 待測板（DUT）的 I2C、RS485、USB 介面。
- **現況**：PC 端架構與測項已完成（僅通過 Mock 驗證）；Arduino/STM32 韌體、Windows 序列埠實機測試皆尚未完成。待確認事項見 `docs/OPEN_ITEMS.md`。

## 2. 嚴格禁區（Guardrails）
- **禁止修改環境檔**：除非明確要求，否則絕不修改 `CMakePresets.json`、`.vscode/settings.json`（需與 `MCUControllerCPP` 專案保持一致）。
- **C++20 編譯器限制**：必須相容 **MSVC 14.29.30133**，禁用支援不完整的功能（如 `std::format`、`std::ranges`）。
- **禁止主動擴充 Pending 功能**：在 DUT 規格確認前，不要主動實作 `docs/OPEN_ITEMS.md` 裡的待辦項（如 USB 測項、clock stretching、bus 卡死恢復、多節點等）。
- **核心層零輸出**：`src/core/` 嚴禁使用 `printf` / `std::cout`，一律回傳 `Status` / `Result<T>` 或透過回呼（`LineChannel::Trace`、`TestRunner::Logger`）輸出；終端機輸出集中在 `src/cli/main.cpp`（用 `std::printf` 與 `std::fprintf(stderr, ...)`）。
- **禁止寫死測試參數**：位址、速率、長度、格式皆為暫定預設值，必須支援命令列參數覆寫。

## 3. 架構分層與開發慣例
- **目錄職責**：
  - `src/core/`：`bt_core` 靜態庫，不依賴 Qt（未來 GUI 直接重用）。
  - `src/cli/`：命令列程式 `boardtest`。
  - `docs/`：`PROTOCOL.md`（指令協定）、`OPEN_ITEMS.md`（待確認事項）。
- **單向依賴鏈**：
  `main.cpp` → `TestRunner` / `DeviceNode` → `LineChannel` → `ITransport` ← `SerialPort` / `MockTransport`（含 `MockDevice`）
  - `DeviceNode`：唯一對外板子 API，上層不得直接操作 `LineChannel` 或指令字串。
  - `protocol.h`：PC 端唯一定義指令字串格式的地方。
  - `TestRunner::runCase()`：所有測項共用骨架，單次交換邏輯由傳入的 lambda 決定。
- **協定與硬體慣例**：
  - 指令格式：一行一指令；回覆 `OK [payload]` 或 `ERR <CODE> [說明]`；Hex 資料不含空白，空資料用 `-`；數值支援十進位或 `0x`。
  - I2C 位址一律使用 **7-bit**（`0x08`～`0x77`）；STM32 HAL 的位址參數慣例是左移 1 bit（實際以所用 HAL 版本為準，尚未查證），寫 STM32 韌體時要留意轉換。
  - 隨機資料必須使用 `--seed` 控制的 `std::mt19937`，確保同 seed 可重現。
  - 報告對齊：`CaseId`（iface, item, dir, setting）交由 `main.cpp` 依最寬欄位自動對齊，勿手動拼接空白。
  - 退出碼：`0` 全部通過（含 SKIP）、`1` 有測試失敗、`2` 用法或連線錯誤。
  - CMake：`CMakeLists.txt` 沿用 `MCUControllerCPP` 風格；Qt 僅在 `BT_BUILD_GUI=ON` 時載入。

## 4. 修改同步檢查清單（Checklist）
修改特定功能時，**必須同步更新**以下所有對應檔案：
- **修改協定或新增指令**：`protocol.h` → `device_node.h/.cpp` → `mock_device.cpp` → `docs/PROTOCOL.md`。
- **新增或修改測項**：`protocol.h` → `device_node` → `mock_device.cpp` → `test_runner.cpp` → `main.cpp`（`makeOptions()` 與 help 文字）→ `README.md`（測項表、預設參數表、「預設共 N 項」總數）→ `docs/OPEN_ITEMS.md`。
- **更新 `docs/OPEN_ITEMS.md`**：務必使用 `project_write` 同步更新 Claude Project「Board Interface Testing」內的 `claude/open_items.md`。

## 5. 編譯與驗證流程（無硬體環境）
1. **雙編譯器零警告檢查**：沙箱無 MSVC，新增或修改程式碼後，**必須同時用 `g++` 與 `clang++` 編譯**，確認無任何 warning。
2. **Build 目錄位置**：務必建在 scratchpad，**不要放進專案目錄**；兩個編譯器各用獨立目錄（`<scratchpad>/build`、`<scratchpad>/build-clang`）。
3. **執行雙重測試**（每次修改測項後皆須執行，在專案根目錄下）：
   ```bash
   cmake -S . -B <scratchpad>/build -G Ninja -DCMAKE_CXX_COMPILER=g++
   cmake --build <scratchpad>/build
   cmake -S . -B <scratchpad>/build-clang -G Ninja -DCMAKE_CXX_COMPILER=clang++
   cmake --build <scratchpad>/build-clang
   <scratchpad>/build/boardtest selftest                 # 預期：全 PASS（USB 為 SKIP）
   <scratchpad>/build/boardtest selftest --inject-fault  # 預期：出現 FAIL，且退出碼為 0
   ```
4. **回報原則**：回報驗證結果時，必須明確註明「僅於模擬板（Mock）驗證，尚未經真實硬體與時序測試」。

## 6. 硬體與平台備忘
- `SerialPort` 僅實作 Win32 API，非 Windows 平台呼叫 `open()` 會回傳 `NotSupported`（僅能執行 `selftest` 與 `--mock`）。
- Arduino `Wire` 緩衝區上限 32 bytes（I2C 預設最大長度 32）；開序列埠會觸發自動 reset（`--reset-delay` 預設 2000 ms）。
- 基準驗證（DUE 與 UNO 互測）尚未執行；UNO 為 5V 邏輯，與 3.3V 裝置互接需加 level shifter。
