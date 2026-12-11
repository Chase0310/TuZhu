$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'package-common.ps1')
$projectRoot = Split-Path -Parent $PSScriptRoot
$distDirectory = (Resolve-Path -LiteralPath (Join-Path $projectRoot 'dist')).ProviderPath
$cmakeFile = Get-Content -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt') -Raw
if ($cmakeFile -notmatch '(?im)^\s*project\s*\(\s*ImgLabel\s+VERSION\s+(\d+\.\d+\.\d+)\s') {
    throw 'The ImgLabel project version was not found in CMakeLists.txt.'
}
$archiveName = "TuZhu-$($Matches[1])-win-x64.zip"
$archivePath = Join-Path $distDirectory $archiveName
$checksumPath = Join-Path $distDirectory 'SHA256SUMS.txt'

$downloads = [ordered]@{}
foreach ($name in @('ImgLabel.exe', 'ImgLabel-source.zip')) {
    $downloads[$name] = Get-Item -LiteralPath (Join-Path $distDirectory $name)
}
$files = Get-PublicFiles -ProjectRoot $projectRoot
foreach ($name in $downloads.Keys) {
    $files[$name] = $downloads[$name]
}

$stageDirectory = Join-Path $distDirectory ('.TuZhu-release-' + [guid]::NewGuid())
New-Item -Path $stageDirectory -ItemType Directory | Out-Null
$resolvedStage = (Resolve-Path -LiteralPath $stageDirectory).ProviderPath
if ((Split-Path -Parent $resolvedStage) -ne $distDirectory) {
    throw 'The staging directory must be inside the distribution directory.'
}

try {
    $stagedChecksum = Join-Path $resolvedStage 'SHA256SUMS.txt'
    Write-PackageChecksums -Path $stagedChecksum -Files $files
    $files['SHA256SUMS.txt'] = Get-Item -LiteralPath $stagedChecksum

    $stagedArchive = Join-Path $resolvedStage $archiveName
    Publish-Zip -ArchivePath $stagedArchive -Files $files

    $downloads[$archiveName] = Get-Item -LiteralPath $stagedArchive
    Write-PackageChecksums -Path $stagedChecksum -Files $downloads
    Move-Item -LiteralPath $stagedArchive -Destination $archivePath -Force
    Move-Item -LiteralPath $stagedChecksum -Destination $checksumPath -Force
}
finally {
    Remove-Item -LiteralPath $resolvedStage -Recurse -Force
}

Write-PackageInfo -Path $archivePath
Write-Output "Checksums  $checksumPath"
