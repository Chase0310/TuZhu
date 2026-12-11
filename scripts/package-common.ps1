function Get-PublicFiles {
    param([string]$ProjectRoot)

    $names = @(
        'README.md', 'README.zh-CN.md', 'BUILD.md', 'BUILD.zh-CN.md',
        'CHANGELOG.md', 'CONTRIBUTING.md', 'SECURITY.md', 'PRIVACY.md', 'LICENSE',
        'assets/mixed.png', 'assets/references.png',
        'assets/mixed-en.png', 'assets/references-en.png',
        'assets/demo.gif', 'assets/demo-en.gif', 'assets/logo.png'
    )
    $files = [ordered]@{}
    foreach ($name in $names) {
        $files[$name] = Get-Item -LiteralPath (Join-Path $ProjectRoot $name)
    }
    $files
}

function Publish-Zip {
    param(
        [string]$ArchivePath,
        [System.Collections.IDictionary]$Files
    )

    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archiveDirectory = Split-Path -Parent $ArchivePath
    New-Item -Path $archiveDirectory -ItemType Directory -Force | Out-Null
    $tempPath = Join-Path $archiveDirectory ('.ImgLabel-' + [guid]::NewGuid() + '.tmp')
    try {
        $archive = [IO.Compression.ZipFile]::Open($tempPath, [IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($name in $Files.Keys) {
                [IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $archive, $Files[$name].FullName, $name, [IO.Compression.CompressionLevel]::Optimal
                ) | Out-Null
            }
        }
        finally {
            $archive.Dispose()
        }
        Move-Item -LiteralPath $tempPath -Destination $ArchivePath -Force
    }
    finally {
        if (Test-Path -LiteralPath $tempPath -PathType Leaf) {
            Remove-Item -LiteralPath $tempPath
        }
    }
}

function Write-PackageInfo {
    param([string]$Path)

    $artifact = Get-Item -LiteralPath $Path
    $hash = Get-FileHash -LiteralPath $Path -Algorithm SHA256
    Write-Output "Path   $($artifact.FullName)"
    Write-Output "Bytes  $($artifact.Length)"
    Write-Output "SHA256 $($hash.Hash)"
}

function Write-PackageChecksums {
    param(
        [string]$Path,
        [System.Collections.IDictionary]$Files
    )

    $checksums = foreach ($name in $Files.Keys) {
        $hash = (Get-FileHash -LiteralPath $Files[$name].FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $name"
    }
    [IO.File]::WriteAllText($Path, ($checksums -join "`n") + "`n", [Text.UTF8Encoding]::new($false))
}
