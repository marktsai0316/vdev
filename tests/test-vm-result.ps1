#Requires -Version 5.1
# 檢查結果判定、INF 權限及腳本解析，不呼叫 Windows 裝置。
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $root 'scripts/vm-test-result.ps1')
$count = 0
function Assert-Equal($Actual,$Expected,[string]$Name) {
    if ($Actual -cne $Expected) { throw "$Name : expected $Expected, got $Actual" }
    $script:count++
}
$checks = @{
    device='PASS'; driver='PASS'; serviceSid='PASS'
    authorized='PASS'; standardUserDenied='PASS'
}
Assert-Equal (Get-VdevResultVerdict $checks $true) 'PASS' 'all checks passed'
Assert-Equal (Get-VdevResultVerdict $checks $false) 'NOT_PASS' 'cleanup failed'
foreach ($key in @($checks.Keys)) {
    foreach ($invalid in @('NOT_RUN','NOT_PASS','pass')) {
        $variant = $checks.Clone()
        $variant[$key] = $invalid
        Assert-Equal (Get-VdevResultVerdict $variant $true) 'NOT_PASS' "$key=$invalid"
    }
    $missing = $checks.Clone()
    $missing.Remove($key)
    Assert-Equal (Get-VdevResultVerdict $missing $true) 'NOT_PASS' "missing $key"
}
Assert-Equal (Get-VdevProbeOutcome 0) 'pass' 'access denied'
Assert-Equal (Get-VdevProbeOutcome 2) 'unexpected-access' 'unauthorized opened the device'
Assert-Equal (Get-VdevProbeOutcome 3) 'open-error-not-access-denied' 'device missing or other Win32 error'
Assert-Equal (Get-VdevProbeOutcome 20) 'wrong-account-or-admin-token' 'wrong token'
Assert-Equal (Get-VdevProbeOutcome 21) 'probe-could-not-start-or-returned-unexpected-result' 'bad probe'
Assert-Equal (Get-VdevProbeOutcome 2147943785) 'task-did-not-complete-probe' 'batch logon denied'
# 測試正式 INF 與多種不符合白名單的權限設定。
$sid = 'S-1-5-80-4007385617-818084031-558241194-669154211-683232398'
$inf = Get-Content (Join-Path $root 'driver/vdev.inf') -Raw
Assert-Equal (Test-VdevInfAcl $inf $sid) $true 'released ACL'
Assert-Equal (Test-VdevInfAcl $inf.Replace("`n","`r`n") $sid) $true 'CRLF ACL'
Assert-Equal (Test-VdevInfAcl $inf '') $false 'no SID'
Assert-Equal (Test-VdevInfAcl $inf ($sid + '0')) $false 'different SID'
Assert-Equal (Test-VdevInfAcl $inf.Replace('GR;;;','GA;;;') $sid) $false 'excess rights'
Assert-Equal (Test-VdevInfAcl $inf.Replace($sid+')',$sid+')(A;;GR;;;BU)') $sid) $false 'additional ACE'
Assert-Equal (Test-VdevInfAcl $inf.Replace('0x00000002;;;','GW;;;') $sid) $false 'broader write rights'
Assert-Equal (Test-VdevInfAcl $inf.Replace('(A;;0x00000002;;;' + $sid + ')','') $sid) $false 'old read-only ACL'
Assert-Equal (Test-VdevInfAcl $inf.Replace('0x00000002;;;' + $sid,'0x00000002;;;BU') $sid) $false 'write granted to another SID'
Assert-Equal (Test-VdevInfAcl ($inf + "`n" + $inf) $sid) $false 'extra Security directives'
# 解析所有 PowerShell 腳本，並單獨編譯內嵌 SCM 互通程式。
$parsePaths = Get-ChildItem (Join-Path $root scripts) -Filter '*.ps1'
foreach ($file in $parsePaths) {
    $tokens = $null; $errors = $null
    [Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$tokens,[ref]$errors) | Out-Null
    Assert-Equal @($errors).Count 0 ('parser: ' + $file.Name)
}
$wrapper = Get-Content (Join-Path $root 'scripts/test-vm-oneclick.ps1') -Raw
$interop = [regex]::Match($wrapper, "(?s)Add-Type -TypeDefinition @'\r?\n(?<c>.+?)\r?\n'@")
Assert-Equal $interop.Success $true 'SCM interop source exists'
Add-Type -TypeDefinition $interop.Groups['c'].Value
Assert-Equal ([VdevVmScm] -as [type]).Name 'VdevVmScm' 'SCM interop source compiles'
Write-Host "PASS: $count assertions (policy and PowerShell parser; not native VM I/O)."
