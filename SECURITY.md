# Security · 安全说明

TuZhu processes screenshots in memory and writes the selected region and annotations to the Windows clipboard. Windows clipboard history, sync and the app you paste into can retain copies. A **Delete** annotation leaves the original content visible. Never use it to hide a password or access token.

Download from [GitHub Releases](https://github.com/bigsmartben/TuZhu/releases) and compare `Get-FileHash .\ImgLabel.exe -Algorithm SHA256` with the release’s `SHA256SUMS.txt`. Version 1.1.0 is unsigned. A matching hash checks the bytes against the published file, not the publisher’s identity.

To report a suspected vulnerability, use **Security → Report a vulnerability** if available, or contact the maintainer privately. If you have no private channel, open an issue requesting one without including details of the vulnerability. Share the affected version, Windows build, impact and a minimal reproduction privately. Omit real screenshots, credentials and personal data.

## 中文

图注在内存中处理截图，将选区与标注写入 Windows 剪贴板。剪贴板历史、同步和接收应用可能保留副本。「删除」标注会保留原内容，不能用于遮挡密码或令牌。

请从 [GitHub Releases](https://github.com/bigsmartben/TuZhu/releases) 下载，用 `Get-FileHash .\ImgLabel.exe -Algorithm SHA256` 与同一版本的 `SHA256SUMS.txt` 对照。1.1.0 未签名。校验值可检查文件内容是否一致，无法验证发布者身份。

发现疑似漏洞时，优先使用仓库 Security 页面中的「Report a vulnerability」入口。如未显示，请私下联系维护者。若没有私下联系方式，可先发 Issue 请求联系，不要附上漏洞细节。请私下说明软件版本、Windows 版本、影响和最小复现步骤，避免包含真实截图、凭据或个人数据。
