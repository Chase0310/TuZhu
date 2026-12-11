param(
    [switch]$Test
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$buildDirectory = Join-Path $projectRoot 'build'
$distDirectory = Join-Path $projectRoot 'dist'

$cmake = (Get-Command cmake.exe -CommandType Application -ErrorAction SilentlyContinue |
    Select-Object -First 1).Source
if (-not $cmake) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $cmake = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -find 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' |
            Select-Object -First 1
    }
}
if (-not $cmake) {
    throw 'CMake was not found. Install CMake or the Visual Studio 2022 C++ CMake tools.'
}

& $cmake -S $projectRoot -B $buildDirectory -G 'Visual Studio 17 2022' -A x64 -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }

& $cmake --build $buildDirectory --config Release --target ImgLabel --parallel
if ($LASTEXITCODE -ne 0) { throw 'Release build failed.' }

if ($Test) {
    & $cmake --build $buildDirectory --config Release --target imglabel_tests --parallel
    if ($LASTEXITCODE -ne 0) { throw 'Test build failed.' }

    $ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
    & $ctest --test-dir $buildDirectory -C Release --output-on-failure --no-tests=error
    if ($LASTEXITCODE -ne 0) { throw 'CTest failed.' }
}

& $cmake --install $buildDirectory --config Release --prefix $distDirectory
if ($LASTEXITCODE -ne 0) { throw 'Release artifact staging failed.' }

$artifact = Get-Item -LiteralPath (Join-Path $distDirectory 'ImgLabel.exe')
$hash = Get-FileHash -LiteralPath $artifact.FullName -Algorithm SHA256
Write-Output "Path   $($artifact.FullName)"
Write-Output "Bytes  $($artifact.Length)"
Write-Output "SHA256 $($hash.Hash)"
