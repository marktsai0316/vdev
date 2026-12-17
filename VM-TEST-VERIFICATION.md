# VM 內一鍵測試：驗證紀錄

- Debian + Microsoft PowerShell 7.4.22：`pwsh -NoProfile -File tests/test-vm-result.ps1` 共 42 項斷言通過。包含已交付 INF、錯誤 SID、額外 ACE、缺少測項、錯誤的探測結果、PowerShell 語法及 SCM 互通程式碼編譯。
- 新增四個 PowerShell 檔案（含回歸測試）、本紀錄並更新 README。原有驅動、INF、服務、ASL／AML、建置腳本和兩階段測試均與 VDEV 0.1.0 原交付版逐檔相同。
- `vm-oneclick.diff` 可在原交付版根目錄用 `git apply --check vm-oneclick.diff` 核對，或以更新後的 ZIP 整包使用；不要對已更新的根目錄重複套用。
- **未在 Windows 11 VM 執行**：尚無真實 PnP、SCM、Task Scheduler S4U 或裝置存取控制的測試結果。Linux 測試不代替 Windows VM 的端對端驗證。
