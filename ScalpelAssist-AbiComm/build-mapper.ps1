$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$instance = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -property installationPath
if (!$instance) { throw 'Visual Studio with MSBuild not found' }
$msbuild = Join-Path $instance 'MSBuild\Current\Bin\MSBuild.exe'
$solution = Join-Path $PSScriptRoot 'mapper\kdmapper.sln'
& $msbuild $solution /m /t:Build /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /nologo
if ($LASTEXITCODE -ne 0) { throw "Mapper build failed: $LASTEXITCODE" }
$target = Join-Path $PSScriptRoot 'bin\x64\kd2.exe'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'mapper\build\kdmapper.exe') -Destination $target -Force
Write-Output "Mapper ready: $target"
