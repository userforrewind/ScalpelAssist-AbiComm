param([string]$ProjectRoot = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $ProjectRoot).Path
$latest = Get-ChildItem -LiteralPath $root -Directory -Filter 'dist*' | ForEach-Object {
    $client = Join-Path $_.FullName 'ScalpelAssist.exe'
    if (Test-Path -LiteralPath $client -PathType Leaf) {
        $menu = Join-Path $_.FullName 'ScalpelControl.exe'
        $stamp = if (Test-Path -LiteralPath $menu -PathType Leaf) { (Get-Item -LiteralPath $menu).LastWriteTimeUtc } else { (Get-Item -LiteralPath $client).LastWriteTimeUtc }
        [pscustomobject]@{ Directory = $_.FullName; Stamp = $stamp }
    }
} | Sort-Object Stamp -Descending | Select-Object -First 1
$destination = if ($latest) { $latest.Directory } else { $root }
$runtime = @('ScalpelControl.exe', 'Microsoft.Web.WebView2.Core.dll', 'Microsoft.Web.WebView2.WinForms.dll', 'WebView2Loader.dll')
if ($runtime | Where-Object { !(Test-Path -LiteralPath (Join-Path $destination $_) -PathType Leaf) }) {
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'build-menu.ps1') -OutputDirectory $destination
    if ($LASTEXITCODE -ne 0) { throw "Menu build failed: $LASTEXITCODE" }
}
Start-Process -FilePath (Join-Path $destination 'ScalpelControl.exe') -WorkingDirectory $destination







