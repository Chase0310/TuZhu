<p align="center"><img src="assets/logo.png" width="76" alt="TuZhu"></p>

# TuZhu · 图注

**Stop describing your UI. Just point.**

English · [简体中文](README.zh-CN.md)

[Build and use the experimental macOS 14+ app](macos/README.md) · Apple silicon and Intel

[![Release 1.1.0](https://img.shields.io/badge/release-v1.1.0-1769bf)](https://github.com/bigsmartben/TuZhu/releases/tag/v1.1.0)
[![Download Windows x64](https://img.shields.io/badge/download-Windows_x64-087c72)](https://github.com/bigsmartben/TuZhu/releases/download/v1.1.0/ImgLabel.exe)
[![Total release asset downloads](https://img.shields.io/github/downloads/bigsmartben/TuZhu/total?label=release%20asset%20downloads)](https://github.com/bigsmartben/TuZhu/releases)
[![Windows build](https://github.com/bigsmartben/TuZhu/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/bigsmartben/TuZhu/actions/workflows/windows.yml)
[![Apache 2.0](https://img.shields.io/badge/license-Apache--2.0-45566d)](LICENSE)

**Mark it up. Tell your AI: “Make these changes.”** Box the buttons that should match and the one to copy. For a move, box the button and its destination. The boxes for each change share a number, so you never have to explain which one you mean.

[**Download for Windows x64**](https://github.com/bigsmartben/TuZhu/releases/download/v1.1.0/ImgLabel.exe) · No installer · Works offline

![Match two Configure buttons to the first, move View audit log, and remove Legacy rules editor](assets/demo-en.gif)

## One screenshot, five changes

Look at **④** below. The solid box marks **View Details**. The dashed box shows where it belongs. Both carry the same number, so you can add other requests without losing the connection.

![Five requests on one screen, including a font size change, a button reference, a deletion, a move and a new search box](assets/mixed-en.png)

If Codex already has your design, mark a **Design mismatch**. Otherwise, use the screen itself as a reference. Add a note for anything the pixels can’t tell you, like the placeholder text for a new search box.

## “Make these four look like this one”

Choose **Match reference**. Box the button you want to keep, then box **New**, **Drafts**, **Export** and **Archive**. Double-click a label to add “Match height and corner radius” once for the whole group. Right-click to start another group.

![Four buttons share reference 1, while the filter uses a separate reference 2](assets/references-en.png)

Paste the image into a chat that accepts screenshots, such as Codex, Cursor or Claude Code. Try adding “Apply items 1 and 2. Keep both reference controls unchanged.” When the next build is ready, use the same numbers to check the result.

## Try it on the screen in front of you

1. Put `ImgLabel.exe` somewhere permanent and run it. Look for TuZhu in the system tray. **Start at sign-in** is enabled on first run. Right-click the tray icon to turn it off.
2. Press **Ctrl + Alt + X** and drag to select a region. If the shortcut is taken, choose **Capture now** or **Hotkey settings** from the tray.
3. Annotate, click **Finish**, then press **Ctrl + V** in Codex or another app that accepts images. **Undo** steps back once. **Esc** discards the entire capture.

**Work in one language, share in another.** Right-click the tray icon to choose **Interface language** and **Annotation language** independently. The interface follows Windows by default, using Simplified Chinese for Chinese display languages and English otherwise. Labels follow the interface unless you choose a different language. Your own notes stay as typed.

**TuZhu processes screenshots locally.** It works in memory and copies the selection to the Windows clipboard. It keeps no screenshot history and uploads nothing. Windows clipboard history, cloud sync and the receiving app have their own settings.

[Privacy](PRIVACY.md) · [Release notes](CHANGELOG.md) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md)
