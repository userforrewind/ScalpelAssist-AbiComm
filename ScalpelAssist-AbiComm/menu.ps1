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
$destination = if ($latest) { $latest.Directory } else { Join-Path $root 'dist-menu' }
$runtime = @('ScalpelControl.exe', 'Microsoft.Web.WebView2.Core.dll', 'Microsoft.Web.WebView2.WinForms.dll', 'WebView2Loader.dll')
$menuSource = @('src\ControlMenu.cs', 'src\ControlMenu.manifest', 'src\main.cpp', 'src\menu\index.html', 'src\menu\menu.css', 'src\menu\menu.js', 'rabbit\native_hen.cpp', 'rabbit\native_hen.asm', 'rabbit\native_hen_profile.py', 'rabbit\native_micro_oscillation.cpp', 'rabbit\run_native_micro_oscillation.py', 'rabbit\shared_driver.py') | ForEach-Object { Join-Path $root $_ }
$needsBuild = $runtime | Where-Object { !(Test-Path -LiteralPath (Join-Path $destination $_) -PathType Leaf) }
$needsBuild = $needsBuild -or !(Test-Path -LiteralPath (Join-Path $destination 'rabbit\native_micro_oscillation.dll') -PathType Leaf)
$needsBuild = $needsBuild -or !(Test-Path -LiteralPath (Join-Path $destination 'rabbit\shared_driver.py') -PathType Leaf)
if (!$needsBuild) {
    $built = (Get-Item -LiteralPath (Join-Path $destination 'ScalpelControl.exe')).LastWriteTimeUtc
    $needsBuild = [bool]($menuSource | Where-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc -gt $built })
}
if ($needsBuild) {
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'build-menu.ps1') -OutputDirectory $destination
    if ($LASTEXITCODE -ne 0) { throw "Menu build failed: $LASTEXITCODE" }
}
Start-Process -FilePath (Join-Path $destination 'ScalpelControl.exe') -WorkingDirectory $destination







