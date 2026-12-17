# VDEV 0.2.0 Windows VM 模擬暫存器驗證

- 主機 ASan／UBSan：ACPI 回傳解析測試通過；模擬暫存器以全部 65,536 組「原值 × 寫入值」驗證合法值、保留位元及拒絕值不會改變狀態。
- ACPICA 編譯成功並執行 GTMP 得到 42；編出的 AML 與既有 GBT1458 版逐位元相同。
- PowerShell 7.4.22（Linux）45 項斷言通過，包括 ACL 應只開放原 SID 的最小寫入權、其他 SID 和過寬權限不通過，以及指令碼語法檢查。
- Linux 使用 Clang／LLD 與正式 WDK 26100／KMDF 1.33 交叉編譯連結 Windows x64 驅動；服務使用 LLVM-MinGW 交叉編譯連結 Windows x64 EXE。ZIP 不含未簽署的驅動或服務執行檔。
- 沒有在 Windows VM 安裝或執行。裝置 ACL 的實際套用、IOCTL 存取權和 S4U 一鍵測試仍須原生 Windows 11 VM 驗證。尚未推送 GitHub。
- `vm-sim.diff` 可套用至 GitHub GBT1458 版 `ba597fd`。既有 `VERIFICATION.md`、`VM-TEST-VERIFICATION.md`、`GBT1458-VERIFICATION.md` 是 0.1.0 的歷史驗證。
