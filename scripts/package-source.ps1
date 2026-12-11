$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'package-common.ps1')
$projectRoot = Split-Path -Parent $PSScriptRoot
$distDirectory = Join-Path $projectRoot 'dist'
$archivePath = Join-Path $distDirectory 'ImgLabel-source.zip'

$directoryExtensions = [ordered]@{
    src = @('.cpp', '.h', '.ico', '.manifest', '.rc')
    tests = @('.cpp', '.h', '.md', '.ps1', '.py')
    scripts = @('.ps1', '.py')
}

$files = Get-PublicFiles -ProjectRoot $projectRoot
foreach ($name in @('.gitignore', 'CMakeLists.txt')) {
    $files[$name] = Get-Item -LiteralPath (Join-Path $projectRoot $name)
}
foreach ($name in $directoryExtensions.Keys) {
    $entries = Get-ChildItem -LiteralPath (Join-Path $projectRoot $name) -File -Recurse |
        Where-Object { $_.Extension -in $directoryExtensions[$name] } |
        Sort-Object FullName
    foreach ($entry in $entries) {
        $relativeName = $entry.FullName.Substring($projectRoot.Length + 1).Replace('\', '/')
        if ($relativeName -notmatch '/(?:\.[^/]+|__pycache__|build|dist|evidence)(?:/|$)' -and
            $entry.Name -notin @('AGENTS.md', 'REQUIREMENTS.md', 'TECHNICAL_BASELINE.md', 'ACCEPTANCE.md')) {
            $files[$relativeName] = $entry
        }
    }
}

Publish-Zip -ArchivePath $archivePath -Files $files
Write-PackageInfo -Path $archivePath
