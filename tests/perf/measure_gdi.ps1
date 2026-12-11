param(
    [Parameter(Mandatory = $true)]
    [string]$OutputPath,
    [string]$CoreLibrary = 'build/Release/imglabel_core.lib',
    [string]$ReleaseExe = 'dist/ImgLabel.exe'
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$source = Join-Path $PSScriptRoot 'gdi_capture_probe.cpp'
$library = (Resolve-Path -LiteralPath $CoreLibrary).Path
$release = (Resolve-Path -LiteralPath $ReleaseExe).Path
$libraryHash = (Get-FileHash -LiteralPath $library -Algorithm SHA256).Hash
$releaseHash = (Get-FileHash -LiteralPath $release -Algorithm SHA256).Hash
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $installation) {
    throw 'Visual Studio 2022 C++ x64 build tools were not found.'
}
Import-Module (Join-Path $installation 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $installation -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'

$temporary = [System.IO.Directory]::CreateTempSubdirectory('imglabel-gdi-')
$exe = Join-Path $temporary.FullName 'gdi_capture_probe.exe'
$object = Join-Path $temporary.FullName 'gdi_capture_probe.obj'
try {
    $include = Join-Path $repoRoot 'src'
    & cl.exe /nologo /O2 /MT /EHsc /std:c++17 "/I$include" "/Fo$object" "/Fe$exe" $source $library `
        user32.lib gdi32.lib ole32.lib windowscodecs.lib uuid.lib
    if ($LASTEXITCODE -ne 0) { throw 'The GDI timing probe failed to compile or link.' }
    $json = & $exe
    if ($LASTEXITCODE -ne 0) { throw 'The GDI timing probe failed.' }
    $measurement = ($json -join [Environment]::NewLine) | ConvertFrom-Json
    $measurement | Add-Member NoteProperty core_library_sha256 $libraryHash.ToLowerInvariant()
    $measurement | Add-Member NoteProperty release_exe_sha256 $releaseHash.ToLowerInvariant()
    if ((Get-FileHash -LiteralPath $library -Algorithm SHA256).Hash -ne $libraryHash -or
        (Get-FileHash -LiteralPath $release -Algorithm SHA256).Hash -ne $releaseHash) {
        throw 'The Release outputs changed during the GDI timing probe.'
    }
    [System.IO.File]::WriteAllText($output, ($measurement | ConvertTo-Json -Depth 3) + [Environment]::NewLine)
} finally {
    foreach ($path in @($exe, $object)) {
        if (Test-Path -LiteralPath $path -PathType Leaf) {
            Remove-Item -LiteralPath $path
        }
    }
    Remove-Item -LiteralPath $temporary.FullName
}
