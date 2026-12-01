param([string]$OutputDirectory = (Join-Path $PSScriptRoot 'dist-menu'))
$ErrorActionPreference = 'Stop'
$nativeSource = @('native_hen.cpp', 'native_hen.asm', 'extract_native_hen.py', 'build_native_hen.cmd') | ForEach-Object { Join-Path $PSScriptRoot ("rabbit\" + $_) }
$nativeBinary = Join-Path $PSScriptRoot 'rabbit\native_hen.bin'
$nativeMetadata = Join-Path $PSScriptRoot 'rabbit\native_hen.json'
if (!(Test-Path -LiteralPath $nativeBinary) -or !(Test-Path -LiteralPath $nativeMetadata) -or
    ($nativeSource | Where-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc -gt (Get-Item -LiteralPath $nativeBinary).LastWriteTimeUtc })) {
    & (Join-Path $PSScriptRoot 'rabbit\build_native_hen.cmd')
    if ($LASTEXITCODE -ne 0) { throw "Native hen payload build failed: $LASTEXITCODE" }
}
$microSource = @('native_micro_oscillation.cpp', 'build_native_micro_oscillation.cmd') | ForEach-Object { Join-Path $PSScriptRoot ("rabbit\" + $_) }
$microBinary = Join-Path $PSScriptRoot 'rabbit\native_micro_oscillation.dll'
if (!(Test-Path -LiteralPath $microBinary) -or
    ($microSource | Where-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc -gt (Get-Item -LiteralPath $microBinary).LastWriteTimeUtc })) {
    & (Join-Path $PSScriptRoot 'rabbit\build_native_micro_oscillation.cmd')
    if ($LASTEXITCODE -ne 0) { throw "Native micro-oscillation build failed: $LASTEXITCODE" }
}
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path -LiteralPath $compiler)) { throw '.NET Framework 4.x compiler is required.' }
$version = '1.0.4370.26'
$package = "microsoft.web.webview2.$version.nupkg"
$cache = Join-Path $env:LOCALAPPDATA "ScalpelAssist\SDK\$version"
$assemblies = @{
    'Microsoft.Web.WebView2.Core.dll' = 'lib/net462/Microsoft.Web.WebView2.Core.dll'
    'Microsoft.Web.WebView2.WinForms.dll' = 'lib/net462/Microsoft.Web.WebView2.WinForms.dll'
    'WebView2Loader.dll' = 'runtimes/win-x64/native/WebView2Loader.dll'
}
if ($assemblies.Keys | Where-Object { !(Test-Path -LiteralPath (Join-Path $cache $_) -PathType Leaf) }) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $null = New-Item -ItemType Directory -Path $cache -Force
    $download = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString() + '.zip')
    try {
        Invoke-WebRequest -UseBasicParsing -TimeoutSec 45 -Uri "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$version/$package" -OutFile $download
        $archive = [IO.Compression.ZipFile]::OpenRead($download)
        try {
            foreach ($name in $assemblies.Keys) {
                $entry = $archive.GetEntry($assemblies[$name])
                if (!$entry) { throw "Missing WebView2 SDK file in NuGet package: $name" }
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $cache $name), $true)
            }
        } finally { $archive.Dispose() }
    } finally { if (Test-Path -LiteralPath $download) { Remove-Item -LiteralPath $download -Force } }
}
$dest = (New-Item -ItemType Directory -Path $OutputDirectory -Force).FullName
& (Join-Path $PSScriptRoot 'build.ps1') -Target client
$client = Join-Path $PSScriptRoot 'bin\x64\speed1000\ScalpelAssist.exe'
foreach ($name in @('ScalpelAssist.exe', 'ScalpelNativeDriver.exe')) {
    $target = Join-Path $dest $name
    if (!(Test-Path -LiteralPath $target) -or
        (Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $client).Hash) {
        Copy-Item -LiteralPath $client -Destination $target -Force
    }
}
$menu = Join-Path $dest 'ScalpelControl.exe'
$assets = Join-Path $PSScriptRoot 'src\menu'
$options = @(
    '/nologo', '/warnaserror', '/optimize+', '/platform:x64', '/target:winexe', '/codepage:65001', "/out:$menu"
    "/win32manifest:$PSScriptRoot\src\ControlMenu.manifest"
    '/reference:System.Drawing.dll', '/reference:System.Windows.Forms.dll', '/reference:System.Web.Extensions.dll'
    "/reference:$cache\Microsoft.Web.WebView2.Core.dll", "/reference:$cache\Microsoft.Web.WebView2.WinForms.dll"
    "/resource:$assets\index.html,menu.index.html", "/resource:$assets\menu.css,menu.menu.css", "/resource:$assets\menu.js,menu.menu.js"
    (Join-Path $PSScriptRoot 'src\ControlMenu.cs')
)
& $compiler @options
if ($LASTEXITCODE -ne 0) { throw "Menu build failed: $LASTEXITCODE" }
foreach ($name in $assemblies.Keys) { Copy-Item -LiteralPath (Join-Path $cache $name) -Destination $dest -Force }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'spawn_rabbits.sqf') -Destination $dest -Force
Write-Output $menu
$rabbitDest = Join-Path $dest 'rabbit'
New-Item -ItemType Directory -Path $rabbitDest -Force | Out-Null
Copy-Item -Path (Join-Path $PSScriptRoot 'rabbit\\*') -Destination $rabbitDest -Recurse -Force
