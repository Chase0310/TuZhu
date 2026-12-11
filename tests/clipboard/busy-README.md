# 真实剪贴板占用测试

在安装有 Visual Studio 2022 x64 C++ 工具和 Windows SDK 的 Windows 登录会话中，从仓库根目录执行。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\clipboard\busy-run.ps1
```

测试用隐藏窗口短暂占用系统剪贴板，核对 Windows 返回的占用窗口，然后在另一线程用第二个隐藏窗口和 2×2 合成样本调用生产 `CopyFrame`。成功条件是实际 `OpenClipboard` 调用被拒绝、`CopyFrame` 返回失败、清空及提交哨兵调用次数为零，并由夹具释放剪贴板锁。其他程序已经占用剪贴板时，测试会在启动工作线程前退出。

清空和提交 API 在编译期替换为返回失败的哨兵。脚本在运行前检查可执行文件的剪贴板 API 导入，允许打开、关闭、核对占用窗口和注册 PNG 格式。
