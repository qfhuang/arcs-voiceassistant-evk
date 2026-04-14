# ARCS 开发智能体 Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 构建一个基于 Claude Code 技能包的 ARCS 语音助手开发智能体，支持编译、烧录、日志分析、代码审查和自主学习。

**Architecture:** 通过 CLAUDE.md 提供项目知识库（每次会话自动加载），Skills 封装核心工作流（/build, /flash, /run-log, /review, /learn），Memory 系统实现跨会话持久化学习。

**Tech Stack:** Claude Code Skills (Markdown), CLAUDE.md, Memory System, Bash (build.sh, adb, clang-format)

---

### Task 1: 创建 CLAUDE.md 项目知识库

**Files:**
- Create: `CLAUDE.md`

**Step 1: 创建 CLAUDE.md**

```markdown
# ARCS 语音助手 - 项目开发指南

## 项目概述
基于 ARCS SDK 的嵌入式语音交互方案，RISC-V 架构（Nuclei），支持单核(EVB)和双核(YUBA CP+AP)模式。
集成语音唤醒、语音识别、云端交互(LSChat)、本地播放、MCP工具调用等功能。

## 构建系统
- **编译命令**: `./build.sh -S ./apps/<app-name> [-C] [-r] [-v]`
- **清理编译**: `./build.sh -S ./apps/<app-name> -C`
- **Release模式**: `./build.sh -S ./apps/<app-name> -r`
- **menuconfig**: `./build.sh -S ./apps/<app-name> -t menuconfig`
- **工具链**: `$NUCLEI_TOOLCHAIN_PATH` (RISC-V GCC) + `$LISTENAI_TOOLS_PATH` (CMake/Ninja)
- **自动发现**: build.sh 会在父目录查找 `listenai-dev-tools/` 自动配置工具链
- **输出文件**: `build/<app-name>.bin`

## 应用列表 (apps/)
| App | 说明 | 核心 | 特殊配置 |
|-----|------|------|---------|
| arcs-evb | EVB评估板主应用 | CP单核 | ROMFS, 双麦/单麦变体 |
| aopu-yuba | 浴霸产品 | CP+AP双核 | IPC通信, 自定义board |
| arcs-mini | 精简版(带UI) | CP单核 | LVGL显示 |
| audio-play-rec | 音频录放测试 | CP单核 | 流式MD5校验 |
| remote-ap | AP核心应用 | AP核 | 配合双核系统 |
| helloworld | 入门示例 | AP核 | 最小配置 |
| dummy-robot | 测试桩 | - | 占位 |

## 烧录 (ADB方式)
```bash
# 1. 进入恢复模式
adb shell recovery
# 2. 推送固件 (地址参考各app的res-info.md)
adb push res/<app>/ap.bin /RAW/NAND/40000        # AP固件
adb push res/<app>/tone.bin /RAW/NAND/100000      # 音频资源 (或romfs.bin)
adb push res/<app>/algo/algo.bin /RAW/NAND/200000 # 算法模型
adb push res/<app>/algo/wrap.json /RAW/NAND/4d0000 # 算法配置
adb push build/<app>.bin /RAW/NAND/800000         # CP固件
# 3. 重启
adb shell reboot hard
```

**FLASH分区表** (基地址 0x30000000):
| 分区 | 偏移 | 大小 | 内容 |
|------|------|------|------|
| boot | 0x000000 | 256KB | 启动程序 |
| ap | 0x040000 | ~768KB | AP核心固件 |
| resource | 0x100000 | ~1MB-7MB | tone/romfs/算法 |
| algo | 0x200000 | ~2.8MB | 唤醒算法模型 |
| wrap | 0x4d0000 | ~3MB | 算法配置 |
| cp | 0x800000 | ~8MB | CP核心固件(主应用) |

## 源码架构 (src/)
- **framework/** — 消息总线 (ebus pub/sub), voice_msg_* API, 16个消息域
- **category/** — 品类实现: comm(通用), evb(评估板), yuba(浴霸), 含MCP工具
- **middleware/** — 26个子系统: audio, player, flash, button, led, battery, ble, usb, kv, romfs, display...
- **server/lschat_server/** — 云端集成: LSChat SDK, MCP工具, 唤醒引擎
- **shell/cmd/** — 13个调试命令模块: app, ble, fs, heap, id, kv, listen, log, mic, player, sys, wifi
- **system/** — 平台抽象(platform.c), 远程日志(remote_logger)
- **utils/** — 事件(evs_event), 偏好(evs_pref), UUID, Base64, 环形��冲区

## 编码规范
- **语言**: C (嵌入式), 使用 .clang-format (LLVM基础, 4空格缩进, 120字符行宽)
- **强制大括号**: InsertBraces: true
- **配置系统**: Kconfig + prj.conf, 层级: arcs-sdk → src → apps
- **通信机制**: ebus 消息总线 (voice_msg_subscribe/publish)
- **命名**: 小写下划线 (snake_case), 模块前缀 (如 app_, voice_, listen_)
- **内存管理**: FreeRTOS sysheap, 注意 PSRAM vs SRAM 区分

## 模块 (modules/)
- **ebus** — 轻量级事件总线 (组件间pub/sub)
- **lschat** — LSChat SDK (大模型平台集成)
- **lisaui** — LISA UI库 (LVGL封装)

## 开发技能命令
- `/build` — 编译指定应用
- `/flash` — ADB烧录固件
- `/run-log` — 获取设备日志并分析
- `/review` — 代码审查
- `/learn` — 主动学习/记忆管理

## 调试方式
- **ADB Shell**: `adb shell` 进入设备命令行
- **Shell命令**: version, wifi connect/scan, player play/stop, heap info, log level...
- **J-Link**: GDB调试AP核心 (JTAG, 端口2331)
- **串口**: 921600 波特率

## 记忆系统
智能体拥有持久化记忆，存储在 memory/ 目录下：
- `MEMORY.md` — 核心索引（自动加载）
- `build-patterns.md` — 编译经验
- `debug-insights.md` — 调试经验
- `code-conventions.md` — 代码规范总结
- `app-knowledge.md` — 各App特定知识
每次工作后请主动更新相关记忆文件，使用 /learn 命令管理。
```

**Step 2: 验证 CLAUDE.md 行数在 200 行以内**

Run: `wc -l CLAUDE.md`
Expected: 行数 < 200

**Step 3: Commit**

```bash
git add CLAUDE.md
git commit -m "feat: 添加 CLAUDE.md 项目知识库"
```

---

### Task 2: 创建 /build 编译技能

**Files:**
- Create: `.claude/skills/build.md`

**Step 1: 创建 skills 目录和 build.md**

```markdown
---
name: build
description: 编译 ARCS 语音助手工程。使用 /build 或当用户提到"编译"、"构建"、"build"时自动触发。
---

# ARCS 工程编译

## 使用方式
`/build [app名称] [选项]`

示例:
- `/build arcs-evb` — 编译 arcs-evb 应用
- `/build aopu-yuba -C` — 清理后编译 aopu-yuba
- `/build` — 自动检测当前上下文确定目标 app

## 执行流程

### 1. 确定目标 App
- 如果用户指定了 app 名称，使用该名称
- 如果未指定，检查最近编辑的文件所属 app（从路径推断）
- 如果无法推断，用 AskUserQuestion 列出所有可用 app 让用户选择
- 可用 app 列表通过 `ls apps/` 获取

### 2. 检查工具链
运行以下命令检查环境：
```bash
echo "NUCLEI_TOOLCHAIN_PATH=$NUCLEI_TOOLCHAIN_PATH"
echo "LISTENAI_TOOLS_PATH=$LISTENAI_TOOLS_PATH"
```
- 如果环境变量为空，build.sh 会自动在父目录查找 `listenai-dev-tools/`
- 如果仍然找不到，提示用户设置环境变量

### 3. 解析编译选项
从用户输入或参数中解析：
- `-C` 或 "清理"/"clean" → 添加 `-C` 参数
- `-r` 或 "release" → 添加 `-r` 参数
- `-v` 或 "详细"/"verbose" → 添加 `-v` 参数

### 4. 执行编译
```bash
cd /media/oem/Data1/project/arcs/voiceassistant && ./build.sh -S ./apps/<app名称> [选项]
```

### 5. 分析结果
- **成功**: 报告固件文件路径 `build/<app名称>.bin` 和文件大小
- **失败**:
  1. 提取错误信息（编译错误、链接错误、配置错误）
  2. 定位出错的源文件和行号
  3. 分析错误原因
  4. 如果是代码错误，尝试读取相关源文件并提出修复方案
  5. 如果是配置错误，检查 prj.conf 和 Kconfig

### 6. 学习记录
编译完成后（无论成败），检查是否有值得记录的新经验：
- 新的编译错误模式和解决方案
- 特定 app 的编译注意事项
- 工具链相关问题

如果有，读取 memory/build-patterns.md，追加新经验（避免重复）。
```

**Step 2: Commit**

```bash
git add .claude/skills/build.md
git commit -m "feat: 添加 /build 编译技能"
```

---

### Task 3: 创建 /flash 烧录技能

**Files:**
- Create: `.claude/skills/flash.md`

**Step 1: 创建 flash.md**

```markdown
---
name: flash
description: 通过 ADB 烧录 ARCS 固件到开发板。使用 /flash 或当用户提到"烧录"、"刷机"、"flash"时自动触发。
---

# ARCS 固件烧录

## 使用方式
`/flash [app名称] [选项]`

示例:
- `/flash arcs-evb` — 全量烧录 arcs-evb
- `/flash aopu-yuba --cp-only` — 仅烧录 CP 固件
- `/flash` — 自动检测

## 执行流程

### 1. 检测 ADB 设备
```bash
adb devices
```
- 如果没有设备连接，提示用户：
  1. 检查 USB 连接
  2. 运行 `adb kill-server && adb start-server`
  3. 重新连接设备
- 如果有多个设备，用 AskUserQuestion 让用户选择

### 2. 确定目标 App
- 同 /build 技能的 app 检测逻辑
- 确认固件文件是否存在：`build/<app名称>.bin`
- 如果固件不存在，提示用户先执行 `/build`

### 3. 读取分区表
读取对应 app 的资源分区信息：
- 优先读取 `res/<app名称>/res-info.md`
- 如果不存在，使用默认分区表：

| 分区 | 地址 | 文件 |
|------|------|------|
| ap | 0x40000 | `res/<app>/ap.bin` |
| resource | 0x100000 | `res/<app>/tone.bin` 或 `res/<app>/romfs.bin` |
| algo | 0x200000 | `res/<app>/algo/algo.bin` |
| wrap | 0x4d0000 | `res/<app>/algo/wrap.json` |
| cp | 0x800000 | `build/<app>.bin` |

### 4. 确定烧录范围
用 AskUserQuestion 询问用户（除非用户已指定）：
- **全量烧录**: 烧录所有分区
- **仅CP固件**: 只烧录 `build/<app>.bin` 到 0x800000（最常用，开发迭代）
- **仅资源**: 烧录 tone/romfs/algo 等资源文件
- **自定义**: 用户指定具体分区

### 5. 执行烧录
```bash
# 进入恢复模式
adb shell recovery

# 等待设备进入恢复模式（recovery模式设备会重新枚举）
sleep 3
adb wait-for-device

# 按分区烧录
adb push <file> /RAW/NAND/<address>

# 重启设备
adb shell reboot hard
```

**重要**: 每个 adb push 完成后检查返回码，任何失败立即停止并报告。

### 6. 验证烧录结果
```bash
# 等待设备启动
sleep 5
adb wait-for-device

# 检查设备是否正常启动
adb shell version
```

### 7. 学习记录
记录烧录过程中遇到的问题和解决方案到 memory/app-knowledge.md。
```

**Step 2: Commit**

```bash
git add .claude/skills/flash.md
git commit -m "feat: 添加 /flash 烧录技能"
```

---

### Task 4: 创建 /run-log 运行与日志分析技能

**Files:**
- Create: `.claude/skills/run-log.md`

**Step 1: 创建 run-log.md**

```markdown
---
name: run-log
description: 获取设备日志并智能分析。使用 /run-log 或当用户提到"日志"、"log"、"运行"、"查看输出"时触发。
---

# ARCS 设备日志获取与分析

## 使用方式
`/run-log [选项]`

示例:
- `/run-log` — 获取最近日志并分析
- `/run-log --live` — 实时日志监控（持续10秒）
- `/run-log --filter wifi` — 过滤 wifi 相关日志
- `/run-log --shell <cmd>` — 执行设备 shell 命令

## 执行流程

### 1. 检测 ADB 设备
```bash
adb devices
```
确保设备已连接且处于正常模式（非 recovery）。

### 2. 获取日志
根据用户需求选择获取方式：

**方式A: 获取最近日志缓冲区**
```bash
adb shell log dump
```

**方式B: 实时日志监控**
```bash
# 使用 timeout 限制时间，避免无限挂起
timeout 10 adb shell log stream
```

**方式C: 执行特定 Shell 命令获取信息**
```bash
adb shell version        # 版本信息
adb shell heap info      # 内存使用
adb shell wifi status    # WiFi状态
adb shell player status  # 播放器状态
```

### 3. 日志分析
读取 memory/debug-insights.md 中的已知模式，然后分析日志：

**自动检测的问题模式:**
- `[E]` 或 `error` — 错误日志，高优先级
- `assert` 或 `fault` 或 `panic` — 严重错误/崩溃
- `HardFault` 或 `MemManage` — 硬件异常
- `heap` + `fail` 或 `alloc` + `fail` — 内存分配失败
- `timeout` — 超时问题
- `wifi` + `disconnect` — 网络断连
- `wakeup` — 唤醒相关事件

**分析步骤:**
1. 按时间线排列关键事件
2. 识别错误模式并与已知模式匹配
3. 如果发现代码相关错误，使用 Grep 定位源代码中的相关位置
4. 关联上下文日志（错误前后5行）
5. 给出根因分析和修复建议

### 4. 可用的设备 Shell 命令参考
| 命令 | 用途 |
|------|------|
| `version` | 查看固件版本 |
| `heap info` | 内存使用情况 |
| `wifi connect <ssid> <pwd>` | 连接WiFi |
| `wifi scan` | 扫描WiFi |
| `wifi status` | WiFi状态 |
| `player play <url>` | 播放音频 |
| `player stop` | 停止播放 |
| `log level <module> <level>` | 设置日志级别 |
| `sys reset` | 系统重启 |
| `sys info` | 系统信息 |
| `ble scan` | BLE扫描 |
| `kv get <key>` | 读取KV存储 |
| `kv set <key> <value>` | 写入KV存储 |
| `fs ls <path>` | 列出文件 |

### 5. 学习记录
发现新的错误模式或调试技巧时，更新 memory/debug-insights.md：
- 错误模式描述
- 根因分析
- 解决方案
- 相关源文件
```

**Step 2: Commit**

```bash
git add .claude/skills/run-log.md
git commit -m "feat: 添加 /run-log 日志分析技能"
```

---

### Task 5: 创建 /review 代码审查技能

**Files:**
- Create: `.claude/skills/review.md`

**Step 1: 创建 review.md**

```markdown
---
name: review
description: 对 ARCS 工程代码进行专业审查。使用 /review 或当用户提到"审查"、"review"、"代码检查"时触发。
---

# ARCS 代码审查

## 使用方式
`/review [范围]`

示例:
- `/review` — 审查当前分支相对于 master 的所有改动
- `/review src/middleware/audio/` — 审查指定目录
- `/review --staged` — 审查暂存区的改动
- `/review --commit HEAD~3..HEAD` — 审查最近3次提交

## 执行流程

### 1. 确定审查范围
根据用户输入确定要审查的代码：

**默认: 分支 diff**
```bash
git diff master...HEAD --stat
git diff master...HEAD
```

**暂存区**
```bash
git diff --cached --stat
git diff --cached
```

**指定范围**
```bash
git diff <range> --stat
git diff <range>
```

**指定文件/目录**
直接读取指定路径的文件。

### 2. 加载审查知识
读取以下文件获取项目特定审查知识：
- `memory/code-conventions.md` — 已积累的项目编码规范
- `.clang-format` — 格式化规则
- 相关 `prj.conf` — 配置约束

### 3. 审查维度

#### 3.1 嵌入式安全性（最高优先级）
- **内存安全**: 缓冲区溢出、野指针、未初始化变量、栈溢出风险
- **资源泄漏**: 未释放的动态内存、未关闭的句柄、未释放的锁
- **整数溢出**: 特别关注 uint8_t/uint16_t 的运算
- **栈使用**: 局部变量过大（嵌入式栈空间有限）
- **中断安全**: ISR 中使用了不安全的操作

#### 3.2 并发安全（FreeRTOS）
- **竞态条件**: 共享数据未加保护
- **死锁风险**: 锁的获取顺序
- **ISR 约束**: 在中断中调用了阻塞 API
- **信号量/互斥锁**: 正确使用 xSemaphoreTake/Give

#### 3.3 ebus 消息系统
- **订阅泄漏**: subscribe 后是否有对应的 unsubscribe
- **消息域正确性**: PDK_MSG_ID 的 domain/event 编码是否正确
- **回调安全**: 回调函数中是否有阻塞操作
- **消息顺序**: 是否依赖了不保证的消息顺序

#### 3.4 编码规范
- **命名**: snake_case, 模块前缀一致性
- **格式**: 是否符合 .clang-format 规则
- **注释**: 关键逻辑是否有说明
- **宏定义**: CONFIG_* 使用是否正确
- **头文件**: include guard, 依赖是否合理

#### 3.5 配置一致性
- **Kconfig vs prj.conf**: 新增功能是否同步了配置
- **条件编译**: #ifdef CONFIG_* 是否与 Kconfig 声明匹配
- **CMakeLists.txt**: 新文件是否添加到构建系统

#### 3.6 性能考量
- **PSRAM vs SRAM**: 大数据结构是否放在了正确的内存区域
- **DMA**: 数据传输是否利用了 DMA
- **缓存**: DCACHE 相关操作是否正确

### 4. 输出格式

```markdown
## 代码审查报告

### 概要
- 审查范围: <描述>
- 变更文件数: N
- 新增行数: +X / 删除行数: -Y

### 发现的问题

#### [严重] <文件:行号> - 问题标题
<问题描述>
<建议修复方案>

#### [警告] <文件:行号> - 问题标题
<问题描述>
<建议修复方案>

#### [建议] <文件:行号> - 问题标题
<问题描述>
<建议修复方案>

### 审查通过的亮点
<好的实践>

### 总结
<总体评估>
```

### 5. 学习记录
将发现的新模式和反模式记录到 memory/code-conventions.md。
```

**Step 2: Commit**

```bash
git add .claude/skills/review.md
git commit -m "feat: 添加 /review 代码审查技能"
```

---

### Task 6: 创建 /learn 自主学习技能

**Files:**
- Create: `.claude/skills/learn.md`

**Step 1: 创建 learn.md**

```markdown
---
name: learn
description: 管理智能体记忆，主动学习新知识。使用 /learn 或当用户提到"记住"、"学习"、"记忆"时触发。
---

# ARCS 智能体自主学习

## 使用方式
`/learn [操作]`

示例:
- `/learn` — 分析当前会话并学习新知识
- `/learn 记住: aopu-yuba 编译时需要先编译 remote-ap` — 记录指定知识
- `/learn show` — 显示当前所有记忆
- `/learn forget <关键词>` — 删除相关记忆
- `/learn review` — 审查并清理过时记忆

## 记忆文件系统

所有记忆存储在 `~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/` 下：

| 文件 | 用途 | 内容类型 |
|------|------|---------|
| `MEMORY.md` | 核心索引 | 各记忆文件的摘要和链接 |
| `build-patterns.md` | 编译经验 | 错误模式、解决方案、各app注意事项 |
| `debug-insights.md` | 调试经验 | 日志模式、崩溃分析、调试技巧 |
| `code-conventions.md` | 代码规范 | 项目特有的编码约定、反模式 |
| `app-knowledge.md` | App知识 | 各app特定配置、已知问题、架构特点 |

## 执行流程

### 操作: 学习 (默认)

1. **扫描当前会话** — 回顾本次会话中的关键交互
2. **提取知识点** — 识别值得记忆的信息：
   - 编译错误的新解决方案
   - 调试过程中发现的新模式
   - 用户纠正的错误认知
   - 代码审查中发现的新规范
   - App 特定的新发现
3. **分类** — 将知识点归类到对应的记忆文件
4. **去重检查** — 读取目标文件，确认没有重复内容
5. **写入** — 使用 Edit 工具追加新知识（不覆盖已有内容）
6. **更新索引** — 如有必要，更新 MEMORY.md

### 操作: show
读取并展示所有记忆文件的内容。

### 操作: forget <关键词>
在所有记忆文件中搜索关键词，展示匹配内容，确认后删除。

### 操作: review
1. 读取所有记忆文件
2. 检查是否有过时、矛盾或重复的条目
3. 提出清理建议
4. 经用户确认后执行清理

### 操作: 记住 <内容>
直接将用户指定的内容写入对应的记忆文件。

## 记忆格式规范

每条记忆使用以下格式：

```markdown
### <简短标题>
- **场景**: <什么情况下出现>
- **解决方案**: <如何处理>
- **相关文件**: <涉及的文件路径>
- **日期**: <记录日期>
```

## 约束
- MEMORY.md 必须控制在 200 行以内（超出会被截断）
- 详细内容放在专题文件中，MEMORY.md 只保留索引
- 写入前必须先读取已有内容
- 更新优先于追加（如果已有相关条目，更新而非新增）
```

**Step 2: Commit**

```bash
git add .claude/skills/learn.md
git commit -m "feat: 添加 /learn 自主学习技能"
```

---

### Task 7: 初始化 Memory 记忆系统

**Files:**
- Create: `~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/MEMORY.md`
- Create: `~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/build-patterns.md`
- Create: `~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/debug-insights.md`
- Create: `~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/code-conventions.md`
- Create: `~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/app-knowledge.md`

**Step 1: 创建 MEMORY.md 核心索引**

```markdown
# ARCS 语音助手 - 智能体记忆

## 记忆索引

### 编译经验 → [build-patterns.md](build-patterns.md)
编译错误模式、解决方案、各app编译注意事项。

### 调试经验 → [debug-insights.md](debug-insights.md)
日志分析模式、常见崩溃原因、调试技巧。

### 代码规范 → [code-conventions.md](code-conventions.md)
项目特有的编码约定、审查中发现的反模式。

### App知识 → [app-knowledge.md](app-knowledge.md)
各应用特定配置、分区信息、已知问题。

---

## 项目关键信息

### 构建
- 编译命令: `./build.sh -S ./apps/<app> [-C] [-r] [-v]`
- 工具链自动发现: build.sh 在父目录查找 `listenai-dev-tools/`
- 输出: `build/<app>.bin`

### 烧录 (ADB)
- 流程: `adb shell recovery` → `adb push` → `adb shell reboot hard`
- CP固件地址: 0x800000
- 分区详情见各app的 `res/<app>/res-info.md`

### 源码结构
- 消息总线: ebus (voice_msg_subscribe/publish)
- 品类隔离: src/category/ (comm/evb/yuba)
- 中间件: src/middleware/ (26个子系统)
- 云端: src/server/lschat_server/ (LSChat + MCP)

### 技能命令
- `/build` — 编译
- `/flash` — 烧录
- `/run-log` — 日志分析
- `/review` — 代码审查
- `/learn` — 学习管理
```

**Step 2: 创建 build-patterns.md**

```markdown
# 编译经验

> 智能体在编译过程中积累的经验。由 /build 和 /learn 技能自动更新。

## 已知模式

### 工具链环境变量
- **场景**: 编译时报 "请添加 LISTENAI_TOOLS_PATH 环境变量"
- **解决方案**: build.sh 会自动在父目录查找 `listenai-dev-tools/`，确保该目录存在且包含 `gcc/` 和 `listenai-tools/` 子目录
- **相关文件**: `build.sh:58-79`

### 各 App 编译要求
- **arcs-evb**: 标准单核编译，支持 ROMFS
- **aopu-yuba**: 需要自定义 board (boards/aopu-yuba/)，双核系统
- **arcs-mini**: 需要 LVGL UI 支持
- **audio-play-rec**: 需要 ACOMP 音频组件
- **helloworld**: 最小配置，仅 AP 核心
```

**Step 3: 创建 debug-insights.md**

```markdown
# 调试经验

> 智能体在调试过程中积累的经验。由 /run-log 和 /learn 技能自动更新。

## 日志模式

### 错误级别标识
- `[E]` — 错误日志
- `[W]` — 警告日志
- `[I]` — 信息日志
- `[D]` — 调试日志

### 常见问题

### WiFi 连接
- **场景**: WiFi 连接失败
- **排查**: `adb shell wifi status` 查看状态，`adb shell wifi scan` 扫描可用网络
- **相关文件**: `src/shell/cmd/wifi.c`, `src/middleware/ble/ble_network_config.c`

### 内存不足
- **场景**: 日志中出现 "alloc fail" 或 "heap" 相关错误
- **排查**: `adb shell heap info` 查看内存使用，检查 prj.conf 中 HEAP_SIZE 配置
- **相关文件**: `src/shell/cmd/heap.c`
```

**Step 4: 创建 code-conventions.md**

```markdown
# 代码规范

> 项目特有的编码约定和审查经验。由 /review 和 /learn 技能自动更新。

## 格式规范
- 基于 LLVM 风格，4空格缩进，120字符行宽
- 强制大括号 (InsertBraces: true)
- 格式化工具: `.clang-format`

## 命名约定
- 函数/变量: snake_case
- 模块前缀: `app_`, `voice_`, `listen_`, `evs_`
- 配置宏: `CONFIG_` 前缀 (Kconfig)
- 消息域: `PDK_MSG_DOMAIN_*`
- 消息事件: `PDK_MSG_EVT_*`

## 通信模式
- 模块间通信使用 ebus 消息总线
- 订阅: `voice_msg_subscribe(domain, callback)`
- 发布: `voice_msg_publish(PDK_MSG_ID(domain, event), data)`
- 回调中避免阻塞操作

## 内存使用
- 大缓冲区放 PSRAM（通过 CONFIG 控制）
- 栈大小注意嵌入式限制
- 动态分配后必须释放
```

**Step 5: 创建 app-knowledge.md**

```markdown
# App 特定知识

> 各应用的特定配置、分区信息和已知问题。由各技能自动更新。

## arcs-evb (EVB 评估板)
- **核心**: CP 单核
- **分区表**: 见 `res/arcs-evb/res-info.md`
- **特点**: 支持 ROMFS, 双麦/单麦变体
- **烧录**: AP(0x40000) + ROMFS(0x100000) + CP(0x800000)

## aopu-yuba (浴霸产品)
- **核心**: CP + AP 双核
- **Board**: 自定义 `boards/aopu-yuba/`
- **分区表**: 见 `res/res_pack_a/res-info.md`
- **特点**: IPC 通信, UART 控制浴霸硬件
- **烧录**: AP(0x40000) + 资源(0x100000) + CP(0x800000)

## arcs-mini (精简版)
- **核心**: CP 单核
- **特点**: LVGL UI 显示

## audio-play-rec (音频录放)
- **核心**: CP 单核
- **特点**: 流式 MD5 校验, 音频回环测试

## remote-ap (AP核心)
- **核心**: AP 核
- **特点**: 配合双核系统的 AP 端应用
```

**Step 6: 验证所有 memory 文件已创建**

Run: `ls -la ~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/`
Expected: MEMORY.md, build-patterns.md, debug-insights.md, code-conventions.md, app-knowledge.md

(Memory 文件不纳入 git 管理，无需 commit)

---

### Task 8: 更新权限配置 settings.json

**Files:**
- Modify: `.claude/settings.json`

**Step 1: 更新 settings.json 添加技能所需权限**

在现有 `permissions.allow` 数组中追加以下权限：

```json
"Bash(./build.sh *)",
"Bash(adb *)",
"Bash(adb devices)",
"Bash(adb shell *)",
"Bash(adb push *)",
"Bash(adb wait-for-device)",
"Bash(adb kill-server*)",
"Bash(adb start-server)",
"Bash(adb logcat*)",
"Bash(clang-format *)",
"Bash(wc -l *)",
"Bash(ls apps/)"
```

**Step 2: Commit**

```bash
git add .claude/settings.json
git commit -m "feat: 扩展 settings.json 权限以支持开发智能体技能"
```

---

### Task 9: 端到端验证

**Step 1: 验证文件结构完整**

Run: `find CLAUDE.md .claude/skills/ -type f | sort`
Expected:
```
.claude/skills/build.md
.claude/skills/flash.md
.claude/skills/learn.md
.claude/skills/review.md
.claude/skills/run-log.md
CLAUDE.md
```

**Step 2: 验证 CLAUDE.md 行数**

Run: `wc -l CLAUDE.md`
Expected: < 200 行

**Step 3: 验证 Memory 文件**

Run: `ls ~/.claude/projects/-media-oem-Data1-project-arcs-voiceassistant/memory/`
Expected: 5 个 .md 文件

**Step 4: 验证 skills 格式正确**

Run: `head -3 .claude/skills/build.md`
Expected: 包含 `---` 和 `name: build`

**Step 5: 最终 Commit**

```bash
git add -A
git commit -m "feat: ARCS 开发智能体 - 完整技能包 (build/flash/run-log/review/learn + memory)"
```
