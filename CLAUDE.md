# CLAUDE.md

## 1. 專案概覽與溝通規範
- **語言**：與使用者溝通、撰寫文件（`README.md`、`docs/`）一律使用**繁體中文**；程式碼與註解一律使用**英文**。
- **目標**：PC 端 C++20 QC 測試程式。依測試 config（JSON）透過序列埠對主板 MB_MCU_V2.2 送 IQC 協定（FUNC 0x44）指令，檢測主板與子板 DB_LED_DRIVER_V3.0、DB_MCU_P_M_S_V3.0 的電源與零件。**硬體與主板韌體由合作工程師負責，本專案只做 PC 端。**
- **現況**：命令列程式已完成，僅以模擬主板（Mock）驗證，尚未接真實主板。協定有多處由 PC 端暫定，待確認事項見 `docs/OPEN_ITEMS.md`。Qt GUI（`boardtest_gui`）初版已完成，同樣只以 Mock 驗證，見 `docs/GUI.md`。
- **依據文件**：合作工程師提供的規格書、協定文件與 config 原檔在專案外的 `../BoardInterfaceTest Doc/`；協定整理在 `docs/PROTOCOL.md`，config 放在 `config/`。

## 2. 嚴格禁區（Guardrails）
- **禁止修改環境檔**：除非明確要求，否則絕不修改 `CMakePresets.json`、`.vscode/settings.json`（需與 `MCUControllerCPP` 專案保持一致）。
- **C++20 編譯器限制**：必須相容 **MSVC 14.29.30133**，禁用支援不完整的功能（如 `std::format`、`std::ranges`）。
- **不自行補齊協定**：協定文件沒寫清楚的地方，先用最小的暫定做法並列入 `docs/OPEN_ITEMS.md`，不要自行擴充協定或 config 的格式（例如新增 `kind`、欄位或指令）。未使用的指令（`I2C_TRANSFER`、`TEC_READ` 等）在確認要列入測項前，只透過 `send` 手動送出。
- **核心層零輸出**：`src/core/` 嚴禁使用 `printf` / `std::cout`，一律回傳 `Status` / `Result<T>` 或透過回呼（`MainBoard::Trace`、`QcRunner::Prompt`、`QcRunner::Logger`）輸出；終端機輸出與操作員輸入集中在 `src/cli/main.cpp`（用 `std::printf` 與 `std::fprintf(stderr, ...)`）。
- **禁止寫死測試參數**：測項與判定範圍一律來自 config；連線參數（port、baud、mod_id、mcu_id）預設取自 config 的 `uart_master`，必須支援命令列參數覆寫。

## 3. 架構分層與開發慣例
- **目錄職責**：
  - `src/core/`：`bt_core` 靜態庫，不依賴 Qt（未來 GUI 直接重用）。
  - `src/cli/`：命令列程式 `boardtest`。
  - `src/gui/`：Qt GUI `boardtest_gui`（`BT_BUILD_GUI=ON` 才建置）。QtWidgets 手寫布局，不用 QML；共用元件類別以 `Cytesi` 開頭（如 `CytesiTree`）。只參考 `MCUControllerCPP` 的配色與風格，不複製其程式碼、圖示與 MET logo。
  - `config/`：測試 config（合作工程師提供，修改前要先確認）。
  - `docs/`：`PROTOCOL.md`（通訊協定）、`OPEN_ITEMS.md`（待確認事項）、`GUI.md`（GUI 需求與開發方式）、`FLOW.md`（以第一個測項為例，說明命令列到封包、回覆解析與判定的呼叫流程）、`USER_GUIDE.md`（測試員使用說明書，只寫 GUI 操作與判定）、`ENGINEER_GUIDE.md`（工程說明書：安裝、設定、命令列、故障分析）；兩份說明書用正式文件體例，操作方式、訊息文字或測項改變時要同步更新。
- **單向依賴鏈**：
  `main.cpp` → `QcRunner` → `MainBoard` → `frame` / `protocol` → `ITransport` ← `SerialPort` / `MockTransport`（含 `MockMainBoard`）；`QcRunner` 另讀 `TestConfig`（`test_config` → `json`）。
  - `MainBoard`：唯一對主板的 API，一次呼叫 = 一筆請求與回應；上層不得自己組封包。
  - `connection`：連線設定與開啟主板（真實或 Mock），CLI 與 GUI 共用。
  - `protocol.h`：PC 端唯一定義指令代碼、狀態碼、回覆長度與 slave 位址公式的地方。
  - `QcRunner`：config 的每個 component 是一個測項；新增 `kind` 時在 `RunItem()` 分派。
- **協定與硬體慣例**：
  - 多 byte 欄位 Big-Endian；CRC16（Modbus）低位元組先送。
  - I2C 位址一律 **7-bit**；`mux_addr = 0x00` 表示不經過多工器。
  - 報告對齊：`ItemId`（board、device、component）由 `main.cpp` 依最寬欄位自動對齊，勿手動拼接空白。
  - 退出碼：`0` 全部通過、`1` 有測項失敗、`2` 用法、config 或連線錯誤、`3` 未完整測試（沒有失敗，但有 SKIP）。
  - CMake：`CMakeLists.txt` 沿用 `MCUControllerCPP` 風格；Qt 僅在 `BT_BUILD_GUI=ON` 時載入。
- **命名慣例**：
  - 函式與方法（含單字名稱與 static 工廠）一律 **PascalCase**：`ToHex()`、`ReadPowerStatus()`、`Ok()`、`Status::Fail()`。
  - 變數、參數、struct 欄位用 camelCase；私有成員再加底線結尾（`board_`）；存放 lambda 的區域變數也算變數。
  - 常數用 `k` 前綴（`kDefaultTimeoutMs`、`proto::scmd::kPowerStatus`）；型別與列舉值用 PascalCase。
  - 函式名稱不可與型別同名（例如 `Bytes`、`Err`），會在該作用域遮蔽型別。
- **可讀性優先、少用語法糖**（新程式與重構皆適用；重構時效果必須完全相同）：
  - 一律寫出完整型別，例如 `Result<PowerReading> reading = board_.ReadPowerStatus()`、`for (const ItemResult& r : results)`。`auto` 只用在型別寫不出來的地方；需要具名的 lambda 時，優先改成獨立函式，或用已有的 `std::function` 別名宣告（如 `QcRunner::Prompt`）。
  - 不為了少打字而定義型別別名（如 `using R = Result<...>`）。代表領域概念的別名可以保留：`Bytes`、`Trace`、`Prompt`、`Logger`。
  - 判斷式寫明比較對象，如 `p != nullptr`、`count(k) != 0`、`*p != '\0'`，不依賴隱式轉 bool。成功與否一律用 `.Ok()`。
  - 三元運算子只用在簡單取值；有 `&&`/`||` 混用或分支裡還有邏輯時，改寫成 `if`。

## 4. 修改同步檢查清單（Checklist）
修改特定功能時，**必須同步更新**以下所有對應檔案：
- **協定變更（指令、封包格式、狀態碼）**：`protocol.h` / `protocol.cpp` → `frame.*` → `main_board.*` → `mock_main_board.cpp` → `docs/PROTOCOL.md` → `docs/OPEN_ITEMS.md`（已確認的暫定事項要移出待確認）。
- **新增或修改 `kind`（測項）**：`test_config.*`（解析與檢查）→ `main_board.*`（若需要新指令）→ `qc_runner.cpp` → `mock_main_board.cpp` → `README.md`（測項表、項目總數）→ `docs/PROTOCOL.md`（指令表的「PC 端使用者」欄）→ `docs/OPEN_ITEMS.md`。
- **CLI 參數**：`main.cpp`（`Usage()`）→ `README.md` 的參數表。
- **更新 `docs/OPEN_ITEMS.md`**：此檔為待確認事項的唯一正本，不在 Claude Project 或其他地方維護副本；只需修改 repo 內這份。

## 5. 編譯與驗證流程（無硬體環境）
1. **雙編譯器零警告檢查**：新增或修改程式碼後，**必須同時用 `g++`（Qt MinGW）與 MSVC 14.29.30133 編譯**，確認無任何 warning。本機沒有 clang++；下列工具不在 PATH 上，需用完整路徑：
   - g++ 11.2：`C:\Qt\Tools\mingw1120_64\bin`
   - Ninja：`C:\Qt\Tools\Ninja`（CMake 在 `C:\Qt\Tools\CMake_64\bin`，已在 PATH）
   - MSVC：`C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat`，要加 `-vcvars_ver=14.29` 才會選到 14.29.30133（預設是較新的版本）
   - MSVC 編譯警告必須為零。`CMakeLists.txt` 以 policy `CMP0092` 取消 CMake 預設的 `/W3`，避免與 `/W4` 衝突而出現 `D9025`；若仍出現，代表 build 目錄的 `CMakeCache.txt` 是舊的，刪除快取後重新 configure 即可。
2. **Build 目錄位置**：務必建在 scratchpad，**不要放進專案目錄**；兩個編譯器各用獨立目錄（`<scratchpad>/build`、`<scratchpad>/build-msvc`）。
3. **執行雙重測試**（每次修改後皆須執行，在專案根目錄下，Git Bash）：
   ```bash
   # g++
   export PATH="/c/Qt/Tools/mingw1120_64/bin:/c/Qt/Tools/Ninja:$PATH"
   cmake -S . -B <scratchpad>/build -G Ninja -DCMAKE_CXX_COMPILER=g++
   cmake --build <scratchpad>/build

   # MSVC：vcvars 只能在 cmd 裡執行，先在 scratchpad 寫一個 .bat 再呼叫
   cat > <scratchpad>/msvc-build.bat <<'EOF'
   @echo off
   rem Usage: msvc-build.bat <source dir> <build dir>
   call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" -vcvars_ver=14.29 >nul || exit /b 1
   set PATH=C:\Qt\Tools\Ninja;%PATH%
   cmake -S "%~1" -B "%~2" -G Ninja -DCMAKE_CXX_COMPILER=cl || exit /b 1
   cmake --build "%~2"
   EOF
   cmd //c "<scratchpad>\msvc-build.bat" . "<scratchpad>\build-msvc"

   <scratchpad>/build/boardtest selftest                      # 預期：全 PASS，退出碼 0
   <scratchpad>/build/boardtest selftest --inject-fault       # 預期：出現 FAIL，且退出碼為 0
   <scratchpad>/build-msvc/boardtest selftest
   <scratchpad>/build-msvc/boardtest selftest --inject-fault
   ```
   - 修改 `src/gui/` 或 GUI 用到的 core 介面時，兩個編譯器都要再以 `-DBT_BUILD_GUI=ON` 編譯，並加上 `-DCMAKE_PREFIX_PATH=C:/Qt/6.5.3/mingw_64`（g++）或 `C:/Qt/6.5.3/msvc2019_64`（MSVC）。含 `=` 的參數不能經由 `cmd //c` 傳給 `.bat`，要直接寫在 `.bat` 裡。
   - 不要用 `cmd //c "\"...vcvars64.bat\" ... && ..."` 這種單行寫法：Git Bash（MSYS）會把引號轉義弄壞，cmd 找不到檔案。
   - Qt 附帶的 CMake 3.30 不認得 VS 18，無法改用 Visual Studio generator 來省掉 vcvars。
   - `selftest` 兩個編譯器都要跑，輸出應逐位元組相同。
   - 重構這類「功能不變」的修改，要用修改前的版本另外 build 一份，比對 `selftest`、`--inject-fault` 與 `--verbose` 的輸出是否逐位元組相同。
   - 本機沒有 Python；臨時的驗證程式用 C++ 寫在 scratchpad，連結 `<scratchpad>/build/libbt_core.a` 編譯。
4. **排版**：程式碼一律以 repo 的 `.clang-format`（與 MCUControllerCPP 共用）排版，結果必須和 VS Code 存檔時的自動格式化（`editor.formatOnSave` + cpptools）一致，否則使用者存檔就會產生無關的 diff。
   - 修改 `.cpp` / `.h` 後，對改到的檔案**整檔**跑 clang-format，不要只格式化部分行，也不要為了保留手排風格而跳過。
   - clang-format 不在 PATH 上，用 VS Code cpptools 附帶的版本（`%USERPROFILE%\.vscode\extensions\ms-vscode.cpptools-*-win32-x64\LLVM\bin\clang-format.exe`），或在 PowerShell 執行 `.\format-all.ps1`（格式化所有追蹤中的原始碼）。
   - 檢查方式：`clang-format -style=file <file> | cmp - <file>` 沒有差異才算完成；純排版的 commit 要確認去掉空白後內容與前一版相同。
   - 不要修改 `.clang-format` 來配合手排風格。
5. **回報原則**：回報驗證結果時，必須明確註明「僅於模擬主板（Mock）驗證，尚未經真實硬體與時序測試」。

## 6. 硬體與平台備忘
- `SerialPort` 僅實作 Win32 API，非 Windows 平台呼叫 `Open()` 會回傳 `NotSupported`（僅能執行 `selftest` 與 `--mock`）。
- 主板 UART1：921600 bps 8N1，經 J34（FT232RL USB-UART）或 J32（RS-485）連 PC。FT232RL 以 DTR / RTS 讓 STM32 進入 bootloader，所以開 port 時預設兩者都不啟用（不 assert；`--dtr`、`--rts` 可改），正確狀態待確認。FT232RL 的 DTR# / RTS# 腳為低電位有效：不啟用時腳位為高電位，啟用時為低電位。
- 主板 I2C：J16 = I2C1、J18 = I2C2、J19 = I2C5（板載 EEPROM CAT24C04）。DB_LED 接 I2C5、DB_P_M_S 接 I2C1（依 config）。
- 主控台輸出切成 UTF-8（`SetConsoleOutputCP`），因為 config 的提示是中文。
