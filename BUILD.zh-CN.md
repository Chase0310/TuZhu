# 图注 Windows x64 构建

[English](BUILD.md)

安装 Visual Studio 2022 或 Visual Studio 2022 Build Tools，并选择 **使用 C++ 的桌面开发** 工作负载和 Windows SDK。安装 CMake 3.21 或更新版本，也可以在 Visual Studio 安装程序中选择 **用于 Windows 的 C++ CMake 工具**。构建脚本会在 `PATH` 和 Visual Studio 2022 安装目录中查找 CMake。

## 构建与测试

在仓库根目录或源码 ZIP 的解压目录中运行以下命令。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Test
```

脚本使用 MSVC 静态运行库（`/MT`）构建 x64 Release 版，运行 CTest 测试，再把程序复制到 `dist/ImgLabel.exe`。脚本会输出文件大小和 SHA-256 摘要。只构建程序时可省略 `-Test`。中间文件写入 `build/`。

已有构建目录且 `cmake` 和 `ctest` 都在 `PATH` 中时，可运行以下命令重新测试。

```powershell
cmake --build build --config Release --target imglabel_tests --parallel
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

## 生成下载文件

构建程序后，依次运行以下命令。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-source.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-release.ps1
```

| `dist/` 中的文件 | 内容 |
| --- | --- |
| `ImgLabel.exe` | 免安装 Windows x64 程序 |
| `ImgLabel-source.zip` | 源码、构建脚本、测试、公开文档（含 `PRIVACY.md`）和配图 |
| `TuZhu-1.1.0-win-x64.zip` | 程序、源码 ZIP、公开文档（含 `PRIVACY.md`）、配图和包内文件校验清单 |
| `SHA256SUMS.txt` | 三个下载文件的 SHA-256 摘要 |

使用 `Get-FileHash -Algorithm SHA256` 计算下载文件的摘要，再与 `SHA256SUMS.txt` 中对应的行比对。解压 Windows ZIP 后，可使用包内的校验清单核对其中的文件。要从源码 ZIP 重新构建，请将它解压到空目录，再运行上面的构建命令。

Windows 构建工作流执行同样的构建、测试和打包命令，校验下载文件和 Windows ZIP 内的文件，并从解压后的源码 ZIP 重新构建和测试。四个输出文件可在工作流运行页面的 `TuZhu-win-x64` 构建产物中下载。Dependabot 每月检查 GitHub Actions 依赖更新。
