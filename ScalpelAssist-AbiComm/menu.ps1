param([string]$ProjectRoot = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $ProjectRoot).Path
$controls = Join-Path $root 'dist-continuous'
$dist = if (Test-Path -LiteralPath (Join-Path $controls 'ScalpelAssist.exe')) { $controls } else { Join-Path $root 'dist' }
$destination = if (Test-Path -LiteralPath (Join-Path $dist 'ScalpelAssist.exe')) { $dist } else { $root }
$runtime = @('ScalpelControl.exe', 'Microsoft.Web.WebView2.Core.dll', 'Microsoft.Web.WebView2.WinForms.dll', 'WebView2Loader.dll')
if ($runtime | Where-Object { !(Test-Path -LiteralPath (Join-Path $destination $_) -PathType Leaf) }) {
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'build-menu.ps1') -OutputDirectory $destination
    if ($LASTEXITCODE -ne 0) { throw "Menu build failed: $LASTEXITCODE" }
}
Start-Process -FilePath (Join-Path $destination 'ScalpelControl.exe') -WorkingDirectory $destination







