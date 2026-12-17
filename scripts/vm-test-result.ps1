# Shared policy: also tested under PowerShell on Linux, without invoking Windows APIs.
function Get-VdevProbeOutcome {
    param([long]$TaskResult)
    switch ($TaskResult) {
        0  { 'pass'; break }
        2  { 'unexpected-access'; break }
        3  { 'open-error-not-access-denied'; break }
        20 { 'wrong-account-or-admin-token'; break }
        21 { 'probe-could-not-start-or-returned-unexpected-result'; break }
        default { 'task-did-not-complete-probe' }
    }
}

function Get-VdevResultVerdict {
    param([System.Collections.IDictionary]$Checks, [bool]$CleanupOk)
    $required = @('device','driver','serviceSid','authorized','standardUserDenied')
    if (-not $CleanupOk) { return 'NOT_PASS' }
    foreach ($key in $required) {
        if (-not $Checks.Contains($key) -or $Checks[$key] -cne 'PASS') {
            return 'NOT_PASS'
        }
    }
    return 'PASS'
}

function Test-VdevInfAcl {
    param([string]$InfText, [string]$ServiceSid)
    if ($ServiceSid -notmatch '^S-1-5-80-(?:[0-9]+-){4}[0-9]+$') { return $false }
    $pattern = '^\s*HKR\s*,\s*,\s*Security\s*,\s*0x0+\s*,\s*"D:P\(A;;GR;;;' +
        [regex]::Escape($ServiceSid) + '\)\(A;;0x00000002;;;' +
        [regex]::Escape($ServiceSid) + '\)"\s*(?:;[^\r\n]*)?$'
    $all = [regex]::Matches($InfText, '(?im)^\s*HKR\s*,\s*,\s*Security\s*,')
    return ($all.Count -eq 1 -and [regex]::IsMatch($InfText, $pattern, 'IgnoreCase,Multiline'))
}
