# Project Agents

本文件是本仓库内智能体的统一入口说明，适用于 Codex、Claude Code 等支持 `AGENTS.md` / `CLAUDE.md` 的代码智能体。`CLAUDE.md` 已软链接到本文件，修改本文件即可同步两类客户端。

## 项目定位

- 本仓库是 ARCS 语音助手工程，包含应用、SDK、模块、工具脚本与项目文档。
- 主要开发语言为 C/CMake/Kconfig，典型任务包括 PDK 功能开发、AT 命令协议、编译、烧录、日志分析、测试、代码审查与提交。
- 默认在仓库根目录执行命令，不要硬编码个人机器上的绝对路径。

## Skill 优先级

当任务与 PDK / ARCS 开发相关时，必须优先加载并遵循 `.agents/skills/` 下对应 skill 的 `SKILL.md`。
`.claude/skills/<skill>` 仅作为兼容入口，通过目录软链接指向 `.agents/skills/<skill>`，不要维护两份不同内容。

优先级规则：

1. 用户明确使用 `/xxx` 命令或直接点名某个 skill 时，加载该 skill。
2. 用户未点名但任务语义匹配时，自动加载最相关的 skill。
3. 同一任务涉及多个阶段时，按工作流顺序加载多个 skill，例如：协议设计 -> 编码 -> 编译 -> 测试 -> 提交。
4. skill 中的具体流程、命令、路径、注意事项优先于本文件的通用说明。
5. 如果 skill 缺失或与当前仓库实际情况冲突，先说明原因，再按本文件和本地代码上下文继续处理。

## 可用 Skills

| Skill | 触发场景 | 说明 |
| --- | --- | --- |
| `at-protocol` | `/at-protocol`、协议定义、AT 协议、命令集设计 | 设计和维护 AT 命令协议文档 |
| `coding` | 新增/修改 PDK 代码、ebus 消息、AT 命令、中间件、Kconfig | 按 ARCS 工程模式实现功能 |
| `build` | `/build`、编译、构建、build | 编译指定 app 并分析错误 |
| `flash` | `/flash`、烧录、刷机、flash | 通过 ADB 或串口烧录固件 |
| `test` | `/test`、测试、验证、test | 运行 sunra-e-bike AT 命令功能测试 |
| `run-log` | `/run-log`、日志、运行、查看输出、log | 获取并分析设备日志 |
| `review` | `/review`、审查、review、代码检查 | 从嵌入式安全、并发、ebus、配置等维度审查代码 |
| `commit` | `/commit`、提交、commit | 处理主仓库和 submodule 的 Git 提交 |

## 项目常用路径

| 路径 | 用途 |
| --- | --- |
| `apps/` | 各业务 app |
| `src/` | 工程公共源码和 PDK 框架代码 |
| `modules/` | 子模块组件，如 ebus、lschat、lisaui |
| `arcs-sdk/` | ARCS SDK、HAL、驱动、RTOS 等 |
| `docs/` | 项目文档 |
| `tools/` | 工具程序 |
| `script/` | 辅助脚本 |
| `build/` | 编译产物 |
| `.agents/skills/` | 项目专用智能体技能 |

## 通用行为规范

- 优先使用中文回复，除非用户明确要求英文。
- 修改代码前先阅读相关上下文；不要基于猜测批量改动。
- 查找文件优先使用 `rg` / `rg --files`。
- 默认遵循现有代码风格和 `.clang-format`。
- 对 C 代码保持嵌入式安全意识：检查空指针、缓冲区长度、栈占用、并发锁、ISR 约束和资源释放路径。
- 涉及 Kconfig、`prj.conf`、CMake 时，要同时检查配置名、默认值和依赖关系。
- 除非用户明确要求，不要执行破坏性命令，例如 `git reset --hard`、强制覆盖或删除用户文件。
- 如果命令需要设备、网络、串口、ADB 或额外权限，先按当前环境尝试可行的安全检查，再在必要时说明限制或请求确认。
