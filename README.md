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

此版僅用於 Windows VM。沒有存取實體 I/O port、MMIO 或其他硬體暫存器的程式路徑。
