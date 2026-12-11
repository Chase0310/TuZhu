# Windows 性能复测

先从仓库根目录运行 `./scripts/build.ps1`。Python 采样工具使用 Windows 版 Python 3.11 或更新版本及标准库。GDI 探针使用 PowerShell 7.4 或更新版本、VS 2022 C++ 工具和本次 Release 的静态库。

~~~powershell
New-Item -ItemType Directory -Force -Path evidence
python -B tests/perf/measure_idle.py dist/ImgLabel.exe evidence/perf-idle.json
python -B tests/perf/measure_cycles.py dist/ImgLabel.exe evidence/perf-cycles.json
./tests/perf/measure_gdi.ps1 -OutputPath evidence/perf-gdi.json
~~~

- 空闲采样默认预热 15 秒，再按整机逻辑处理器容量统计至少 300 秒的进程 CPU 时间。采样点记录私有工作集、进程句柄、GDI 对象、进程 I/O 和按 PID 查询的四类 TCP/UDP 端点数。需要使用当前配置文件注册临时快捷键 Ctrl + Alt + Shift + F23。空闲期间请勿触发该快捷键。
- 循环采样在新建的非输入桌面上启动程序。每次通过 `WM_HOTKEY` 启动并选区，添加一个「与设计不符」框，再交替操作「完成」和 Esc。截图是内存中的合成图，「完成」实际编码的 DIB 和 PNG 通过共享内存校验。等待每次关闭后 0.25 秒采样，最后额外等待 15 秒。该场景只在应用确认截图和剪贴板夹具已启用后开始。
- 两个 Python 工具复制 EXE 到各自的临时目录，并先校验源文件和副本的 SHA-256。它们使用各自的一次性程序配置文件，退出后删除对应注册表分支，记录真实自启动值是否发生变化。
- GDI 探针在实际输入桌面调用 21 次生产 `CaptureDesktop`，每次采集完成即释放画面。输出只含分辨率、构建信息和计时。探针用于测量真实的 GDI 冻结开销，循环工具用于测量隔离的热键到可框选开销。
- I/O 计数覆盖整个进程，文件写入和各类设备写入共享计数。端点表按时点查询，瞬时连接可能落在采样间隔内。私有工作集使用 Win32 的 `PROCESS_MEMORY_COUNTERS_EX2`，要求 Windows 10 22H2 或 Windows 11 22H2 及其 2023 年 9 月累积更新，或者更新的版本。
