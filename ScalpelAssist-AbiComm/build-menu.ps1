param([string]$OutputDirectory = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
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
$menu = Join-Path $dest 'ScalpelControl.exe'
$assets = Join-Path $PSScriptRoot 'src\menu'
$options = @(
    '/nologo', '/warnaserror', '/optimize+', '/platform:x64', '/target:winexe', '/codepage:65001', "/out:$menu"
    '/reference:System.Drawing.dll', '/reference:System.Windows.Forms.dll', '/reference:System.Web.Extensions.dll'
    "/reference:$cache\Microsoft.Web.WebView2.Core.dll", "/reference:$cache\Microsoft.Web.WebView2.WinForms.dll"
    "/resource:$assets\index.html,menu.index.html", "/resource:$assets\menu.css,menu.menu.css", "/resource:$assets\menu.js,menu.menu.js"
    (Join-Path $PSScriptRoot 'src\ControlMenu.cs')
)
& $compiler @options
if ($LASTEXITCODE -ne 0) { throw "Menu build failed: $LASTEXITCODE" }
foreach ($name in $assemblies.Keys) { Copy-Item -LiteralPath (Join-Path $cache $name) -Destination $dest -Force }
Write-Output $menu
