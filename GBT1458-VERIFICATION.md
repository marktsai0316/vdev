# VDEV 硬體識別碼更新

- 目前的 AML、ASL、INF 及兩套 Windows VM 測試都使用 `GBT1458`；INF 沒有舊 ID 的備援配對。
- ACPICA：SSDT 編譯零錯誤、零警告，AML 表頭長度與 checksum 正確；`\_SB.VDEV._HID` 回傳 `GBT1458`、`\_SB.VDEV.GTMP` 回傳 `42`。C 回傳解析測試通過。
- Linux 的 PowerShell 7.4.22：原有 42 項回歸斷言通過；另外確認裝置比對樣式接受新 ID、拒絕舊 ID。
- INF 除硬體識別碼外逐位元相同；驅動和服務原始碼、Service SID、ACL 均未更動。沒有在 Windows VM 安裝或實測枚舉、綁定、存取權限。
- `gbt1458.diff` 可套用至上次的 VM 內一鍵測試交付版；`changes.diff`、`vm-oneclick.diff` 為保留的歷史差異，仍顯示當時的舊硬體 ID。
