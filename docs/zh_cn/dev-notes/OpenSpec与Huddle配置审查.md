# OpenSpec 与 Huddle 配置审查

## 2026-12-31 返工验收

**R2、R3 通过，R1 按博士指示暂缓复验。** 当前范围无需 DSH 继续返工。本次复核 [DSH 返工报告](./OpenSpec配置执行报告.md)对应的 `7c823d235`，确认该提交已纳入个人接力分支 `3609aefb0`。下方初审及返工交接语仅存档。

- **R2 通过。** 对比初审版本 `5f516c0a8`，OpenSpec 和技能目录仅在配置顶层新增 `skillsScope: project`。原有 15 个项目技能和 7 个 OpenSpec 技能保留，目标为 codex、dsh。公司机 OpenSpec 2.5.0 报告项目健康，更新预览为 `asks: false`，只列出一项用户级配置更新，未执行更新。
- **严格校验通过。** 临时变更含实际需求与场景，未使用 `skip_specs`。完整样例校验退出 0，移除唯一场景后按预期退出 1 并指出缺失场景。任务、实施和归档指令均读到项目交接要求。临时文件已清理，活动变更为零。
- **R3 通过。** 已核对回退说明要求先检查备份和后续成果，只撤销本次引入且不再使用的文件，保留正式需求、归档及个人数据。未执行卸载或回退。
- **R1 暂缓。** 保留 DSH 的原始结论，本轮未运行 Huddle 或改动其配置。后续协作按[双机部署手册](./多模型协作与双机部署手册.md)分项验收，本轮不涉及桌面会话、飞书或双机联调。

## 2026-12-30 初审记录

2026-12-30，规划端 Codex 复核 [Harness 执行报告](./OpenSpec配置执行报告.md)与[配置待办](./OpenSpec与Huddle配置待办清单.md)。审查范围为 `80efa46d7..0557d85b4` 及公司电脑当前配置。结论为 **需修复**。OpenSpec 当前可以串行交接。Huddle 本机 MCP 只读查询可用，CLI 连接未通过。

## 交回 Harness 的问题

### R1 · H4 · Huddle 命令行与后台服务连接失败

在本机复测两次，`huddle profiles` 均退出 1，连接 `huddle.sock` 超时并报 Windows 错误 10022。独立使用 .NET 连接同一本机套接字也返回 10022。`huddle doctor` 两次报后台未运行，但后台进程和回环监听均存在，MCP 的 `list_agents` 调用成功。[诊断程序](https://github.com/DevriesL/huddle/blob/v2.7.0/src/setup/doctor.rs#L448-L463)会把状态探测错误统一显示为未运行。昨天的成功记录不足以证明今天的命令行可用，当前无法确定失败根因。

另有一项会话限制。本次 Codex 在 herdr-app 外，`huddle status` 和 `huddle peers` 因缺少可识别的终端身份被拒绝。[入口判断](https://github.com/DevriesL/huddle/blob/v2.7.0/src/main.rs#L162-L200)豁免了 `profiles` 和 `doctor`，这两项的连接失败需要单独排查。

**复验要求**：用新开的普通 PowerShell 在同一 Windows 用户下核对实际程序、服务及运行目录，先复测 `huddle status`、`huddle profiles`、`huddle peers`、`huddle doctor`。区分运行环境差异和后台故障。若仅在 Codex 环境失败，记录两个环境各自的结果。若普通终端也失败，先查服务启动记录、套接字和现有会话，再选择不影响在用会话的修复方式。保留真实身份与认证设置。复验应能列出配置、探测后台、只读查询会话，空列表可接受。不得启动模型、派发或运行 `selftest`。

### R2 · A3、O2 · 项目范围没有写入交付配置

[执行报告](./OpenSpec配置执行报告.md#o2-项目级初始化与共享技能通过)称已保存 `skillsScope: project`，实际提交的 [config.yaml](../../../openspec/config.yaml) 缺少该字段。已有项目技能仍能加载。`openspec update --dry-run --json` 返回 `asks: true`、`globalSkills.write: possible`。按 [2.5.0 的更新逻辑](https://github.com/Fission-AI/OpenSpec/blob/v2.5.0/src/core/update.ts#L245-L265)，交互更新可能再次询问安装范围。

**复验要求**：补回顶层 `skillsScope: project`，保留中文规则及原有技能。核对 `openspec doctor --json`、更新预览、技能目标和严格校验。不要执行全局更新或重新初始化。

### R3 · D1 · 回退说明可能误删后续成果

[执行报告的回退步骤](./OpenSpec配置执行报告.md#用户设置备份与回退)建议删除整个 `openspec/` 和 Huddle 用户数据目录。后续该目录可能已有正式需求、归档、个人配置和令牌。应改为先核查新增成果和备份，再仅撤销本次引入、确认不再使用的文件。保留用户数据，将彻底清除单独列为可选操作。本次只修订说明，不执行回退。

## 已核对的证据和边界

| 清单项 | 规划端结果 |
| --- | --- |
| A1–A3、D2 | 审查开始时工作树干净，本地与个人远端一致，交付 SHA 为 `0557d85b4bee71d0d0a19460d91180e96ce26826`。32 个文件限于 OpenSpec、共享技能和两份记录。用户级备份存在，未读取凭据内容。A3 的范围记录见 R2。 |
| O1–O3 | OpenSpec 2.5.0 识别正确根目录，doctor 健康。当前 Codex 自动发现 7 个项目技能，已实际加载入口技能。`.openspec-target` 包含 codex、dsh。提案、任务、实施和归档指令都读到了项目交接规则。 |
| O4–O5 | 从报告提取样例原文“只读检查这份样例说明，禁止修改业务文件。”，重建同名临时变更及两项任务。0/2 和 2/2 两个阶段严格校验均通过。沿用 `skip_specs: true`，仅验证无业务变化的交接过程。已清理样例，活动变更为零。Harness 端以其报告为据。 |
| H1–H3 | Huddle 2.7.0、hc 0.1.23 可识别，下载包 SHA-256 与报告一致，安装的可执行文件与压缩包一致。自启、技能链接和 Claude Desktop 的 MCP 注册通过静态检查。 |
| H4 登录提示 | `codex login status` 退出 0，显示已配置 API key。[Huddle 检查](https://github.com/DevriesL/huddle/blob/v2.7.0/src/setup/doctor.rs#L628-L635)还要求输出含 `logged in`，导致该提示。无需据此更换登录方式。未验证密钥的实际调用能力。 |
| H5 | 本机只读 MCP 握手成功，发现 10 个工具，`list_agents` 返回 herdr-app 下 0 个助手。本次 Codex 会话未列出 Huddle MCP 工具，Claude Desktop 的实际加载仍待该端复核。未启动助手、派发或切换模型。 |
| D1–D3 | 交付报告和接力入口存在。回退说明见 R3。D3 的原始聊天回复不在 Git 中，未独立核实。 |

配置 YAML 通过 Prettier，交付差异通过 `git diff --check`。报告和接力记录通过 Markdown 检查。显式检查隐藏目录中的生成文件时，23 份上游技能 Markdown 产生 57 条格式提示。仓库默认 `markdownlint .` 跳过隐藏目录，保留生成文件原样。

## 返工交接语

> 请按 docs/zh_cn/dev-notes/OpenSpec与Huddle配置审查.md 的 R1–R3 处理，在原执行报告逐项回复并附复验结果。保留原有模型、登录方式和业务文件。只处理工具配置与说明，不启动模型或派发任务，不运行 selftest，不执行卸载或清除。无法复现时报告两个环境的差异。提交必要文件并核实个人远端，交回规划端复审。
