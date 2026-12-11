# Contributing · 参与贡献

Issues and pull requests are welcome in English or Simplified Chinese. Describe the screen you were reviewing, the action you took and what you expected to see. Use a mock screen or redact sensitive information before attaching a screenshot.

1. Follow the [build guide](BUILD.md) and run `scripts/build.ps1 -Test` in PowerShell.
2. Keep changes focused. For new UI text, update both languages in [localization.h](src/localization.h). Test both interfaces, including a capture with the other annotation language.
3. Include the commands you ran, the results and any checks you could not run. For a visual change, include an example at the affected Windows scale.

Keep local evidence, internal planning notes and editor configuration out of pull requests. For sensitive reports, see [Security](SECURITY.md).

## 中文

欢迎用中文或英文提交 Issue 和拉取请求。请描述当时验收的界面、操作步骤和预期结果。附图前请使用模拟内容，或先去除敏感信息。

1. 按[构建指南](BUILD.zh-CN.md)配置环境，在 PowerShell 中运行 `scripts/build.ps1 -Test`。
2. 每次改动聚焦一个问题。新增界面文字时，在 [localization.h](src/localization.h) 同时补齐中英文。两种界面都要检查，并试一次界面与标注语言不同的截图。
3. 说明执行过的命令、结果和未验证项。涉及显示效果时，附上对应 Windows 缩放比例下的示例。

本地验收记录、内部方案和编辑器配置请保留在本地。敏感问题请参阅[安全说明](SECURITY.md)。
