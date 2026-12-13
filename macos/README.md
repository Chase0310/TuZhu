# TuZhu on macOS · 图注 Mac 版

Requires macOS 14 or later and Xcode Command Line Tools with a macOS 14+ SDK.
Run from the repository root in a logged-in desktop session.

需要 macOS 14 或更高版本，以及包含 macOS 14 或更新版 SDK 的 Xcode 命令行工具。在 Mac 桌面登录后，从仓库根目录执行以下命令。

```sh
bash macos/build.sh --test
open build/TuZhu.app
```

The script builds an ad hoc signed universal app (Apple silicon and Intel).
Omit `--test` to skip the shared C++ model tests and the synthetic 2× canvas tests.
The canvas tests use a private pasteboard and write a mock image to `build/example.png`.
The app has no Developer ID signature or Apple notarization.

Reopen TuZhu from the Dock to bring back the launch window or the active editor. A new ad hoc build can require removing and adding TuZhu again in Screen Recording settings.

## Capture and annotate

1. Click **Capture now** in the launch window or the menu bar, or press **⌥⌘X**. If another app owns the shortcut, use the menu. Allow screen recording in System Settings → Privacy & Security and restart TuZhu if prompted.
2. Drag across the frozen display under the pointer. Press **Esc** to cancel. Drag a blue handle to resize the selection. Hover over an icon for its name. Drag the dotted grip to reposition the toolbar. For example, select Move and mark the source first, then the destination.
3. Type in the field beside the box. Return saves, Esc discards the edit, and drawing the next box saves the current note. Right-click to end a reference group. Double-click a label to edit its note or drag it to reposition it. Use **⌘Z** to undo.
4. Click **✓** (Copy & Finish) and press **⌘V** in an app that accepts PNG images. TuZhu keeps the capture in memory. The system and receiving app control clipboard history and sync.

Choose interface and annotation languages separately from the menu before capturing.
This version captures one display at a time and has no login item or configurable shortcut.

## 截图与标注

脚本生成兼容 Apple 芯片和 Intel 的通用应用，仅作本地签名，未经 Apple 公证。省略 `--test` 可跳过测试。测试使用模拟的二倍分辨率图片和独立剪贴板，结果保存在 `build/example.png`。

从程序坞再次打开图注，可以调出启动窗口或正在编辑的截图。本地重新编译后，若录屏开关已开启但截图失败，可能需要在录屏设置中移除图注，再添加新版本。

1. 在启动窗口或菜单栏中点「立即截图」，或按 **⌥⌘X**。快捷键被占用时请用菜单。首次使用按提示在「系统设置 → 隐私与安全性」允许屏幕录制，按系统提示重启图注。
2. 在鼠标所在的屏幕拖出选区，按 **Esc** 可取消。拖动蓝色控制点调整选区，悬停查看工具名称，拖动左侧点阵移动工具栏。例如，选择「移动」，先框原位置，再框目标位置。
3. 在标注框旁直接输入说明，回车保存，Esc 取消本次输入。直接框下一处也会保存当前说明。右键结束参照组，双击标签编辑说明，拖动标签调整位置，按 **⌘Z** 撤销。
4. 点 **✓**（复制并完成），在支持 PNG 图片的应用中按 **⌘V** 粘贴。图注在内存中处理截图，剪贴板历史与同步由系统和接收应用管理。

截图前可在菜单中分别设置界面语言和标注语言。当前每次截取一块屏幕，暂不支持登录自启或自定义快捷键。
