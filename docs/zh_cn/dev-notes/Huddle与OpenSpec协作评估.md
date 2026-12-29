# Huddle 与 OpenSpec 协作评估

2026-12-29 调研。本文供博士选择，沿用[原方案](./多模型开发流程与OpenSpec配置交接方案.md)的串行交接，未启用自动派发。核对了 Huddle 2.7.0、OpenSpec 2.5.0 的源码和官方资料，未安装、联调或测算费用。

## 给博士的建议

保留规划端和 DeepSeek Harness。先让模型把 OpenSpec 配好，用一次小任务验证两端能读同一份计划。若最费时间的仍是切换窗口、传话和等回复，再试 Huddle。博士只需描述目标、决定关键取舍、提供必要游戏资料并做实机验收。

| 需要解决的问题 | 原方案 | 加入 Huddle 后 |
| --- | --- | --- |
| 谁做什么、做到什么程度 | 规划模型写需求和验收条件，DeepSeek 执行，规划端独立复核 | 分工保留。可给受支持的助手登记职责，职责描述无法锁定文件写权限 |
| 怎么把任务交出去 | 博士把模型生成的一段交接语交给另一个客户端 | 同机受支持的助手能互相提问、派发和返回结果。桌面端可通过 MCP 启动助手、查看进度、取回回复 |
| 去哪里查决定和证据 | OpenSpec 变更目录记录范围、设计、任务，项目补充的 `handoff.md` 记录负责人、版本和证据 | 沿用仓库记录。发给同一助手的待发消息可能被新版替换，一轮回复也可能只是在提问 |
| 换电脑或恢复中断 | 模型核对本地修改、工作树、个人远端和交付提交 | 仍按原方案恢复。Huddle 的会话、职责、令牌和本地运行环境不会随 Git 自动迁移 |
| 如何避免改错版本 | 只让当前负责人写文件、暂存和提交，按任务核对分支 | 子助手默认共享工作目录，仍须单人写入。并行开发需另外分离工作树、安装目录和游戏资源 |

例如，本次公司仓库落后个人远端 9 个提交，快进后接力分支是 `9914aa16`，v3.6 候选代码却在另一分支的 `d313aa822`。看到最新接力记录，仍需定位对应代码和本机安装。候选回放 15/15 通过，只能登记为待实机验收。以上版本仅作示例，下次由模型重新核查。

## 先让两个客户端读同一份计划

OpenSpec 2.5.0 已支持 Codex（`codex`）和 DeepSeek Harness（`dsh`）。采用项目范围时，两端可共用 Git 根目录的 `.agents/skills/`。源码仓库的旧版说明与现行网站存在差异，以选定版本的 CLI、实际生成文件和两端读取结果为准。公司机发现了 Harness 桌面入口、Codex 和 Claude 命令，Node.js 为 24.14.1。当前仓库未见 OpenSpec 初始化目录，当前 PATH 未找到 openspec、huddle、hc、herdr。客户端登录与服务商计费未查验。

建议由 Harness 依据原方案第 8 节执行。先核对版本、目录和已有技能，尤其检查旧 `.dsh/skills/` 同名副本。候选命令为 `openspec init --scope project --tools codex,dsh`，在目标仓库根目录按实际版本确认后使用。保留项目现有规则和技能，检查是否混入个人配置或绝对路径。项目文件提交至个人分支，另一台电脑仍需准备命令行工具。

**可直接发给 Harness**

> 请接手 MaaEnd 的 OpenSpec 配置。先看 docs/zh_cn/dev-notes/多模型开发流程与OpenSpec配置交接方案.md 第 4、5、8 节和同目录 Huddle与OpenSpec协作评估.md。按原方案登记接单、核对 Git 和工作树，优先评估 OpenSpec 2.5.0 的 codex、dsh 项目级共享技能，中文记录。请代管配置、差异检查、提交、个人远端推送和版本核对。用无业务副作用的样例验证计划、负责人、写入范围和验收项，保留供规划端复核的可复现步骤。按原方案写 OpenSpec配置执行报告.md，列出未验证项和回退方法。不要安装 Huddle、启动业务开发或切换正式版。最后给我一句能转交规划端的审查请求。

**回到规划端**

> 请审查 OpenSpec 配置，核对实际版本、文件差异和远端提交，在这里独立验证相同技能和样例。逐项报告通过、失败或未验证，问题按编号交回执行端。请代管后续记录和 Git 收尾。

新功能、跨模块或跨电脑的变更建议使用 OpenSpec。小修复可沿用已有变更编号和接力记录，不额外复制一套计划。由模型判断规模并解释选择。需求变更、实机验收、归档和发布分别记录。

## 什么时候试 Huddle

Huddle 2.7.0 基于 herdr-app 或 herdr 0.9.5 以上版本。它支持 Claude Code、Codex、Kimi Code、Grok、Antigravity CLI 和 Qoder CLI。自定义配置只能选受支持的客户端类型，无法把 `dsh` 直接注册为受控执行端。MCP 让桌面应用发出指令，无法据此推断 Huddle 能控制该桌面应用。当前对话能否实际调度也需另测。

- **保留 Harness 客户端**。继续原流程。若以后需要自动化，可单独评估 Harness 官方的 headless 或 SDK 入口，先确认能否复用所需规则和权限。Harness Web 的跨会话通信也有自己的适用范围。
- **保留 DeepSeek 模型，接受更换执行客户端**。可试 Codex 规划审查、Claude Code 通过 DeepSeek 官方接口执行。单独隔离执行端的服务商配置，核对实际模型、账单、权限和输出。原 Harness 的会话、技能加载和费用不能直接沿用。两段官方支持仍需组合实测。

安装会涉及用户 PATH、登录自启服务、客户端权限和 MCP 配置，可能关闭 Codex 后台服务并中断已有会话。试点前先保存工作、核对安装清单和备份。连接可信桌面端，限制读取范围，模型服务商可能接收读取的内容。密钥、令牌、账号快照及原始日志均不进入任务消息或 Git。

### 最小试点

1. 在一台 Windows 电脑上准备 herdr-app 和两个已登录的受支持客户端。由模型协助安装 Huddle，运行 `huddle doctor`，检查客户端和服务。按需运行 `huddle selftest`，它会实际调用已安装的客户端，可能计费。
2. 用脱敏的独立样例目录，在同一会话启动规划端和执行端。先只读，验证桌面端能列出目标、发出任务、收到接单回执并取回结果。不要把发出消息当作已接单。
3. 再让唯一执行端改一份样例文档，规划端只读审查并安排一次编号返工。中途换新会话，验证能靠仓库记录恢复。试点不写正式业务、不触发实机、不向上游推送。
4. 比较人工传话次数、总耗时、返工次数和可查费用。只有实际减少人工操作且没有丢失证据、越权或误写，才考虑把派发接入日常开发。失败时保留原有仓库交接。

**试点时给规划端的一句话**

> 请把样例任务交给指定执行端，先让它只读返回任务编号、版本、允许修改的文件和验收项。核对接单后只让它修改指定样例文件。你负责检查真实差异，遇到问题按原编号退回。最后告诉我改了什么、证据在哪里、还需要我决定什么。

## 核对依据

- Huddle [中文说明](https://github.com/DevriesL/huddle/blob/v2.7.0/README.zh-CN.md)、[客户端类型与校验](https://github.com/DevriesL/huddle/blob/v2.7.0/src/config.rs#L217-L224)、[工作目录和返回结果](https://github.com/DevriesL/huddle/blob/v2.7.0/skills/huddle/SKILL.md#L150-L164)、[安装影响](https://github.com/DevriesL/huddle/blob/v2.7.0/skills/huddle/references/setup.md)。
- OpenSpec [客户端支持](https://openspec.dev/docs/supported-tools#deepseek-harness)、[2.5.0 工具注册](https://github.com/Fission-AI/OpenSpec/blob/v2.5.0/src/core/config.ts#L96)、[CLI 参数](https://openspec.dev/docs/cli)。
- DeepSeek [Claude Code 接入](https://api-docs.deepseek.com/quick_start/agent_integrations/claude_code/)、[Harness CLI](https://github.com/deepseek-ai/deepseek-harness/blob/a27af8b2726eccfcbdbffc1c79b5100248bb81bc/apps/cli/README.md)、[Harness 跨会话消息](https://github.com/deepseek-ai/deepseek-harness/blob/a27af8b2726eccfcbdbffc1c79b5100248bb81bc/docs/user/session-control.md)。
