# Executed by Task Scheduler as a pre-created local standard account.
param([Parameter(Mandatory=$true)][string]$ExpectedSid)
$ErrorActionPreference = 'Stop'
try {
    # 先確認實際執行者是指定標準帳戶，再測裝置的直接存取。
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    $adminSid = 'S-1-5-32-544'
    if ($identity.User.Value -ne $ExpectedSid -or $identity.IsSystem -or
        $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator) -or
        $adminSid -in @($identity.Groups | ForEach-Object Value)) { exit 20 }
    $exe = Join-Path $PSScriptRoot 'vdev-reader.exe'
    # WinPS can turn a native stderr record into a terminating error under Stop.
    # Exit codes, not text, are the contract of the released probe.
    $ErrorActionPreference = 'Continue'
    & $exe --probe-denied
    # 原樣回報已定義的測試結束碼；其餘視為無法完成驗證。
    $probe = $LASTEXITCODE
    if ($probe -in @(0,2,3)) { exit $probe }
    exit 21
} catch { exit 21 }
