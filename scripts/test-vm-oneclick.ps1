#Requires -Version 5.1
#Requires -RunAsAdministrator
# 在已準備好的 Windows 測試 VM 中驗證裝置、服務與標準帳戶拒絕路徑。
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$ReaderExe,
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z0-9_.-]{1,20}$')][string]$ProbeUser,
    [ValidateRange(10,180)][int]$TimeoutSec = 45
)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -ne 'Desktop' -or -not [Environment]::Is64BitProcess) {
    throw 'Run in elevated 64-bit Windows PowerShell 5.1 in the VM.'
}
. (Join-Path $PSScriptRoot 'vm-test-result.ps1')

# 透過 SCM API 讀取服務 SID 類型，不依賴本機化的命令輸出。
function Get-VdevSidType {
    if (-not ('VdevVmScm' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class VdevVmScm {
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern IntPtr OpenSCManager(string machine, string db, uint access);
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern IntPtr OpenService(IntPtr scm, string name, uint access);
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool QueryServiceConfig2(IntPtr service, uint level, out uint value,
                                                       uint size, out uint needed);
    [DllImport("advapi32.dll")]
    private static extern bool CloseServiceHandle(IntPtr h);
    public static uint ReadSidType(string name) {
        IntPtr scm = OpenSCManager(null, null, 1);
        if (scm == IntPtr.Zero) throw new Win32Exception();
        try {
            IntPtr service = OpenService(scm, name, 1);
            if (service == IntPtr.Zero) throw new Win32Exception();
            try {
                uint value, needed;
                if (!QueryServiceConfig2(service, 5, out value, 4, out needed))
                    throw new Win32Exception();
                return value;
            } finally { CloseServiceHandle(service); }
        } finally { CloseServiceHandle(scm); }
    }
}
'@
    }
    return [VdevVmScm]::ReadSidType('VdevReader')
}

# 測試帳戶只能讀取及執行；僅系統及管理員可修改執行目錄。
function New-VdevRunDirectory([string]$Path, [Security.Principal.SecurityIdentifier]$UserSid) {
    $acl = [Security.AccessControl.DirectorySecurity]::new()
    $acl.SetAccessRuleProtection($true,$false)
    $admin = [Security.Principal.SecurityIdentifier]::new('S-1-5-32-544')
    $system = [Security.Principal.SecurityIdentifier]::new('S-1-5-18')
    $inherit = [Security.AccessControl.InheritanceFlags]'ContainerInherit, ObjectInherit'
    foreach ($sid in @($admin, $system)) {
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new(
            $sid, 'FullControl', $inherit, 'None', 'Allow'))
    }
    $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new(
        $UserSid, 'ReadAndExecute', $inherit, 'None', 'Allow'))
    [IO.Directory]::CreateDirectory($Path, $acl) | Out-Null
}

$checks = [ordered]@{
    device='NOT_RUN'; driver='NOT_RUN'; serviceSid='NOT_RUN'
    authorized='NOT_RUN'; standardUserDenied='NOT_RUN'
}
$id = [guid]::NewGuid().ToString('N')
$task = "VdevLab-Probe-$id"
$registered = $false
$runDir = $null
$cleanupOk = $true
$failure = $null
$probeResult = $null
$phase = 'preflight'
try {
    $exe = (Get-Item -LiteralPath $ReaderExe).FullName
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'ReaderExe is not a file.' }
    if ([IO.Path]::GetExtension($exe) -ne '.exe') { throw 'ReaderExe must be an .exe file.' }
    $user = Get-LocalUser -Name $ProbeUser
    if (-not $user.Enabled -or $user.SID.Value -match '-500$') {
        throw 'ProbeUser must be an enabled dedicated local standard account.'
    }
    $adminMembers = @(Get-LocalGroupMember -SID 'S-1-5-32-544')
    if ($user.SID.Value -in @($adminMembers | ForEach-Object { $_.SID.Value })) {
        throw 'ProbeUser is directly in Administrators. Use a dedicated standard account.'
    }
    $candidate = Join-Path ([Environment]::GetFolderPath('CommonApplicationData')) "VdevLab-$id"
    if (Test-Path -LiteralPath $candidate) { throw 'Run directory unexpectedly exists.' }
    New-VdevRunDirectory $candidate $user.SID
    $runDir = $candidate

    $phase = 'device'
    $dev = @(Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\GBT1458\*')
    if ($dev.Count -ne 1) { throw "Expected one present ACPI\GBT1458, found $($dev.Count)." }
    $checks.device = 'PASS'

    # 核對實際綁定的驅動、已啟動狀態及裝置目前使用的 INF。
    $phase = 'driver'
    $instance = $dev[0].InstanceId
    $bound = (Get-PnpDeviceProperty -InstanceId $instance -KeyName 'DEVPKEY_Device_Service').Data
    $nodeStatus = (Get-PnpDeviceProperty -InstanceId $instance -KeyName 'DEVPKEY_Device_DevNodeStatus').Data
    # DN_STARTED from cfg.h: a healthy-looking/staged device alone is not evidence of start.
    if ($dev[0].Status -ne 'OK' -or $bound -ne 'Vdev' -or (([uint32]$nodeStatus -band 8) -eq 0)) {
        throw "The present ACPI device is not healthy, started and bound to Vdev (Status=$($dev[0].Status), Service=$bound, DevNodeStatus=$nodeStatus)."
    }
    $inf = (Get-PnpDeviceProperty -InstanceId $instance -KeyName 'DEVPKEY_Device_DriverInfPath').Data
    if ($inf -notmatch '^oem[0-9]+\.inf$') { throw "Unexpected bound driver INF: $inf" }
    $installedInf = Get-Content -LiteralPath (Join-Path "$env:windir\INF" $inf) -Raw
    $checks.driver = 'PASS'

    $phase = 'serviceSid'
    $shown = & "$env:windir\System32\sc.exe" showsid VdevReader
    if ($LASTEXITCODE -ne 0) { throw 'sc.exe showsid VdevReader failed.' }
    $serviceSid = [regex]::Match(($shown -join ' '),'S-1-5-80-(?:[0-9]+-){4}[0-9]+').Value
    if (-not (Test-VdevInfAcl $installedInf $serviceSid)) {
        throw 'The bound driver INF does not contain exactly the expected VdevReader lab ACL.'
    }
    if ((Get-VdevSidType) -ne 1) {
        throw 'VdevReader ServiceSidType is not UNRESTRICTED (1). See README.'
    }
    $checks.serviceSid = 'PASS'

    # 由已配置的服務執行正向測試，接著用標準帳戶驗證拒絕。
    $phase = 'authorized'
    & (Join-Path $PSScriptRoot 'test-windows.ps1') -Phase Service -ReaderExe $exe
    $checks.authorized = 'PASS'

    $phase = 'standardUserDenied'
    $copy = Join-Path $runDir 'vdev-reader.exe'
    Copy-Item -LiteralPath $exe -Destination $copy
    if ((Get-FileHash -LiteralPath $copy -Algorithm SHA256).Hash -ne
        (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash) { throw 'Probe EXE copy differs.' }
    $worker = Join-Path $runDir 'vm-denied-worker.ps1'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'vm-denied-worker.ps1') -Destination $worker
    $action = New-ScheduledTaskAction -Execute "$PSHOME\powershell.exe" -Argument (
        '-NoLogo -NoProfile -NonInteractive -File "{0}" -ExpectedSid "{1}"' -f $worker,$user.SID.Value)
    # 使用 S4U 建立受限、無須提供密碼的標準帳戶測試工作。
    $principal = New-ScheduledTaskPrincipal -UserId "$env:COMPUTERNAME\$($user.Name)" -LogonType S4U -RunLevel Limited
    $settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Seconds ($TimeoutSec + 10)) `
        -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
    Register-ScheduledTask -TaskName $task -Action $action -Principal $principal -Settings $settings | Out-Null
    $registered = $true
    # 只接受這一次排程的結果，避免把舊結果或未啟動誤判成通過。
    $previousRun = (Get-ScheduledTaskInfo -TaskName $task).LastRunTime
    Start-ScheduledTask -TaskName $task
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 250
        $state = (Get-ScheduledTask -TaskName $task).State
        $info = Get-ScheduledTaskInfo -TaskName $task
        if ($info.LastRunTime -gt $previousRun -and $state -notin @('Running','Queued')) {
            $probeResult = [long]$info.LastTaskResult
            break
        }
    } while ($timer.Elapsed.TotalSeconds -lt $TimeoutSec)

    if ($null -eq $probeResult) { throw 'Standard-account probe timed out or did not launch. Check Task Scheduler and batch logon policy.' }
    $outcome = Get-VdevProbeOutcome $probeResult
    if ($outcome -ne 'pass') { throw "Standard-account probe: $outcome (Task result $probeResult)." }
    $checks.standardUserDenied = 'PASS'
}
catch {
    if ($checks.Contains($phase)) { $checks[$phase] = 'NOT_PASS' }
    $failure = "[$phase] $($_.Exception.Message)"
}
    # 結束並移除此輪建立的排程工作，保留執行目錄與結果。
finally {
    if ($registered) {
        try {
            $state = (Get-ScheduledTask -TaskName $task).State
            if ($state -in @('Running','Queued')) { Stop-ScheduledTask -TaskName $task }
            Unregister-ScheduledTask -TaskName $task -Confirm:$false
        } catch {
            $cleanupOk = $false
            $failure = "$failure [cleanup] $($_.Exception.Message) (task $task)"
        }
    }
}
$verdict = Get-VdevResultVerdict $checks $cleanupOk
$report = [ordered]@{
    schemaVersion=1; utc=[datetime]::UtcNow.ToString('o'); verdict=$verdict
    checks=$checks; probeTaskResult=$probeResult; error=$failure
}
$json = $report | ConvertTo-Json -Depth 4
if ($runDir) {
    $reportPath = Join-Path $runDir 'result.json'
    Set-Content -LiteralPath $reportPath -Value $json -Encoding UTF8
    Write-Host "Report: $reportPath"
}
Write-Output $json
if ($verdict -ne 'PASS') { exit 1 }
exit 0
