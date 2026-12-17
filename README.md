# VDEV 0.2.0：Windows VM 模擬讀寫

以一個不碰真實硬體的 SSDT 驗證：Windows 11 x64 的指定服務能透過 KMDF 讀取 ACPI 方法，而非授權程式不能直接開啟裝置。Windows 11 21H2／24H2 是 INF 瞄準範圍與本版建置目標，不代表已在這些版本實測。

```text
VdevReader（LocalService + 專屬 Service SID）
   → PnP 裝置介面 ACL → KMDF
     ├─ GTMP 唯讀：ACPI.sys → \_SB.VDEV.GTMP() → 42
     └─ 模擬暫存器：單一驅動記憶體 byte，與 ACPI／物理 I/O 無關
```

- `firmware/vdev.asl`：測試用 `_HID=GBT1458`，不要作為量產識別碼。沒有 WMI、EC、I/O port、MMIO 或硬體寫入。
- `driver/`：INF 只對同一個 `VdevReader` SID 開放 `GENERIC_READ` 和模擬寫入所需的 `FILE_WRITE_DATA`，不開放其他帳號或 `GENERIC_WRITE`。寫入需使用具寫權的 handle；沒有任意 port、地址、長度、寬度或 ACPI 方法的參數。
- 模擬暫存器初值 `0xA0`，一個裝置實例一個 byte；只有低四位可寫。寫入 `0x00` 到 `0x0F`，超出範圍直接拒絕，保留高四位。此參數是測試值，不是 port 位址。服務會從原值切換到不同的測試值、讀回並還原。
- `service/`：SCM 服務啟動時執行固定測試，全部通過才回報 Running。沒有管線、網路或一般使用者介面；獨立的 `--probe-denied` 只測試開啟裝置介面。
- 裝置 ACL 是為了限制一般直接存取，不防能任意修改服務、驅動、韌體或權杖的管理員。VM 檢查不等於量產安全認證。

## 1. 建置（在 Windows x64）

準備 Visual Studio 2022 的 C++ 工具、相符版本的 Windows SDK／WDK（含 VS 整合及 Inf2Cat）、ACPICA `iasl.exe`。建議使用 SDK／WDK 26100 系列。從 **x64 Native Tools Command Prompt for VS** 開啟 PowerShell 並切到專案根目錄：

```powershell
.\scripts\build.ps1 -Iasl 'C:\Tools\ACPICA\iasl.exe' -Inf2Cat 'C:\Path\To\x64\Inf2Cat.exe'
```

腳本會先核對 `sc.exe showsid VdevReader` 與 INF 的 SID，再產生 `out\build-…\firmware\vdev.aml`、`driver\vdev.sys`／`vdev.inf`／`vdev.cat` 及 `service\vdev-reader.exe`。檔案未簽署，腳本不會安裝服務或修改開機設定。若 PowerShell 阻擋下載檔，先檢閱原始碼，再依你的 VM 或組織政策允許執行。

## 2. 準備可還原的 Windows 11 測試 VM

1. 先建立 VM 快照，不刷實機 BIOS。若用 QEMU，在**已能正常開機的 VM 設定**加上 `-acpitable file=/absolute/path/vdev.aml`，再冷開機；不要以 Windows 登錄檔覆蓋功能一定能新增 SSDT 為前提。
2. 依 [Microsoft 的測試簽署流程](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/test-signing-driver-packages)在測試 VM 使用自己的測試憑證。先簽 `vdev.sys`，重新以 `Inf2Cat /driver:<套件目錄> /os:10_CO_X64,10_GE_X64 /uselocaltime` 產生 catalog，再簽 `vdev.cat`；最後核對簽章與信任鏈。只在測試 VM 套用必要的測試簽署與重啟。不要改實體主機的 Secure Boot 設定，不要把簽署私鑰放進發行包。
3. 確認 Windows 確實枚舉 ACPI 裝置，再安裝已測試簽署的 INF。將套件與服務放在標準使用者不可寫入的管理員控管目錄。以下命令為 VM 範例，請依實際路徑調整，先確認沒有同名服務：

```powershell
Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\GBT1458\*'
pnputil.exe /add-driver 'C:\VdevLab\driver\vdev.inf' /install
sc.exe create VdevReader type= own start= demand obj= 'NT AUTHORITY\LocalService' binPath= 'C:\VdevLab\service\vdev-reader.exe'
sc.exe sidtype VdevReader unrestricted
sc.exe qsidtype VdevReader
sc.exe showsid VdevReader
```

上面用的服務路徑不含空白。服務名稱須與 INF 的 SID 一致；勿改成 LocalSystem 或開放 ACL 來讓測試通過。若枚舉找不到裝置，先修正 VM 的 ACPI table 注入，**不要**用 `ROOT\` 模擬裝置替代。

> 若從舊硬體 ID 更新：用這版 `verified-aml/vdev.aml` 冷開機，並安裝以新 INF 重新建立 catalog 且簽署的驅動套件。確認 Windows 枚舉的是 `ACPI\GBT1458`，不是舊裝置或快照還原的狀態。先在測試 VM 驗證，不刷實機 BIOS。量產整合前須確認此 ID 不與既有 ACPI 裝置衝突。

若已安裝前一版 `GBT1458`，SSDT／AML 不用換；請用 **同一版 0.2.0 的簽署驅動套件和服務 EXE** 搭配測試。舊版唯讀 INF 或舊服務 EXE 不能作為這版的通過依據。

## 3. 由小到大驗證

```bash
# Linux：ASan/UBSan 的回傳解析器測試；PATH 有 iasl/acpiexec 時加跑 AML。
bash tests/run-host-tests.sh
```

```powershell
# Windows VM，提升權限的 PowerShell；啟動服務並驗證，測試後停止這次啟動的服務。
.\scripts\test-windows.ps1 -Phase Service -ReaderExe C:\VdevLab\service\vdev-reader.exe

# 另外以標準使用者登入 VM，執行拒絕測試；拒絕碼必須是 ERROR_ACCESS_DENIED。
.\scripts\test-windows.ps1 -Phase Denied -ReaderExe C:\VdevLab\service\vdev-reader.exe
```

正向測試包含固定值 42、未知 IOCTL、錯誤緩衝區、模擬暫存器寫入讀回與還原、非法值不改狀態，以及唯讀 handle 不可寫入。一般帳號的讀取開啟、寫入開啟、讀寫開啟都須回傳拒絕。負向測試把「裝置不存在／驅動沒啟動」列為無法判定，不當成拒絕通過。有需要可以再用普通提升權限的管理員程序重跑 Denied，單純特權不應等同取得服務 SID；結果仍須實測。完成後還原 VM 快照。

服務啟動失敗可用 `sc.exe query VdevReader` 檢查服務專屬代碼：10 開啟裝置失敗；11 查詢失敗；12 回傳格式或值不符；13 未知 IOCTL 未按預期拒絕；14 非空輸入未按預期拒絕；15 輸出過短未按預期拒絕；16 無法建立停止事件；17 模擬暫存器讀取或固定高位錯誤；18 唯讀 handle 測試失敗；19 模擬寫入／讀回不符；20 非法輸入檢查失敗；21 還原驗證失敗。


### Windows VM 內一鍵測試

在已注入 SSDT、安裝已測試簽署的驅動、設定好 `VdevReader` 且服務為 **Stopped** 的 Windows 11 x64 VM 內執行。先準備一個啟用的本機標準測試帳號（例如 `VdevProbe`，不可加入 Administrators，VM 政策必須允許該帳號以批次工作登入）。專案腳本與服務 EXE 請放在管理員控管目錄，標準帳號不可修改。以提升權限的 **64 位元 Windows PowerShell 5.1** 執行：

```powershell
.\scripts\test-vm-oneclick.ps1 -ReaderExe C:\VdevLab\service\vdev-reader.exe -ProbeUser VdevProbe
```

依序驗證：裝置枚舉 → 驅動綁定和狀態 → **已綁定**的 INF 與服務 SID → 服務讀到 `42`、模擬暫存器通過讀寫與還原，且拒絕不合法的請求 → 標準帳號直接開啟時收到 `ERROR_ACCESS_DENIED`。最後一關由臨時工作排程以該帳號的 S4U 身分執行，不讀取或保存密碼；若 VM 政策禁止批次登入，會回報未通過，不會替你改政策。工作有逾時，腳本只清理這次建立的排程，不刪除檔案。

只有全部通過才回傳結束碼 `0`。失敗回傳 `1`，JSON 會標明檢查階段。報告同時輸出到主控台，並在測試目錄建立後儲存至 `%ProgramData%\VdevLab-<run-id>\result.json`。測試目錄保留；只有管理員與 SYSTEM 可以寫入，指定帳號僅有執行所需的讀取權。腳本不安裝驅動、建立帳號、改服務設定或改 VM 開機設定。若要逐關除錯，可用上方的兩階段測試。

## 參考

- [Microsoft：無參數的 ACPI Control Method](https://learn.microsoft.com/en-us/windows-hardware/drivers/acpi/evaluating-a-control-method-without-input-arguments)
- [Microsoft：KMDF 裝置存取控制](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/controlling-device-access-in-kmdf-drivers)
- [Microsoft：KMDF 版本](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/kmdf-version-history)
- [QEMU：ACPI table 參數](https://www.qemu.org/docs/master/system/qemu-manpage.html)

一鍵測試所用的排程行為：[Microsoft Task Scheduler S4U 登入類型](https://learn.microsoft.com/windows/win32/api/taskschd/ne-taskschd-task_logon_type)。

此版僅用於 Windows VM。未啟用下節選項的一般建置，不含 Port 80 或其他硬體 I/O 寫入路徑。

## WMBB Buffer 往返驗證（僅測試 VM）

- AML `WMBB` 保留 `Serialized`，接受 `Integer 0`（實例）、`Integer 1`
  （方法 ID）、四位元組 `Buffer`，並回傳該 Buffer。無效的型別、實例、
  方法 ID 或長度回傳空 Buffer。不涉及 WMI 註冊、MOF 或 OEM 硬體操作。
- KMDF 固定傳入 `11 22 33 44`；只接受一個型別、長度與內容都正確的
  回傳 Buffer。既有 `VDEV_IOCTL_WMBB_READ` 不收輸入，成功仍回傳
  `UINT32 0`；錯誤由驅動回報。Service SID ACL 不變。
- 用原始碼成對重建 SSDT、driver 及配套服務。不要使用
  `verified-aml/vdev.aml` 的舊快照來測 WMBB；務必把新 AML 裝入測試 VM
  並冷開機，確認實際綁定的是同版驅動。正常啟動服務就會跑 WMBB 自測；
  失敗回報服務代碼 26。若不確定載入版本，單看服務啟動不算 Buffer 路徑驗證。
- Linux 主機跑 `bash tests/run-host-tests.sh`；安裝 ACPICA 的 `iasl`
  與 `acpiexec` 後會驗證 AML 正反例，並一起回歸 GTMP = 42。

## 選用：QEMU Port 0x80 直接寫入測試

**只用於可還原的 x86-64 QEMU Windows VM。** 一般建置不包含此 IOCTL 或埠寫入。
選用版由 VdevReader 每次成功啟動自我測試時觸發一次，經既有裝置 ACL 及
需要寫入權限的獨立 IOCTL，讓 KMDF 對已分配的 I/O `0x80` 寫入固定一個位元組
`0xD7`。請求沒有參數，不經 ASL 方法。測試 SSDT 的 `_CRS` 只宣告資源；
`GTMP` 仍是原本的唯讀路徑。沒有精確匹配的資源時不碰埠。

1. 依前述 Windows x64 建置與簽署流程，這次在 `build.ps1` 命令另加
   `-EnableQemuPort80`。同批輸出的 AML、已簽署驅動套件和服務 EXE 必須配對。
   不要同時注入兩份 VDEV SSDT。只在 VM 快照中安裝，不刷實機。
2. 使用具文字 trace log 後端的 QEMU PC 機型。先以
   `qemu-system-x86_64 -trace help` 確認列出 `memory_region_ops_write`。
   在既有正常開機的 VM 設定加下列參數（若已有 VDEV `-acpitable` 請替換），
   為本輪使用新 trace 檔，不另加會搶占同一埠的 debugcon：
   ```bash
   -acpitable file=/absolute/path/to/lab/vdev.aml \
   -trace enable=memory_region_ops_write -D /absolute/path/to/port80.trace
   ```
   QEMU 的 PC 機型已有 `ioport80` 區域；若機型沒有該區域、trace 格式不同、
   或 Windows 沒分配該埠，不能判定通過。
3. VM 開機待穩定後、執行服務測試前，在 QEMU 主機記下 trace 的位元組長度：
   ```bash
   trace=/absolute/path/to/port80.trace
   offset=$(wc -c < "$trace")
   ```
   在 VM 的提升權限 PowerShell 執行（服務原先需為 Stopped）：
   ```powershell
   .\scripts\test-windows.ps1 -Phase Service -ReaderExe C:\VdevLab\service\vdev-reader.exe
   ```
   服務專屬代碼 22 代表 Port 80 驗證失敗；請以
   `sc.exe query VdevReader` 查看，不要手動放寬 ACL 或強制使用未分配的埠。
   回到主機，在 trace 落盤後執行：
   ```bash
   python3 tests/check-port80-trace.py "$trace" "$offset"
   ```
   只有 VM 的服務測試通過，且本輪 trace 恰好出現一次 `ioport80` 的 8-bit
   `0xD7` 寫入，才算通過。其他活動或缺資料需另行排查，不用 I/O 埠讀回當證據。
   也應照既有流程以標準使用者跑 Denied 測試，確認裝置 ACL 未放寬。
   負向對照：只在可還原 VM，用原版 AML（不宣告 `_CRS`）替換測試 SSDT，
   確認同一套選用版服務無法通過且 trace 沒出現測試碼。
   建議縮短 trace 擷取區間，以免通用記憶體 trace 產生過大檔案。

參考：[Microsoft KMDF 轉譯資源](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/raw-and-translated-resources)、
[QEMU PC 埠處理器](https://github.com/qemu/qemu/blob/master/hw/i386/pc.c)。

## 選用：CPU MSR／CPUID 診斷

兩項可獨立開啟，預設都不建入。先在可還原的 Windows 11 x64 VM 測試。
不需要改 AML 或 INF，也不需要啟用 Port 80。沿用 VdevReader 的裝置 ACL，
不對一般應用程式開放裝置。所有欄位為 Windows x64 小端序。

| 建置選項 | IOCTL | 輸入／輸出 | 行為 |
|---|---|---|---|
| `-EnableQemuMsr` | `VDEV_IOCTL_MSR_TSC_READ` | 0／8 bytes | 只讀 IA32_TSC（0x10）。先確認 GenuineIntel、基本 leaf 1 與 TSC、MSR 功能位元；不支援則失敗，不回傳假值。 |
| `-EnableQemuMsr` | `VDEV_IOCTL_MSR_SIM_READ` | 0／8 bytes | 讀取每個裝置獨立的 64-bit 模擬值，重建裝置後初始化為 0。 |
| `-EnableQemuMsr` | `VDEV_IOCTL_MSR_SIM_WRITE` | 8／0 bytes | 只寫入驅動記憶體，需有寫入權限的 handle，不執行 WRMSR。 |
| `-EnableQemuCpuid` | `VDEV_IOCTL_CPUID_READ` | 0／32 bytes | 固定依序回傳 leaf 0 與 1，各為 EAX、EBX、ECX、EDX 四個 32-bit 欄位。 |

CPUID 廠牌字串使用 leaf 0 的 EBX、EDX、ECX 順序；raw 回傳欄位不重排。
CPUID 不限 Intel 廠牌；**只有固定 MSR 唯讀路徑**限制 Intel。
虛擬機呈現的 CPUID 與 TSC 是 guest 所見，不代表實體主機的識別或暫存器值。
不接受外部 MSR index、CPUID leaf/subleaf 或實體寫入請求。

1. 主機回歸：`bash tests/run-host-tests.sh`，會檢查 CPUID 功能位元與兩項介面長度。
2. 從 Windows x64 建置環境執行（路徑依實際環境替換）：
   ```powershell
   .\scripts\build.ps1 -Iasl 'C:\Tools\ACPICA\iasl.exe' -Inf2Cat 'C:\Tools\Inf2Cat.exe' -EnableQemuMsr -EnableQemuCpuid
   ```
   依前述 VM 流程測試簽署，且服務與驅動必須使用同一批建置輸出。
3. 在 VM 執行 `scripts/test-windows.ps1 -Phase Service -ReaderExe <path>`；
   服務會確認 CPUID 廠牌與使用者模式讀取一致，檢查 MSR 讀取的回傳長度、
   模擬值寫入／讀回／還原，以及唯讀 handle 與錯誤輸入被拒絕。
   用標準帳戶執行 Denied 測試，確認裝置 ACL 不變。
   服務代碼：23 為 TSC 讀取測試失敗，24 為模擬 MSR 測試失敗，25 為 CPUID 測試失敗。
   這是服務自我測試，不是另外開放的 CLI 或網路介面。

參考：[Intel SDM](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)、
[Microsoft 高權限驅動安全指引](https://learn.microsoft.com/zh-tw/windows-hardware/drivers/driversecurity/driver-security-dev-best-practices)。

## 直接查詢 CPU（不需要驅動程式）

在 Windows x64 終端，切到含 `vdev-reader.exe` 的目錄，以一般使用者執行：

```powershell
.\vdev-reader.exe --cpu-id
```

輸出廠牌字串、Family、Model、Stepping，以及 TSC／MSR 支援旗標。
一般建置就包含此指令，不需開啟診斷旗標、啟動服務或安裝驅動程式。
查詢只執行使用者模式的 CPUID leaf 0／1，不讀寫 MSR。
在 VM 或混合核心 CPU 上，結果是來賓／當下取樣的邏輯處理器所見，
不是全核心清單。結束碼：0 成功，1 輸出錯誤，2 找不到 leaf 1。

依 [Microsoft CPUID 內建函式](https://learn.microsoft.com/zh-tw/cpp/intrinsics/cpuid-cpuidex?view=msvc-170)、
[Intel SDM](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)
與 [AMD CPUID 規格](https://www.amd.com/content/dam/amd/en/documents/archived-tech-docs/design-guides/25481.pdf) 實作。

## 選用：VM I/O 埠與記憶體模擬

兩項預設關閉，可從 Windows x64 WDK 建置環境各自啟用。
使用下列 MSBuild 命令時可省略不需要的選項；建置與測試簽署仍依本文件前述 VM 流程。

```powershell
msbuild .\driver\vdev.vcxproj /t:Build /p:Configuration=Release /p:Platform=x64 /p:VdevQemuIoSim=true /p:VdevQemuMemSim=true
```

| 選項與 IOCTL | 輸入 | 輸出 |
|---|---|---|
| `VdevQemuIoSim`：`VDEV_IOCTL_IO_SIM_READ` | 2-byte 小端序埠索引 | 1-byte 模擬值 |
| `VdevQemuIoSim`：`VDEV_IOCTL_IO_SIM_WRITE` | 2-byte 小端序埠索引 + 1-byte 值 | 無 |
| `VdevQemuMemSim`：`VDEV_IOCTL_MEM_SIM_READ` | 8-byte 小端序 offset + 4-byte 小端序讀取長度 | 恰好指定長度，1–256 bytes |
| `VdevQemuMemSim`：`VDEV_IOCTL_MEM_SIM_WRITE` | 8-byte 小端序 offset + 4-byte 小端序資料長度 + 1–256 bytes 資料 | 無，須具寫入權限 |

模擬埠 `0x0000–0xFFFF` 各自有一個 RAM 位元組，初值皆為零；同一裝置內，
模擬 `0x80` 與真實 I/O 路徑完全獨立。模擬記憶體每裝置 4 KiB，
內容只包含驅動初始化的測試資料，offset 從零起算；跨界或輸出長度不符就拒絕。
沒有實體位址、任意 MMIO 或任何存取控制變更；寫入只改模擬區。
READ／WRITE 的標頭都是 12 bytes：byte 0–7 為 offset，byte 8–11 為 length；
WRITE payload 從 byte 12 開始。IOCTL 編號不變，但舊 8-byte 標頭不再支援，
請用同一新版重建驅動與呼叫端。

硬體 I/O 白名單只有原本的 QEMU Port 80 專用 IOCTL：已分配的 `0x80`、
固定 1-byte 寫入 `0xD7`，無參數、無硬體讀回。僅啟用任一或兩項 RAM 模擬
不會啟用硬體埠；硬體版仍需原先的獨立旗標及 PnP 資源。

主機回歸：`bash tests/run-host-tests.sh`。這會檢查全部 65,536 個模擬埠、
白名單、記憶體邊界、寫入後讀回及拒絕後內容不變。
在 Windows VM 用 `scripts/build.ps1 -EnableQemuMemSim` 加上既有工具路徑參數，
一次建置驅動與服務自測，再執行 `scripts/test-windows.ps1 -Phase Service -ReaderExe <path>`。
記憶體自測會檢查唯讀 handle 被拒、越界拒絕與資料還原，失敗回報服務代碼 27。
I/O 埠模擬仍未加入服務自測。勿為了測試放寬 ACL。
