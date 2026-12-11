$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$build = Join-Path $root 'build/clipboard-busy-test'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw 'Visual Studio 2022 x64 C++ tools and the Windows SDK are required.'
}
$vcvars = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -find 'VC/Auxiliary/Build/vcvars64.bat' | Select-Object -First 1
if (-not $vcvars) { throw 'Visual Studio 2022 x64 C++ tools were not found.' }

New-Item -ItemType Directory -Path $build -Force | Out-Null
@'
@echo off
call "%IMGLABEL_CLIPBOARD_BUSY_VCVARS64%" > nul
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /W4 /WX /permissive- /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"..\..\src" "..\..\tests\clipboard\busy_test.cpp" "..\..\src\capture_fixture.cpp" /Fe:clipboard_busy_test.exe /link gdi32.lib user32.lib ole32.lib windowscodecs.lib uuid.lib
if errorlevel 1 exit /b 1
dumpbin.exe /nologo /imports clipboard_busy_test.exe > imports.txt
'@ | Set-Content -LiteralPath (Join-Path $build 'compile.cmd') -Encoding ascii

$previousVcvars = $env:IMGLABEL_CLIPBOARD_BUSY_VCVARS64
$env:IMGLABEL_CLIPBOARD_BUSY_VCVARS64 = $vcvars
Push-Location -LiteralPath $build
try {
    & cmd.exe /d /c compile.cmd
    if ($LASTEXITCODE -ne 0) { throw "Clipboard busy harness build failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
    $env:IMGLABEL_CLIPBOARD_BUSY_VCVARS64 = $previousVcvars
}

$allowed = 'CloseClipboard', 'GetOpenClipboardWindow', 'OpenClipboard', 'RegisterClipboardFormatW'
$clipboardImports = @(Select-String -LiteralPath (Join-Path $build 'imports.txt') -CaseSensitive `
    -Pattern '^\s+[0-9A-Fa-f]+\s+(\w*Clipboard\w*)\b' | ForEach-Object { $_.Matches[0].Groups[1].Value })
$unexpected = @($clipboardImports | Where-Object { $_ -cnotin $allowed })
$required = 'CloseClipboard', 'GetOpenClipboardWindow', 'OpenClipboard'
$missing = @($required | Where-Object { $_ -cnotin $clipboardImports })
if ($unexpected.Count -ne 0 -or $missing.Count -ne 0) {
    throw ('Clipboard import check failed. Found ' + ($clipboardImports -join ', '))
}
Write-Output ('PASS binary clipboard imports limited to ' + ($clipboardImports -join ', '))

& (Join-Path $build 'clipboard_busy_test.exe')
if ($LASTEXITCODE -ne 0) { throw "Clipboard busy harness failed with exit code $LASTEXITCODE." }
Write-Output 'Clipboard busy harness exit code 0'
