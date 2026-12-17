[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][ValidateSet('Service','Denied')][string]$Phase,
    [Parameter(Mandatory=$true)][string]$ReaderExe
)
# 可分開執行服務正向驗證或直接開啟的拒絕驗證。
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $ReaderExe).ProviderPath
# Do not mistake the older GTMP-only service reaching Running for success.
# 先確認執行檔是支援模擬讀寫的版本，才計入測試結果。
$protocol = & $exe --protocol-version
if ($LASTEXITCODE -ne 0 -or (@($protocol) -join '') -cne 'vdev-vm-sim-2') {
    throw 'ReaderExe is not the VDEV VM simulation build.'
}
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)
$admin = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if ($Phase -eq 'Denied') {
    if ($admin) { Write-Host 'Probe is elevated; also run under a non-administrator account.' }
    & $exe --probe-denied
    if ($LASTEXITCODE -ne 0) { throw "Direct-open probe did not pass (exit $LASTEXITCODE)." }
    return
}
if (-not $admin) { throw 'The Service phase requires an elevated terminal in the test VM.' }

$devs = @(Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\GBT1458\*')
if ($devs.Count -ne 1 -or $devs[0].Status -ne 'OK') {
    throw 'Expected exactly one healthy ACPI\GBT1458 device with the VDEV driver installed.'
}
$bound = Get-PnpDeviceProperty -InstanceId $devs[0].InstanceId -KeyName 'DEVPKEY_Device_Service'
if ($bound.Data -ne 'Vdev') { throw "Expected Vdev as the bound driver service; found $($bound.Data)." }
$service = Get-CimInstance Win32_Service -Filter "Name='VdevReader'"
if (-not $service -or $service.State -ne 'Stopped') { throw 'VdevReader must exist and be stopped.' }
if ($service.StartName -notin @('NT AUTHORITY\LocalService','NT AUTHORITY\LOCAL SERVICE','LocalService') -or
    $service.PathName.Trim('"') -ne $exe) {
    throw 'VdevReader must run as LocalService and point to the exact ReaderExe before the test.'
}
# The startup path uses the actual authorized handle; scripts need not trust the localized sc output.
$started = $false
try {
    $start = Invoke-CimMethod -InputObject $service -MethodName StartService
    if ($start.ReturnValue -ne 0) { throw "SCM refused startup (CIM $($start.ReturnValue))." }
    $started = $true
    # 等服務完成自我測試並進入 Running，逾時不算通過。
    $deadline = [datetime]::UtcNow.AddSeconds(15)
    do {
        $s = Get-CimInstance Win32_Service -Filter "Name='VdevReader'"
        if ($s.State -eq 'Running') { break }
        if ($s.State -eq 'Stopped') {
            throw "VdevReader stopped: Win32=$($s.ExitCode), stage=$($s.ServiceSpecificExitCode) (see README)."
        }
        Start-Sleep -Milliseconds 250
    } while ([datetime]::UtcNow -lt $deadline)
    if ($s.State -ne 'Running') { throw 'VdevReader did not reach Running before the deadline.' }
    Write-Host 'PASS: GTMP=42; lab-byte read/write/restore; invalid requests and read-only handle writes rejected.'
} finally {
    if ($started) {
        $svc = Get-Service -Name VdevReader
        if ($svc.Status -eq 'Running') {
            Stop-Service -Name VdevReader
            $svc.WaitForStatus([System.ServiceProcess.ServiceControllerStatus]::Stopped, [TimeSpan]::FromSeconds(10))
        } elseif ($svc.Status -ne 'Stopped') {
            Write-Warning "VdevReader is $($svc.Status); check its status in the VM."
        }
    }
}
