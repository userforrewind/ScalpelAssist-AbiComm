$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$instance = & $vswhere -latest -products '*' -property installationPath
if (!$instance) { throw 'Visual Studio not found' }
$msbuild = Join-Path $instance 'MSBuild\Current\Bin\MSBuild.exe'
& $msbuild (Join-Path $PSScriptRoot 'driver.vcxproj') /m /t:Build /p:Configuration=Release /p:Platform=x64 /p:SignMode=Off /p:OutDir="$PSScriptRoot\bin\x64\" /nologo
if ($LASTEXITCODE -ne 0) { throw "Driver build failed: $LASTEXITCODE" }

