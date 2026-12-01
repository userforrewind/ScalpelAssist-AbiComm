$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'work'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC installation not found' }
$bin = Get-ChildItem (Join-Path $vs 'VC\Tools\MSVC') -Recurse -Filter ml64.exe |
    Where-Object FullName -Match 'Hostx64\\x64' | Select-Object -First 1 -ExpandProperty DirectoryName
if (-not $bin) { throw 'ml64.exe not found' }
& (Join-Path $bin 'ml64.exe') /c /nologo "/Fo$(Join-Path $output 'sqf_payload.obj')" (Join-Path $root 'src\sqf_payload.asm')
if ($LASTEXITCODE) { throw 'SQF payload assembly failed' }
& (Join-Path $bin 'link.exe') /DLL /NOENTRY /NODEFAULTLIB /MACHINE:X64 /EXPORT:SqfEntry "/OUT:$(Join-Path $output 'sqf_payload.dll')" (Join-Path $output 'sqf_payload.obj')
if ($LASTEXITCODE) { throw 'SQF payload link failed' }
& python (Join-Path $PSScriptRoot 'generate_sqf_payload.py')
if ($LASTEXITCODE) { throw 'SQF payload extraction failed' }
