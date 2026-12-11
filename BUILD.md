# Build TuZhu for Windows x64

[简体中文](BUILD.zh-CN.md)

Install Visual Studio 2022 or Visual Studio 2022 Build Tools with the **Desktop development with C++** workload and a Windows SDK. Install CMake 3.21 or later, or select **C++ CMake tools for Windows** in the Visual Studio Installer. The build script looks for CMake on `PATH` and in the Visual Studio 2022 installation.

## Build and test

Run this command from the repository root or the root of the extracted source ZIP.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Test
```

The script builds an x64 Release executable with the static MSVC runtime (`/MT`), runs the CTest suite, and copies the executable to `dist/ImgLabel.exe`. It prints the file size and SHA-256 digest. Omit `-Test` if you only need the executable. Build intermediates are written to `build/`.

To rerun CTest in an existing build with `cmake` and `ctest` on `PATH`, run the following commands.

```powershell
cmake --build build --config Release --target imglabel_tests --parallel
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

## Package the downloads

After building the executable, run these commands in order.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-source.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-release.ps1
```

| File in `dist/` | Contents |
| --- | --- |
| `ImgLabel.exe` | Portable Windows x64 app |
| `ImgLabel-source.zip` | Source, build scripts, tests, public documentation including `PRIVACY.md`, and images |
| `TuZhu-1.1.0-win-x64.zip` | Executable, source ZIP, public documentation including `PRIVACY.md`, images, and checksums for the included files |
| `SHA256SUMS.txt` | SHA-256 digests of the three downloads |

Check a download's digest with `Get-FileHash -Algorithm SHA256` and compare it with the matching line in `SHA256SUMS.txt`. After extracting the Windows ZIP, use the checksum file included in the ZIP to check individual files. To rebuild from the source ZIP, extract it to an empty directory and run the build command above.

The Windows build workflow runs the same build, tests, and packaging commands, checks the download and Windows ZIP checksums, and rebuilds and tests from the extracted source ZIP. The four outputs are available in the workflow run's `TuZhu-win-x64` artifact. Dependabot checks for GitHub Actions updates monthly.
