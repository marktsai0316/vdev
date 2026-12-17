[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Iasl,
    [Parameter(Mandatory=$true)][string]$Inf2Cat,
    [string]$OutDir
)
# 建置 SSDT、驅動套件和使用者模式服務；不安裝或簽章。
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) {
    $OutDir = Join-Path $root ('out\build-' + [guid]::NewGuid().ToString('N'))
}
$OutDir = [IO.Path]::GetFullPath($OutDir)
if (Test-Path -LiteralPath $OutDir) { throw "Output already exists: $OutDir" }
$Iasl = (Get-Command $Iasl -CommandType Application).Source
$Inf2Cat = (Get-Command $Inf2Cat -CommandType Application).Source
$msbuild = (Get-Command msbuild.exe -CommandType Application).Source
$cl = (Get-Command cl.exe -CommandType Application).Source
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') { throw 'Use x64 Native Tools Command Prompt for VS.' }

function Invoke-Native([string]$Exe, [string[]]$Argv) {
    & $Exe @Argv
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed: $LASTEXITCODE" }
}

$inf = Join-Path $root 'driver\vdev.inf'
# 比對 INF 內的服務 SID 和此 Windows 環境解析出的 VdevReader SID。
$sid = [regex]::Match((Get-Content -LiteralPath $inf -Raw),'S-1-5-80-(?:\d+-){4}\d+').Value
$sidReport = & sc.exe showsid VdevReader 2>&1
if (-not $sid -or $LASTEXITCODE -ne 0 -or
    [regex]::Match(($sidReport -join ' '),'S-1-5-80-(?:\d+-){4}\d+').Value -ne $sid) {
    throw 'The INF service SID does not match sc.exe showsid VdevReader.'
}
$pkg = Join-Path $OutDir 'driver'
$bin = Join-Path $OutDir 'service'
$fw = Join-Path $OutDir 'firmware'
$obj = Join-Path $OutDir 'obj'
New-Item -ItemType Directory -Path $pkg,$bin,$fw,$obj | Out-Null
# 分別產生 AML、SYS、CAT 和服務 EXE；各步驟失敗即停止。
Invoke-Native $Iasl @('-we','-p',(Join-Path $fw 'vdev'),(Join-Path $root 'firmware\vdev.asl'))
Invoke-Native $msbuild @((Join-Path $root 'driver\vdev.vcxproj'),'/t:Build',
    '/p:Configuration=Release','/p:Platform=x64',"/p:OutDir=$pkg","/p:IntDir=$obj")
if (-not (Test-Path -LiteralPath (Join-Path $pkg 'vdev.sys'))) { throw 'Missing vdev.sys.' }
Copy-Item -LiteralPath $inf -Destination $pkg
Invoke-Native $Inf2Cat @("/driver:$pkg",'/os:10_CO_X64,10_GE_X64','/uselocaltime')
Invoke-Native $cl @('/nologo','/W4','/WX','/std:c17','/O2','/MT',
    ("/Fo:" + (Join-Path $obj 'vdev-reader.obj')),
    ("/Fe:" + (Join-Path $bin 'vdev-reader.exe')),
    (Join-Path $root 'service\vdev-reader.c'),'/link','advapi32.lib','setupapi.lib')
Write-Host "Build outputs (unsigned driver package): $OutDir"
