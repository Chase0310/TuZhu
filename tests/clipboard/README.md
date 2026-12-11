# 剪贴板提交分支测试

安装 Visual Studio 2022 x64 C++ 工具和 Windows SDK 后，从仓库根目录运行。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\clipboard\run.ps1
```

脚本编译实际的 `CopyFrame`，并在编译时把 Windows 剪贴板 API 替换为记录调用的函数。运行前检查可执行文件的导入表。图像来自内存中固定的两像素样本，DIB 和 PNG 由生产编码逻辑生成。编译产物位于 `build/clipboard-test`。

测试检查两个格式均成功、仅 DIB 成功、仅 PNG 成功和两个格式均失败时的调用顺序、返回值、数据格式和内存归属。另检查打开失败及清空失败时的调用顺序和返回值。
