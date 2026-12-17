# VDEV 0.1.0 驗證紀錄

## 已驗證

- Debian Linux + ACPICA 20250404：以 `iasl -we` 編譯 SSDT，0 錯誤、0 警告；`acpiexec` 執行 `\_SB.VDEV.GTMP` 得到 `0x2A`（42）。
- Linux：使用 ASan／UBSan 跑回傳解析器，正確回應、20 種截斷長度、16 個標頭位元組異常及空指標等測試通過。
- 在 Linux 使用 Clang／LLD、正式 Microsoft WDK 26100 與 KMDF 1.33 標頭／函式庫交叉編譯、連結驅動成功，確認為 AMD64 原生 PE，匯入 WDFLDR.SYS／ntoskrnl.exe。
- Windows Service 使用 LLVM-MinGW x64 交叉編譯、連結成功，確認為 AMD64 Windows 主控台 PE。
- 交付的新增檔案 diff 可套用至空目錄；ZIP 未包含測試憑證、私鑰、驅動二進位檔或第三方工具。

## 尚未驗證

尚未在 Windows VM 執行 MSBuild／Inf2Cat、簽署或安裝驅動；沒有原生 Windows 的裝置枚舉、ACPI I/O、Service SID 授權或一般帳號拒絕測試結果。先按照 README 的 VM 流程完成這些驗證，再判定是否可以進入硬體整合。Linux 的結果不等於 Windows 驅動已成功載入。
