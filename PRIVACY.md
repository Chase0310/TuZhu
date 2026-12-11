# Privacy · 隐私说明

## What stays on your PC

TuZhu captures the desktop in memory when you start a capture. Until you choose **Finish**, you can press **Esc** to discard the entire session without replacing your clipboard. On success, TuZhu copies only the selected area and its annotations. It does not keep a screenshot library, upload images, send telemetry or contact an AI service.

Windows stores your shortcut, startup preference and language choices under `HKEY_CURRENT_USER\Software\ImgLabel`. On first launch, TuZhu enables start at sign-in for the current user. Turn off **Start at sign-in** in the tray menu to remove its entry from the Windows Run key. To uninstall, turn it off, choose **Exit** and delete the executable. Preferences may remain in the registry.

## What you share

Windows clipboard history or cloud sync may retain images. When you paste an image into a coding assistant or chat, that service handles the copy under its own policies. Check what is visible before pasting. **Delete** marks an item for removal but leaves its pixels readable. Crop out sensitive information or use a separate redaction tool.

For a security concern, see [Security](SECURITY.md).

## 哪些内容留在电脑上

启动截图时，图注将桌面画面暂存在内存中。点「完成」前按 **Esc** 会放弃整次截图，原剪贴板保持不变。复制成功后，剪贴板中只有选区和标注。图注不保存截图库，不上传图片，不发送遥测，也不直接连接 AI 服务。

快捷键、自启动偏好和语言选择保存在当前用户的注册表项 `HKEY_CURRENT_USER\Software\ImgLabel`。首次运行会为当前用户开启登录自启动。在托盘菜单取消「登录时自动启动」即可移除 Windows 的启动项。卸载时先取消自启动，再选择「退出程序」并删除 EXE。偏好设置可能仍保留在注册表中。

## 哪些内容会被分享

Windows 剪贴板历史或云同步功能可能保留图片。粘贴到编程助手或聊天应用后，接收方按自身规则处理副本。粘贴前请检查画面。「删除」只表达修改意见，框内原文仍然可见。请将敏感信息排除在选区外，或先用专门的脱敏工具处理。

如需反馈安全问题，请参阅[安全说明](SECURITY.md)。
