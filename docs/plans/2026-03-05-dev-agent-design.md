# ARCS 语音助手 - 开发智能体设计文档

## 1. 概述

为 ARCS 语音助手工程构建一个基于 Claude Code 技能包的开发智能体，专注于该项目的后续开发。智能体具备自主学习能力和持久化记忆，支持编译、烧录、运行及日志分析、代码审查等核心开发工作流。

## 2. 技术方案

**方案：Claude Code 统一技能包**

利用 Claude Code 现有基础设施：
- **CLAUDE.md** — 项目知识库，每次会话自动加载
- **Skills (.claude/skills/)** — 封装工作流，通过斜杠命令调用
- **Memory (~/.claude/projects/.../memory/)** — 跨会话持久化记忆

零额外依赖，完全基于 Claude Code 原生能力。

## 3. 架构

```
voiceassistant/
├── CLAUDE.md                              # 项目知识库（核心，自动加载）
├── .claude/
│   ├── settings.json                      # 权限配置（扩展）
│   ├── skills/                            # 技能集
│   │   ├── build.md                       # /build - 编译
│   │   ├── flash.md                       # /flash - 烧录
│   │   ├── run-log.md                     # /run-log - 运行 & 日志分析
│   │   ├── review.md                      # /review - 代码审查
│   │   └── learn.md                       # /learn - 自主学习
│   └── settings.local.json                # 本地权限
│
~/.claude/projects/.../memory/             # 持久化记忆
├── MEMORY.md                              # 核心记忆索引
├── build-patterns.md                      # 编译经验
├── debug-insights.md                      # 调试经验
├── code-conventions.md                    # 代码规范
└── app-knowledge.md                       # App 特定知识
```

## 4. 组件详细设计

### 4.1 CLAUDE.md — 项目知识库

核心内容（控制在 200 行以内）：
- 项目概述：嵌入式语音交互方案，RISC-V 架构
- 构建系统：build.sh 用法、工具链环境变量
- 应用列表：所有 apps/ 下应用的简要说明
- 烧录流程：ADB 方式的标准流程
- 源码架构：src/ 目录结构和核心模块说明
- 编码规范：C 语言规范、Kconfig 规则、ebus 消息机制
- 技能命令：可用的斜杠命令列表

### 4.2 Skills — 技能集

#### /build 编译技能
- **触发**：用户说"编译"、"构建"、"/build"
- **参数**：app 名称（可选，默认从上下文推断）、是否清理编译
- **流程**：
  1. 检测目标 app
  2. 检查工具链环境变量
  3. 执行 `./build.sh -S ./apps/<app> [-C]`
  4. 解析编译输出
  5. 失败时分析错误并尝试修复
  6. 记录经验到 memory

#### /flash 烧录技能
- **触发**：用户说"烧录"、"刷机"、"/flash"
- **参数**：app 名称、分区范围（全量/增量）
- **流程**：
  1. `adb devices` 检测设备
  2. 确认目标 app 和分区
  3. 读取资源分区表
  4. recovery → push → reboot
  5. 验证结果

#### /run-log 运行 & 日志分析技能
- **触发**：用户说"日志"、"运行"、"/run-log"
- **参数**：日志过滤条件（可选）
- **流程**：
  1. adb shell 连接设备
  2. 获取日志
  3. 自动分析错误/警告/崩溃
  4. 结合代码上下文解释问题
  5. 记录经验到 memory

#### /review 代码审查技能
- **触发**：用户说"review"、"审查"、"/review"
- **参数**：审查范围（分支 diff / 指定文件）
- **流程**：
  1. 获取代码变更
  2. 检查编码规范
  3. 审查重点：内存安全、资源泄漏、并发安全、ebus 消息正确性、配置一致性
  4. 输出结构化报告
  5. 记录模式到 memory

#### /learn 自主学习技能
- **触发**：用户说"记住"、"学习"、"/learn"，或技能执行中发现新知识
- **流程**：
  1. 分析当前会话知识
  2. 分类：编译/调试/规范/App
  3. 去重检查
  4. 更新 memory 文件

### 4.3 Memory — 记忆系统

#### 文件职责

| 文件 | 内容 | 更新时机 |
|------|------|---------|
| MEMORY.md | 核心索引 | 每次有新知识 |
| build-patterns.md | 编译错误模式、修复方案 | /build 后 |
| debug-insights.md | 崩溃原因、日志模式 | /run-log 后 |
| code-conventions.md | 代码规范、反模式 | /review 后 |
| app-knowledge.md | 各 app 特定知识 | 各技能使用时 |

#### 自主学习触发条件
1. 编译失败并修复后
2. 日志分析发现新模式
3. 代码审查发现反模式
4. 用户纠正智能体
5. 用户显式 /learn

#### 去重策略
- 写入前读取已有内容
- 更新而非追加重复信息
- MEMORY.md 控制在 200 行以内

### 4.4 权限配置

扩展 settings.json，新增技能所需权限：
- 编译：`./build.sh` 相关命令
- ADB：`adb devices/shell/push/logcat` 系列
- 格式检查：`clang-format`

## 5. 设备连接

- **主要方式**：ADB (USB)
- **烧录**：adb push 到 /RAW/NAND/ 分区
- **日志**：adb shell + 内置 log 命令
- **调试**：adb shell 交互式命令

## 6. 支持的应用

全部 apps/ 下的应用：
- arcs-evb（EVB 评估板）
- aopu-yuba（浴霸产品）
- arcs-mini（精简版）
- audio-play-rec（音频录放）
- helloworld（示例）
- remote-ap（AP 核心）
- dummy-robot（测试）

## 7. 成功标准

1. 用户可以通过 `/build <app>` 一键编译任意应用
2. 用户可以通过 `/flash <app>` 一键烧录
3. 用户可以通过 `/run-log` 获取并分析设备日志
4. 用户可以通过 `/review` 获得专业的嵌入式代码审查
5. 智能体能在使用过程中积累经验，每次会话加载历史知识
6. 所有技能都有完善的错误处理和用户引导
