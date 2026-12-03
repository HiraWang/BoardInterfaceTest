# CLAUDE.md

## 1. 專案概覽與溝通規範
- **語言**：與使用者溝通、撰寫文件（`README.md`、`docs/`）一律使用**繁體中文**；程式碼與註解一律使用**英文**。
- **目標**：PC 端 C++20 測試程式，透過序列埠控制 Arduino DUE 與 STM32 待測板（DUT）互為 master/slave，驗證 DUT 的 I2C、RS485、USB 介面。Arduino 以 DUE 為優先，UNO 暫不考慮。
- **現況**：PC 端架構與測項已完成（僅通過 Mock 驗證）；DUE 韌體第一輪（基本收發）已完成但只做過編譯；STM32 韌體、Windows 序列埠實機測試皆尚未完成。待確認事項見 `docs/OPEN_ITEMS.md`。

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
  - `firmware/`：板子端韌體。`common/` 是共用協定處理（標準 C，Arduino library 格式 `bt_common`），各板子只實作 `bt_hw.h`；`due/bt_due/` 是 DUE sketch。指令與錯誤代碼拼寫要和 `protocol.h` 一致；修改協定時，`bt_cmd.c` 也要列入同步清單。編譯方式見 `firmware/README.md`（Arduino IDE 內附的 arduino-cli，FQBN `arduino:sam:arduino_due_x_dbg`，加 `--warnings all`，我們的檔案須零警告）。
- **單向依賴鏈**：
  `main.cpp` → `TestRunner` / `DeviceNode` → `LineChannel` → `ITransport` ← `SerialPort` / `MockTransport`（含 `MockDevice`）
  - `DeviceNode`：唯一對外板子 API，上層不得直接操作 `LineChannel` 或指令字串。
  - `protocol.h`：PC 端唯一定義指令字串格式的地方。
  - `TestRunner::RunCase()`：所有測項共用骨架，單次交換邏輯由傳入的 lambda 決定。
- **協定與硬體慣例**：
  - 指令格式：一行一指令；回覆 `OK [payload]` 或 `ERR <CODE> [說明]`；Hex 資料不含空白，空資料用 `-`；數值支援十進位或 `0x`。
  - I2C 位址一律使用 **7-bit**（`0x08`～`0x77`）；STM32 HAL 的位址參數慣例是左移 1 bit（實際以所用 HAL 版本為準，尚未查證），寫 STM32 韌體時要留意轉換。
  - 隨機資料必須使用 `--seed` 控制的 `std::mt19937`，確保同 seed 可重現。
  - 報告對齊：`CaseId`（iface, item, dir, setting）交由 `main.cpp` 依最寬欄位自動對齊，勿手動拼接空白。
  - 退出碼：`0` 全部通過（含 SKIP）、`1` 有測試失敗、`2` 用法或連線錯誤。
  - CMake：`CMakeLists.txt` 沿用 `MCUControllerCPP` 風格；Qt 僅在 `BT_BUILD_GUI=ON` 時載入。
- **命名慣例**：
  - 函式與方法（含單字名稱與 static 工廠）一律 **PascalCase**：`ToHex()`、`I2cSlaveArm()`、`Ok()`、`Status::Fail()`。
  - 變數、參數、struct 欄位用 camelCase；私有成員再加底線結尾（`rng_`）；存放 lambda 的區域變數也算變數（`setSpeed`）。
  - 常數用 `k` 前綴（`kRs485DefaultBaud`、`proto::cmd::kPing`）；型別與列舉值用 PascalCase。
  - 函式名稱不可與型別同名（例如 `Bytes`、`Err`），會在該作用域遮蔽型別。
- **可讀性優先、少用語法糖**（新程式與重構皆適用；重構時效果必須完全相同）：
  - 一律寫出完整型別，例如 `Result<std::string> reply = ReadLine(...)`、`for (const TestResult& r : results)`。`auto` 只用在型別寫不出來的地方；需要具名的 lambda 時，優先改成獨立函式，或用已有的 `std::function` 別名宣告（如 `const Setup setSpeed = ...`）。
  - 不為了少打字而定義型別別名（如 `using R = Result<...>`）。代表領域概念的別名可以保留：`Bytes`、`Trace`、`Logger`、`Iteration`、`Setup`。
  - 判斷式寫明比較對象，如 `p != nullptr`、`count(k) != 0`、`*p != '\0'`，不依賴隱式轉 bool。成功與否一律用 `.Ok()`。
  - 三元運算子只用在簡單取值；有 `&&`/`||` 混用或分支裡還有邏輯時，改寫成 `if`。

## 4. 修改同步檢查清單（Checklist）
修改特定功能時，**必須同步更新**以下所有對應檔案：
- **修改協定或新增指令**：`protocol.h` → `device_node.h/.cpp` → `mock_device.cpp` → `docs/PROTOCOL.md` → `firmware/common/src/bt_cmd.c`（與各板子的 `bt_hw` 實作）→ `firmware/README.md`。
- **新增或修改測項**：`protocol.h` → `device_node` → `mock_device.cpp` → `test_runner.cpp` → `main.cpp`（`MakeOptions()` 與 help 文字）→ `README.md`（測項表、預設參數表、「預設共 N 項」總數）→ `docs/OPEN_ITEMS.md`。
- **更新 `docs/OPEN_ITEMS.md`**：此檔為待確認事項的唯一正本，不在 Claude Project 或其他地方維護副本；只需修改 repo 內這份。

## 5. 編譯與驗證流程（無硬體環境）
1. **雙編譯器零警告檢查**：新增或修改程式碼後，**必須同時用 `g++`（Qt MinGW）與 MSVC 14.29.30133 編譯**，確認無任何 warning。本機沒有 clang++；下列工具不在 PATH 上，需用完整路徑：
   - g++ 11.2：`C:\Qt\Tools\mingw1120_64\bin`
   - Ninja：`C:\Qt\Tools\Ninja`（CMake 在 `C:\Qt\Tools\CMake_64\bin`，已在 PATH）
   - MSVC：`C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat`，要加 `-vcvars_ver=14.29` 才會選到 14.29.30133（預設是較新的版本）
   - MSVC 的 `D9025`（`/W3` 被 `/W4` 覆寫）是 CMake 預設旗標造成的命令列警告，不是程式碼問題，可忽略；`C4xxx` 編譯警告必須為零。
2. **Build 目錄位置**：務必建在 scratchpad，**不要放進專案目錄**；兩個編譯器各用獨立目錄（`<scratchpad>/build`、`<scratchpad>/build-msvc`）。
3. **執行雙重測試**（每次修改測項後皆須執行，在專案根目錄下，Git Bash）：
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

   <scratchpad>/build/boardtest selftest                      # 預期：全 PASS（USB 為 SKIP）
   <scratchpad>/build/boardtest selftest --inject-fault       # 預期：出現 FAIL，且退出碼為 0
   <scratchpad>/build-msvc/boardtest selftest
   <scratchpad>/build-msvc/boardtest selftest --inject-fault
   ```
   - 不要用 `cmd //c "\"...vcvars64.bat\" ... && ..."` 這種單行寫法：Git Bash（MSYS）會把引號轉義弄壞，cmd 找不到檔案。
   - Qt 附帶的 CMake 3.30 不認得 VS 18，無法改用 Visual Studio generator 來省掉 vcvars。
   - `selftest` 兩個編譯器都要跑。同一個 `--seed` 在 g++ 與 MSVC 產生的隨機資料不同（`std::uniform_int_distribution` 實作不同），比對輸出時只能拿同一個編譯器的結果相比。
   - 重構這類「功能不變」的修改，要用修改前的版本另外 build 一份，比對 `selftest`、`--inject-fault` 與 `--verbose` 的輸出是否逐位元組相同。
4. **排版**：程式碼一律以 repo 的 `.clang-format`（與 MCUControllerCPP 共用）排版，結果必須和 VS Code 存檔時的自動格式化（`editor.formatOnSave` + cpptools）一致，否則使用者存檔就會產生無關的 diff。
   - 修改 `.cpp` / `.h` 後，對改到的檔案**整檔**跑 clang-format，不要只格式化部分行，也不要為了保留手排風格而跳過。
   - clang-format 不在 PATH 上，用 VS Code cpptools 附帶的版本（`%USERPROFILE%\.vscode\extensions\ms-vscode.cpptools-*-win32-x64\LLVM\bin\clang-format.exe`），或在 PowerShell 執行 `.\format-all.ps1`（格式化所有追蹤中的原始碼）。
   - 檢查方式：`clang-format -style=file <file> | cmp - <file>` 沒有差異才算完成；純排版的 commit 要確認去掉空白後內容與前一版相同。
   - 不要修改 `.clang-format` 來配合手排風格。
5. **回報原則**：回報驗證結果時，必須明確註明「僅於模擬板（Mock）驗證，尚未經真實硬體與時序測試」。

## 6. 硬體與平台備忘
- `SerialPort` 僅實作 Win32 API，非 Windows 平台呼叫 `Open()` 會回傳 `NotSupported`（僅能執行 `selftest` 與 `--mock`）。
- Arduino `Wire` 緩衝區上限 32 bytes（I2C 預設最大長度 32）；開序列埠會觸發自動 reset（`--reset-delay` 預設 2000 ms）。
- 基準驗證（兩塊 DUE 互測；無法準備第二塊 DUE 時跳過，直接以 DUE 測 DUT；不採用單塊 DUE 自己對接）尚未執行。DUE 與 STM32 同為 3.3V，可直接互接。
