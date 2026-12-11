param([string]$EvidenceDirectory)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$build = Join-Path $root 'build/visual-test'
if (-not $EvidenceDirectory) { $EvidenceDirectory = Join-Path $root 'evidence' }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vcvars = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -find 'VC/Auxiliary/Build/vcvars64.bat' | Select-Object -First 1
if (-not $vcvars) { throw 'Visual Studio 2022 x64 C++ build tools are required.' }

New-Item -ItemType Directory -Path $build -Force | Out-Null
$driver = Join-Path $build 'compile.cmd'
@'
@echo off
call "%IMGLABEL_VISUAL_VCVARS64%" > nul
if errorlevel 1 exit /b 1
cl.exe /nologo /W4 /EHsc /std:c++17 /utf-8 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"..\..\src" "..\..\tests\visual\visual_test.cpp" "..\..\tests\visual\fixture.cpp" "..\..\src\model.cpp" "..\..\src\paint.cpp" "..\..\src\toolbar.cpp" /Fe:visual_test.exe /link d2d1.lib dwrite.lib ole32.lib windowscodecs.lib user32.lib
'@ | Set-Content -LiteralPath $driver -Encoding ascii

$previousVcvars = $env:IMGLABEL_VISUAL_VCVARS64
$env:IMGLABEL_VISUAL_VCVARS64 = $vcvars
Push-Location -LiteralPath $build
try {
    & cmd.exe /d /c compile.cmd
    if ($LASTEXITCODE -ne 0) { throw 'Visual fixture build failed.' }
} finally {
    Pop-Location
    $env:IMGLABEL_VISUAL_VCVARS64 = $previousVcvars
}

& (Join-Path $build 'visual_test.exe') $EvidenceDirectory
if ($LASTEXITCODE -ne 0) { throw 'Visual fixture assertions failed.' }
