<p align="center"><img src="assets/logo.png" width="76" alt="图注"></p>

# 图注 · TuZhu

> **以前，你需要想办法告诉 AI 你看到了什么。现在，你只需要指给它看。**

[English](README.md) · 简体中文

[构建和使用 macOS 14+ 实验版](macos/README.md) · 支持 Apple 芯片和 Intel

[![Release 1.1.0](https://img.shields.io/badge/release-v1.1.0-1769bf)](https://github.com/bigsmartben/TuZhu/releases/tag/v1.1.0)
[![Download Windows x64](https://img.shields.io/badge/download-Windows_x64-087c72)](https://github.com/bigsmartben/TuZhu/releases/download/v1.1.0/ImgLabel.exe)
[![发布附件总下载次数](https://img.shields.io/github/downloads/bigsmartben/TuZhu/total?label=%E5%8F%91%E5%B8%83%E9%99%84%E4%BB%B6%E4%B8%8B%E8%BD%BD)](https://github.com/bigsmartben/TuZhu/releases)
[![Windows build](https://github.com/bigsmartben/TuZhu/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/bigsmartben/TuZhu/actions/workflows/windows.yml)
[![Apache 2.0](https://img.shields.io/badge/license-Apache--2.0-45566d)](LICENSE)

**框好，发给 AI：「如图修改。」** 这几个按钮照哪个改，那个按钮移到哪，直接在图上框出来。同一项修改共用一个编号，不用再解释「这个」指哪个。

[**下载 Windows x64 版**](https://github.com/bigsmartben/TuZhu/releases/download/v1.1.0/ImgLabel.exe) · 免安装 · 离线使用

![以第一个配置按钮为参照修改另外两个，移动查看审计日志按钮，删除旧版规则编辑器入口](assets/demo.gif)

## 一张截图，交代五处修改

看下图的 **④**。实线框标出「查看详情」，右边的虚线框就是你希望它出现的位置。两个框共用一个编号，同一张图上再加几条要求，也能看清谁要移到哪里。

![同一张图标出调整字号、参照修改、删除入口、移动按钮和新增搜索框五条要求](assets/mixed.png)

如果 Codex 已经能看到设计稿，直接框出「设计不符」的地方。没有设计稿，就拿当前页面做参照。只有画面里看不出来的要求才需要补一句，比如新搜索框里要显示什么提示文字。

## 「这四个按钮，都照第一个改」

选「参照修改」，先框住要保留的「标准按钮」，再依次框「新建」「草稿」「导出」「归档」。双击标签写一次「统一高度和圆角」，整组都适用。右键结束这组，接着标下面的筛选控件。

![第一组让四个按钮向标准按钮看齐，第二组让按状态筛选向标准筛选看齐](assets/references.png)

把图粘贴到支持图片输入的 Codex、Cursor 或 Claude Code 对话里，补一句「请按图改第 1、2 组，两个参照都保持不变」。下一轮打开页面，沿着编号逐项核对。**发给 AI 的修改清单，也是你自己的验收清单。**

## 就拿眼前的页面试试

1. 把 `ImgLabel.exe` 放在固定目录，双击后在系统托盘找到图注。首次运行默认开启「登录时自动启动」，可在托盘右键菜单中关闭。
2. 按 **Ctrl + Alt + X** 冻结画面，拖出选区。如果快捷键被占用，可从托盘选择「立即截图」或「快捷键设置」。
3. 标完点「完成」，在 Codex 或其他支持图片的应用里按 **Ctrl + V**。点「撤销」退一步，按 **Esc** 放弃整次截图。

**用中文操作，发英文标注。** 右键单击托盘图标，把「界面语言」设为简体中文，「标注语言」设为 English。默认界面跟随 Windows，中文系统使用简体中文，其他系统使用英文。标注默认跟随界面。你手写的说明保留原文。

**截图在本机处理。** 图注在内存里合成图片，只把选区和标注复制到剪贴板，不保存截图历史，也不上传图片。剪贴板历史、云同步和粘贴后的图片由 Windows 和接收应用各自管理。

[隐私说明](PRIVACY.md) · [更新日志](CHANGELOG.md) · [参与贡献](CONTRIBUTING.md) · [安全说明](SECURITY.md)
