# OpenSpec 与 Huddle 配置待办清单

2026-12-29 · 交给 DeepSeek Harness · 初始状态为待接单

博士已确认本轮只配置两个工具。请先完成 OpenSpec，再配置 Huddle。两项独立验收，一项受阻时继续另一项可安全完成的工作。由 Harness 负责检查环境、执行配置、验证、记录和 Git 同步，规划端后续复核。

## 0. 范围与接单

- [ ] A1 在当前新版仓库核对根目录、分支、工作树、未提交和已暂存内容。公司目录为 `E:\MaaEnd V2`，接力分支为 `codex/fixed-zipline-delivery`。先 fetch 个人远端 `myfork`，干净且可快进时同步。保留他人改动，遇到分叉先查明原因。
- [ ] A2 读取根目录 `AGENTS.md` 及其入口、[原方案](./多模型开发流程与OpenSpec配置交接方案.md)第 4、5、8 节和[兼容性评估](./Huddle与OpenSpec协作评估.md)。本清单把 Huddle 基础配置加入本轮范围，取代旧提示语中“不要安装 Huddle”的限制。原有串行交接方式不变。
- [ ] A3 在本目录创建或续写 `OpenSpec配置执行报告.md`，分 OpenSpec、Huddle 两节，记录负责人、计划提交、工作位置、基线和接单时间。按本清单编号记结果，不重复建表。检查已有配置并备份需要改动的用户设置，备份仅留本机。

**本轮不做**业务开发、上游更新、候选构建、游戏测试或版本切换。不改模型供应商、密钥、计费或默认模型，不把 Claude Code 改接 DeepSeek，不开发适配器，不启用自动派单或多模型并行。不要改旧仓库、无关客户端配置和项目依赖锁文件。

## 1. OpenSpec 项目配置

- [ ] O1 检查 Node.js、OpenSpec、仓库 `openspec/`、`.agents/skills/` 和旧 `.dsh/skills/` 同名技能。优先复用兼容安装，缺失时按[官方安装说明](https://openspec.dev/docs/installation)安装。参考版本为 OpenSpec 2.5.0，要求 Node.js ≥ 22.20.0。记录实际版本、位置和复现命令。
- [ ] O2 在 Git 根目录用 `openspec init --help` 核对参数。首次初始化优先使用 `openspec init --scope project --tools codex,dsh`。已有项目先审查差异，按版本补齐缺项，禁止强制覆盖。确认两端共用的项目技能位于 `.agents/skills/`，保留 MaaEnd 原有技能。
- [ ] O3 让生成的项目配置引用现有规范，中文记录需求、设计、任务与验收。沿用唯一写入负责人、接单回执、编号返工和恢复规则。说明项目补充文件 `handoff.md` 的位置及用途，避免把历史业务计划批量迁入。
- [ ] O4 用临时变更 `verify-tool-handoff` 验证。内容仅为“只读检查一份样例说明，禁止修改业务文件”。写明负责人、允许范围、验收条件和恢复入口。执行 `openspec list` 和 `openspec validate verify-tool-handoff --strict`，核对实际发现并验证了该变更，记录输出摘要和退出码。
- [ ] O5 在 Harness 中实际加载项目技能并复述样例要求，区分“技能自动发现”和“手动读文件”。报告保留最小样例内容及复现步骤，再清理本轮临时变更。Codex 端留给规划端独立复核，不代填通过。

## 2. Huddle 本机配置

- [ ] H1 按[官方配置说明](https://github.com/DevriesL/huddle/blob/v2.7.0/skills/huddle/references/setup.md)检查 Windows 架构、`hc` 或 `herdr`、`huddle`、已有 Codex CLI 和 Claude Code。Huddle 2.7.0 需要 herdr-app 或 herdr ≥ 0.9.5。若两者都缺，说明所需前置软件并单独征得博士同意后再装其中一个，勿顺带安装其他客户端。
- [ ] H2 优先复用兼容版本。若未安装，从[官方发布页](https://github.com/DevriesL/huddle/releases/tag/v2.7.0)获取 Windows x64 包，核对来源和可用校验信息。在解压目录运行 `.\huddle\bin\huddle.cmd install` 查看变更清单，首次不要加 `--yes`。
- [ ] H3 按安装器实际预告，向博士一次说明涉及的用户 PATH、登录自启、桌面 MCP、权限设置及 Codex 后台服务停止风险。保存进行中的工作，按安装器确认步骤执行。若须改动无关客户端且无法跳过，先停在预览阶段并说明影响。不要代答权限弹窗。
- [ ] H4 安装后按需重开终端及 herdr，运行 `huddle status`、`huddle doctor`、`huddle profiles`、`huddle peers`。记录服务状态、已识别客户端、登录状态及异常。未启动助手时列表可为空，不能据此判定通信已通过。
- [ ] H5 在已有受支持桌面端可用时，只读核对 Huddle MCP 能否列出会话。无法访问时标为待该端复核。Huddle 2.7.0 不原生调度 DeepSeek Harness，不伪造 `dsh` 配置。此次跳过会真实调用模型的 `huddle selftest`，不启动助手、不派发任务、不测试自动返工。

## 3. 收尾与交付

- [ ] D1 按编号记录通过、失败、阻塞、未执行或待他端复核，附证据、原因与下一步。写清两台电脑分别需要安装的内容、仓库会同步的文件、用户设置备份和回退方法。不要把“服务可用”写成“跨模型调度已验证”。
- [ ] D2 检查 Markdown、配置和 Git 差异。仅提交必要的 OpenSpec 项目文件、报告及接力摘要。不得提交令牌、含令牌的 MCP 地址、个人设置、原始日志、下载包、备份或缓存。只推送个人分支，核对本地和远端 SHA，失败时注明本机保存位置。
- [ ] D3 给博士一份简短总结，分别说明两项配置结果、仍需本人操作的事项及原因、交付提交，并附一句可转交规划端的复核请求。到此停止。
