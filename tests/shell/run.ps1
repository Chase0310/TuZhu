param([ValidateSet('X', 'F10', 'F11')][string]$Hotkey = 'X')

$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Join-Path $repository 'src'
$harness = Join-Path $PSScriptRoot 'ShellHarness.cpp'

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue) -or
    -not (Get-Command rc.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
        throw 'Run this test from a Visual Studio 2022 x64 Developer PowerShell with the Windows SDK.'
    }
    $installation = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $installation) { throw 'Visual Studio 2022 x64 C++ tools were not found.' }
    $developerShell = Join-Path $installation 'Common7/Tools/Launch-VsDevShell.ps1'
    & $developerShell -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}

$scratch = Join-Path ([IO.Path]::GetTempPath()) ('imglabel-shell-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $scratch | Out-Null
$resource = Join-Path $scratch 'app.res'
$object = Join-Path $scratch 'ShellHarness.obj'
$executable = Join-Path $scratch 'ShellHarness.exe'
try {
    & rc.exe /nologo /i $source "/fo$resource" (Join-Path $source 'app.rc')
    if ($LASTEXITCODE -ne 0) { throw 'Shell resource compilation failed.' }

    & cl.exe /nologo /std:c++17 /W4 /EHsc /utf-8 /MT /DUNICODE /D_UNICODE /DNOMINMAX `
        /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 "/I$source" "/Fo$object" "/Fe$executable" `
        $harness $resource user32.lib gdi32.lib shell32.lib advapi32.lib dwmapi.lib ole32.lib `
        /link /MANIFEST:NO /SUBSYSTEM:CONSOLE /MACHINE:X64
    if ($LASTEXITCODE -ne 0) { throw 'Shell harness build failed.' }

    & $executable $Hotkey
    if ($LASTEXITCODE -ne 0) { throw "Shell harness failed with exit code $LASTEXITCODE." }
} finally {
    foreach ($artifact in $resource, $object, $executable) {
        if (Test-Path -LiteralPath $artifact) { Remove-Item -LiteralPath $artifact }
    }
    [IO.Directory]::Delete($scratch)
}
