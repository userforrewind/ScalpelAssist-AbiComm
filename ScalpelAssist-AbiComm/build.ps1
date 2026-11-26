param(
    [ValidateSet('all', 'client', 'driver')]
    [string]$Target = 'all'
)
$ErrorActionPreference = 'Stop'
if ($Target -in @('all', 'driver')) { & (Join-Path $PSScriptRoot 'build-driver.ps1') }
if ($Target -eq 'driver') { return }
if ($Target -eq 'all') { & (Join-Path $PSScriptRoot 'build-mapper.ps1') }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$instances = & $vswhere -version '[18.0,19.0)' -products '*' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json | ConvertFrom-Json
$instance = $instances | Sort-Object { [version]$_.installationVersion } -Descending | Select-Object -First 1
if (!$instance) { throw 'Visual Studio 2026 C++ x64 tools required.' }
$msbuild = Join-Path $instance.installationPath 'MSBuild\Current\Bin\MSBuild.exe'
$clientOut = Join-Path $PSScriptRoot 'bin\x64\speed1000\'
& $msbuild (Join-Path $PSScriptRoot 'ScalpelAssist.vcxproj') /m /t:Build /p:Configuration=Release /p:Platform=x64 "/p:OutDir=$clientOut" /nologo
if ($LASTEXITCODE -ne 0) { throw "Build failed: $LASTEXITCODE" }
