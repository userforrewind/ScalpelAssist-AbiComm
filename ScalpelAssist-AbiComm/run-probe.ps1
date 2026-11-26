[CmdletBinding()]
param(
    [ValidateSet('probe','calibrate','assist')][string]$Mode = 'probe',
    [ValidateRange(1,600)][int]$Seconds = 60
)
$ErrorActionPreference = 'Stop'
$probe = Join-Path $PSScriptRoot 'bin\x64\speed1000\ScalpelAssist.exe'
if (!(Test-Path -LiteralPath $probe)) { throw 'Build ScalpelAssist first.' }
if (!(Get-Process -Name arma3_x64 -ErrorAction SilentlyContinue)) {
    throw 'Arma 3 x64 is not running. Start the game, then run run-assist.cmd again.'
}
& $probe --kernel-memory-self-test
if ($LASTEXITCODE -ne 0) { throw 'AbiComm kernel read check failed. Load the new driver and retry.' }
$captureRoot = Join-Path $PSScriptRoot 'captures'
New-Item -ItemType Directory -Force -Path $captureRoot | Out-Null
$captureName = Join-Path $captureRoot (Get-Date -Format 'yyyyMMdd-HHmmss-fff')
$gate = [Threading.Mutex]::new($false, 'Global\ScalpelAssist.Runner')
$ownsGate = $false
try {
    try { $ownsGate = $gate.WaitOne(0) }
    catch [Threading.AbandonedMutexException] { $ownsGate = $true }
    if (!$ownsGate) { throw 'Another ScalpelAssist launcher is active.' }
    if (@(Get-Process -Name ScalpelAssist -ErrorAction SilentlyContinue).Count -gt 0) {
        throw 'ScalpelAssist.exe is already running.'
    }
    $child = Start-Process -FilePath $probe -ArgumentList @("--$Mode", "$Seconds") -NoNewWindow -Wait -PassThru `
        -RedirectStandardOutput ($captureName + '.csv') -RedirectStandardError ($captureName + '.log')
    Write-Output "ProbeExit=$($child.ExitCode) CSV=$captureName.csv LOG=$captureName.log"
    if ($child.ExitCode -ne 0) {
        Get-Content -LiteralPath ($captureName + '.log') -Tail 20 | ForEach-Object { Write-Host $_ }
        exit $child.ExitCode
    }
} finally {
    if ($ownsGate) { $gate.ReleaseMutex() }
    $gate.Dispose()
}
