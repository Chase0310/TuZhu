# 图注现场验收

在 Windows 10 1703 或更高版本 x64、Windows 11 x64 的实体设备上分别运行。使用登录桌面上的 64 位 Windows PowerShell 5.1 和发行版 `ImgLabel.exe`。双屏场景使用扩展桌面，把一个与主屏缩放比例不同的副屏排在主屏左侧。

## 环境快照

请在源码仓库或解压后的源码包根目录运行。先构建程序，或将下方 EXE 路径替换为发行版的实际路径。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\onsite\verify.ps1 -Exe .\dist\ImgLabel.exe -OutputDirectory .\evidence\onsite-results
```

默认写入 `onsite-environment.json`。对照发行包 `SHA256SUMS.txt` 核对 EXE。快照记录 Windows 版本、当前会话、活动显示器的原点和物理像素尺寸、系统报告的缩放比例及其折算 DPI（96 × 缩放倍率）、对应 EXE 是否运行和当前用户的 Run 值是否指向它。`leftOfPrimaryMixedDpi` 为 `true` 才表示有左侧副屏与主屏的缩放比例不同。`null` 表示观测不足。每次重试使用新的输出目录，已有同名记录会保留。

## 热键、取消、跨屏和 Codex

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\onsite\verify.ps1 -Exe .\dist\ImgLabel.exe -OutputDirectory .\evidence\onsite-results -Guide
```

按提示手动启动 EXE、使用实体键盘和鼠标，并将 Windows 设置中的显示器排列和缩放与快照核对。使用合成或空白测试页，跨屏时让两侧页面带有易识别的边界以便检查拼接。有已知像素尺寸的测试选区时，将其与脚本报告的图像尺寸核对。按 `P` 记录完成且符合预期，按 `F` 记录完成但不符合，按回车跳过。准备提示处按回车开始采样，输入 `S` 跳过。

五次 Esc 分别覆盖未框选、拖动中、只有参照、只有移动起点和中文输入法组字。跨屏检查完成后按 Esc 返回控制台。到「完成」项时先在控制台按回车采样，再唤醒、框选、标注和点击「完成」，待覆盖层关闭后返回控制台。期间避免其他复制操作。Codex 粘贴只在空白草稿中进行，观察后丢弃草稿。

`onsite-guided.json` 将现场自报放在 `operatorReport`，将可重复观测放在 `machineObservation`。Esc 项以序号前后一致为预期。点击「完成」后，脚本同时观察到序号改变、现场确认完成且剪贴板出现支持的图像格式时，仅读取 DIB 或 PNG 的宽高头部；若仍有所有者窗口，该窗口所属进程须匹配指定 EXE。`NoOwnerWindow` 可能出现在覆盖层销毁后，此时来源仍须结合人工操作确认。若图像元数据未观测到，粘贴项保持 `Unverified`，请用新的输出目录复跑该场景。`ReportedPass` 是人工自报，未执行或无足够证据的项仍须结合机器观测复核。

## 真实重新登录

在固定路径手动启动发行版，使用托盘「登录时自动启动」切换设置。启用时先采环境快照，预期 `currentUserRun` 为 `MatchesExe`。正常注销并重新登录，等待启动项处理完毕，直接运行以下命令并回答提示。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\onsite\verify.ps1 -Exe .\dist\ImgLabel.exe -OutputDirectory .\evidence\onsite-results -LoginCheck Enabled
```

完成启用场景后，通过托盘关闭自启动并复采环境快照，预期 Run 值为 `Missing`。再次正常注销并登录，在手动启动图注前用 `-LoginCheck Disabled` 复跑。使用新的输出目录存放复采的环境快照。

`onsite-login-enabled.json` 的预期是登录后看到托盘，且进程 `MatchingExe`、Run `MatchesExe`。`onsite-login-disabled.json` 的预期是登录后无托盘，且进程 `Absent`、Run `Missing`。是否真的重新登录以及是否手动启动过由现场人员确认。Run 值仅反映启动配置，进程与托盘观测用于检查登录结果。证据仅包含指定的系统和进程状态、图像元数据与有限选项的人工自报。
