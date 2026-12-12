DataLab 便携版（Windows 10/11 64 位）
====================================

【启动】
1. 收到 DataLab-<批次号>.zip 和同名 .zip.sha256 后，请用 PowerShell 的 Get-FileHash 核对 SHA256。
2. 将完整压缩包解压到独立目录。保持 DLL 和各子目录不变，双击 DataLab.exe。
3. 打开“帮助 → 学习中心”导入演示数据，或自行导入工作表。把项目保存到有写入权限的目录。

【项目与版本】
- 本版使用当前格式的 .dlab 项目。格式不匹配时请新建项目并导入源数据。
- manifest.json 记录批次号、Qt 版本、构建类型及文件哈希。analyticsOnly 为 true 表示独立分析版。
- 反馈问题时请提供批次号、操作步骤和报错文字。请勿发送授权记录或现场数据。

【常见问题】
- 缺少 DLL 或无法启动时，核对 SHA256 后完整解压，确认系统为 64 位 Windows。
- 学习中心无法导入时，检查 sqldrivers\qsqlite.dll 和 help\learning_center.sqlite 是否齐全。
- 发现文件缺失或版本不匹配时，请联系分发人员获取完整压缩包。
