# 常驻外壳测试

在安装了 Visual Studio 2022 x64 C++ 工具和 Windows SDK 的 PowerShell 中执行。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\shell\run.ps1
```

如果当前会话已占用 Ctrl + Alt + X，加入 `-Hotkey F10` 或 `-Hotkey F11`，仅在本轮测试配置中改用该组合键。

脚本在临时目录编译测试夹具，创建私有 Windows 桌面，使用覆盖层替身并清理临时注册表配置。自启动读写重定向到 `HKCU\Software\ImgLabelTest\shell-check-<进程号>-<时间戳>`。测试需要当前登录会话允许创建私有桌面。

测试经窗口命令验证快捷键录入、冲突、保存和释放，经模拟热键验证重复唤醒保护，并检查自启动设置、旧路径迁移、图标和 Per-Monitor V2。
