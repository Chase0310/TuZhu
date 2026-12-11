# Windows Release 集成复跑

从仓库根目录运行。需要 Windows 10/11、Python 3.10 或更高版本，以及已构建的 `dist/ImgLabel.exe`。脚本使用 Python 标准库和 Win32 API，运行报告记录实际系统版本和显示环境。

```powershell
python -B -X utf8 tests/integration/run.py
python -B -X utf8 tests/integration/run.py --evidence evidence
```

可用 `--exe` 指定另一个已构建的 Release。指定 `--evidence` 后，脚本按需创建目录并写入 `integration-results.json` 和合成场景的 `integration-*.png`。有 `FAIL` 时脚本返回 1。证据包含 Release 哈希和每项的预期行为、步骤、实测和结论。

中文回归固定使用简体中文。如果当前会话已占用 Ctrl + Alt + X，加入 `--hotkey F10` 或 `--hotkey F11`；替代组合只写入本次测试配置。

用例启动到新建的非输入桌面，并在进程中确认 `ImgLabel.TestSurface` 后才发截图命令。`tests/integration/fixture.py` 在内存中绘制合成项目界面，以具名共享内存提供原图和接收产品已编码的 CF_DIB/PNG。关闭脚本会释放共享内存并删除本次唯一应用配置项。按键、拖框和按钮点击通过用例桌面的窗口消息发给原生界面。快捷键冲突及退出释放使用实际的 `RegisterHotKey`。

桌面隔离探测入口如下。

```powershell
python -B tests/integration/isolation.py
python -B tests/integration/isolation.py --probe-shared-station
```

实体键盘唤醒、系统剪贴板及 Codex 粘贴、登录触发和跨屏混合 DPI 在 [现场验收](../onsite/README.md) 中验证。后台 Esc 由前台应用处理、任务栏与 Alt+Tab、系统托盘也需要在实际登录桌面观察。性能采样见 [Windows 性能复测](../perf/README.md)。

## 双语集成与示例成图

```powershell
python -B -X utf8 tests/integration/languages.py --evidence evidence/languages
```

此入口同样支持 `--exe`，并会创建证据目录。它检查首次默认语言、中英文原生托盘菜单及选中状态、界面和标注独立切换、跟随界面、重启、双语说明保留和英文工具栏操作。语言切换命令发往测试进程，托盘菜单文案和状态通过原生菜单句柄读取。

`mixed-en.png`、`references-en.png`、`mixed-zh-CN.png` 和 `references-zh-CN.png` 均由该 Release 编码，原图使用对应语言的合成界面。`language-results.json` 包含成图哈希和逐项实测。成图经测试进程的专用内存接收区保存。

英文工具栏的离屏渲染可用以下入口复跑。夹具同时检查 96、120、144、192 DPI 下的按钮命中，并保存常规屏宽及窄屏效果图。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/visual/run.ps1 -EvidenceDirectory evidence/visual
```

## Explorer 托盘探针

在允许测试进程短暂注册托盘图标的 Explorer 登录桌面运行。脚本通过 Explorer API 核对图标出现和退出后的移除，并检查后台窗口、隔离自启动配置及热键注册释放。它使用临时应用配置，通过测试模式禁用真实截图，并只读比较真实剪贴板序号和 Run 键。

```powershell
python -B -X utf8 tests/integration/tray_probe.py --evidence evidence/tray.json
```
