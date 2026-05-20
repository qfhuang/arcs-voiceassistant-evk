# ARCS-EVB 语音交互应用

ARCS-EVB 是基于 ARCS PDK/SDK 的 EVB 语音交互方案，主应用运行在 CP 核，远端 AP 固件负责音频/算法侧能力。工程集成语音唤醒、云端对话、TTS 播放、BLE 配网、WiFi/4G 网络选择、LVGL UI、摄像头、闹钟、音量/亮度控制、MCP 工具调用和 OTA 打包。

## 功能概览

| 功能 | 说明 |
|------|------|
| 语音交互 | 本地唤醒、云端 IAT/TTS、全双工对话 |
| 连接能力 | 默认 WiFi，可切换 EC801E 4G 模组；支持 BLE 配网 |
| 设备服务 | LED、按键、音量、亮度、摄像头、闹钟、恢复出厂 |
| UI | 基于 LVGL 8 和 lisaui，支持表情动画、设置、WiFi、闹钟等界面 |
| MCP 工具 | 支持亮度、音量、闹钟、LED、摄像头等工具调用 |
| 资源管理 | 默认单麦（zh-CN）与双麦使用独立 tone/algo 分区；多语种（CONFIG_APP_MULTI_LANGUAGE=y）单麦使用 ROMFS 打包 zh-CN/en-GB |
| 交付方式 | 支持 CP/AP 单独构建、单麦/双麦整包打包、Flash OTA 包生成 |

## 目录结构

```
apps/arcs-evb/
├── main.c                  # 应用入口，初始化服务并维护主循环
├── pdk_player.c            # 播放链路、TTS、提示音、闹钟播放
├── offline_cmd.c           # 离线命令
├── prj.conf                # 默认 Kconfig 配置，单麦/WiFi/UI 默认开启
├── dual_mic.conf           # 双麦 overlay 配置（-DCONFIG_BOARD_DUAL_MIC=y）
├── dual_mic_lite.conf      # 双麦 lite overlay 配置（-DCONFIG_BOARD_DUAL_MIC_LITE=y）
├── Kconfig.net             # WiFi/4G 网络模式选择
├── Kconfig.res             # 资源变体选择（APP_MULTI_LANGUAGE 等）
├── CMakeLists.txt          # 应用构建入口
├── partitions.cmake        # 根据分区表生成构建配置和打包配置
├── services/               # LED、按键、音量、亮度、摄像头、闹钟服务
├── mcp-tools/              # MCP 工具实现
├── misc/                   # 图像等辅助能力
├── tone/                   # 提示音运行时封装
├── tone_tool/              # 生成 tone.bin/tone.h 的工具
├── ui/                     # LVGL/lisaui 界面工程
├── romfs/                  # 多语种单麦（single-mic-romfs）的 ROMFS 资源和打包配置
├── res/
│   ├── single-mic/         # 单麦（分区式 zh-CN）交付资源、分区表、OTA 列表、烧录说明
│   ├── single-mic-romfs/   # 单麦（多语种 ROMFS）交付资源、分区表、OTA 列表、烧录说明
│   ├── dual-mic/           # 双麦标准版交付资源、分区表、OTA 列表、烧录说明
│   └── dual-mic-lite/      # 双麦 lite 低算力算法交付资源、分区表、OTA 列表、烧录说明
└── docs/                   # 架构、消息、构建、资源、BLE、内存布局等文档
```

## 快速构建

#### 清理并重新编译

```bash
./build.sh -S ./apps/arcs-evb  -C
```
- `build/arcs-evb-all.bin`：当前变体的整包镜像
- 默认变体为 `single-mic`（仅 zh-CN，分区表式）。打包资源目录为 `apps/arcs-evb/res/single-mic/`；启用 `COPY_BINARY` 时会同步刷新其中的 `ap.bin` 和 `cp.bin`

### 编译单麦多语种 CP 固件（zh-CN + en-GB，ROMFS）

两种启用方式任选其一：

```bash
# 方式 1：构建时传入
./build.sh -S ./apps/arcs-evb -DCONFIG_APP_MULTI_LANGUAGE=y -C

# 方式 2：在 apps/arcs-evb/prj.conf 中加入下面一行，然后正常构建
# CONFIG_APP_MULTI_LANGUAGE=y
```

- 打包资源目录切换为 `apps/arcs-evb/res/single-mic-romfs/`

### 编译双麦 CP 固件
```bash
# 清理后重新构建
./build.sh -S ./apps/arcs-evb -DCONFIG_BOARD_DUAL_MIC=y  -C

```

- 打包资源目录切换为 `apps/arcs-evb/res/dual-mic/`
- AP 侧使用双麦标准版算法库，CP 侧资源地址/长度来自 `res/dual-mic/partitions.yaml`

### 编译双麦 lite CP 固件

双麦 lite 使用低算力版 AP 算法库和独立资源目录，不覆盖标准双麦资源：

```bash
# 清理后重新构建 CP 固件（使用 dual_mic_lite.conf）
./build.sh -S ./apps/arcs-evb -DCONFIG_BOARD_DUAL_MIC_LITE=y -C
```

- 打包资源目录切换为 `apps/arcs-evb/res/dual-mic-lite/`
- CP 侧启用 `dual_mic_lite.conf`，资源地址/长度来自 `res/dual-mic-lite/partitions.yaml`
- PSRAM 按 AP 3MB + CP 5MB 切分，AP lite 资源池预留 `0x260000`
- AP 侧如通过 `BUILD_REMOTE=y` 一起构建，会追加 `CONFIG_ACOMP_WAKEUP_DUAL_MIC_LITE=y` 并使用 lite 算法库
- 需要同步 AP/CP 到交付资源目录时，可追加 `-DCOPY_BINARY=y`；需要生成整包镜像时，可追加 `-DPACK_IMAGES=y`
- `-DCOPY_BINARY=y` 会把最新编译的 AP / CP 固件同步到对应 `res/` 目录

示例：

```bash
# 构建 CP + remote AP lite，并同步 ap.bin/cp.bin 到 res/dual-mic-lite/
./build.sh -S ./apps/arcs-evb -B build/arcs-evb-lite -C \
  -DCONFIG_BOARD_DUAL_MIC_LITE=y \
  -DBUILD_REMOTE=y \
  -DCOPY_BINARY=y

# 基于 res/dual-mic-lite/partitions.yaml 生成整包镜像
./build.sh -S ./apps/arcs-evb -B build/arcs-evb-lite -C \
  -DCONFIG_BOARD_DUAL_MIC_LITE=y \
  -DBUILD_REMOTE=y \
  -DCOPY_BINARY=y \
  -DPACK_IMAGES=y
```


##### 烧录命令（cskburn 工具）

整包镜像和分区布局以当前版型的分区表为准，具体烧录操作见对应版型目录下的 `README.md`。首次使用新硬件时需要根据分区表完成全量烧录后，才可以运行业务固件。

所有烧录地址都必须从分区表读取，不要在本文或烧录脚本中维护固定地址值：

| 版型 | 分区表 | 烧录说明 | 说明 |
|------|--------|----------|------|
| 单麦（默认，zh-CN） | `apps/arcs-evb/res/single-mic/partitions.yaml` | `apps/arcs-evb/res/single-mic/README.md` | 独立 tone/algo 资源，仅中文 |
| 单麦（多语种 ROMFS） | `apps/arcs-evb/res/single-mic-romfs/partitions.yaml` | `apps/arcs-evb/res/single-mic-romfs/README.md` | zh-CN/en-GB 打包到 romfs.bin |
| 双麦标准版 | `apps/arcs-evb/res/dual-mic/partitions.yaml` | `apps/arcs-evb/res/dual-mic/README.md` | 标准版双麦算法资源布局 |
| 双麦 lite | `apps/arcs-evb/res/dual-mic-lite/partitions.yaml` | `apps/arcs-evb/res/dual-mic-lite/README.md` | 低算力双麦算法资源布局 |

支持 ADB 烧录和 cskburn 串口烧录两种方式，推荐设备正常运行时优先使用 ADB。当系统崩溃无法进入 ADB/recovery 时，再通过 cskburn 串口烧录恢复。如果使用支持整包烧录的工具，可优先使用 `PACK_IMAGES` 生成的 `build/arcs-evb-all.bin`，整包镜像布局同样以当前版型的 `partitions.yaml` 为准。

### ROMFS 目录结构

> 仅 **`single-mic-romfs` 变体**（构建时 `-DCONFIG_APP_MULTI_LANGUAGE=y`）使用 ROMFS。
> 默认 `single-mic` 与 `dual-mic` 变体将 algo/wrap/tone 作为独立分区直接由分区表
> 指定地址，本节内容对那两个变体不适用。

**重要说明：** 在不修改源码的情况下，ROMFS 镜像的目录结构**必须**严格遵循以下格式：

```
romfs/image/
├── zh-CN/              # 【必需】中文语言资源目录
│   ├── algo.bin        # 【必需】算法模型文件（唤醒/识别模型）
│   ├── wrap.json       # 【必需】算法参数配置（麦克风数量、噪声抑制等）
│   ├── tone.bin        # 【必需】本地提示音文件（WAV/MP3 格式）
│   └── config.ini      # 【可选】唤醒词配置（关键词、提示语）
└── en-GB/              # 【可选】英文语言资源目录
    ├── algo.bin        # 【必需】算法模型文件
    ├── wrap.json       # 【必需】算法参数配置
    ├── tone.bin        # 【必需】本地提示音文件
    └── config.ini      # 【可选】唤醒词配置
```

**目录和文件要求：**

| 路径 | 是否必需 | 说明 |
|:-----|:--------|:-----|
| `zh-CN/` | ✅ 必需 | 中文语言资源目录，应用默认使用此目录 |
| `zh-CN/algo.bin` | ✅ 必需 | 算法模型文件，包含唤醒词识别模型 |
| `zh-CN/wrap.json` | ✅ 必需 | 算法参数配置文件 |
| `zh-CN/tone.bin` | ✅ 必需 | 本地提示音文件 |
| `zh-CN/config.ini` | ❌ 可选 | 唤醒词配置文件，如果不存在则使用默认配置 |
| `en-GB/` | ❌ 可选 | 英文语言资源目录，用于多语言支持 |
| `en-GB/algo.bin` | ⚠️ 有 en-GB 目录时必需 | 英文算法模型文件 |
| `en-GB/wrap.json` | ⚠️ 有 en-GB 目录时必需 | 英文算法参数配置 |
| `en-GB/tone.bin` | ⚠️ 有 en-GB 目录时必需 | 英文提示音文件 |
| `en-GB/config.ini` | ❌ 可选 | 英文唤醒词配置 |

**注意事项：**

1. **目录名称大小写敏感**：必须严格使用 `zh-CN` 和 `en-GB`，不能使用其他名称
2. **最小配置**：仅需 `zh-CN/` 目录及其下的 `algo.bin`、`wrap.json`、`tone.bin` 三个文件
3. **多语言支持**：如需支持英文，添加 `en-GB/` 目录及对应文件
4. **config.ini 可选**：如果没有特殊的唤醒词需求，可以省略 `config.ini` 文件
5. **文件名称固定**：所有文件名称不可更改，应用会按固定路径读取资源

### ROMFS 文件格式说明

#### 1. algo.bin - 算法模型文件

二进制格式的算法模型文件，包含唤醒词识别模型、语音识别模型等。

#### 2. wrap.json - 算法参数配置

JSON 格式的算法参数配置文件，包含音频前端处理、语音识别引擎等配置参数。

#### 3. tone.bin - 本地提示音文件

二进制格式的音频文件，用于播放本地提示音（如"我在"、"好的"等）。

#### 4. config.ini - 唤醒词配置（可选）

INI 格式的唤醒词配置文件，用于自定义唤醒关键词和提示语。

**默认唤醒词：**

如果 `config.ini` 文件不存在，系统将使用以下默认唤醒词：
- `xiao ao tong xue`（小奥同学）
- `ni hao xiao ao`（你好小奥）
- `xiao ling xiao ling`（小聆小聆）

**配置示例：**

```ini
[wakeup]
keyword=xiao ao tong xue    # 唤醒词 1（拼音）
keyword=ni hao xiao ao      # 唤醒词 2（拼音）
keyword=xiao ling xiao ling # 唤醒词 3（拼音）
prompt=请通过"小聆小聆"唤醒我   # 提示语（播报文本）
```

**字段说明：**

- `keyword`：唤醒关键词，使用拼音表示，可配置多个（**最多 10 个**）
- `prompt`：语音提示文本，用于播报唤醒提示

**重要提示：**

- 如果修改了算法模型（`algo.bin`）中的唤醒词，**必须**在 `config.ini` 文件中添加对应的唤醒词配置
- 唤醒词格式为拼音，单词之间用空格分隔
- 最多支持配置 **10 个**唤醒词

### 如何修改 ROMFS 内容？

> 适用于 `single-mic-romfs` 变体。默认 `single-mic` 变体改 algo/wrap/tone 时直接替换
> `apps/arcs-evb/res/single-mic/algo/{model.bin,wrap.json}` 或 `tone.bin` 即可，
> 不经过 ROMFS。

1. 修改源文件目录 `apps/arcs-evb/romfs/image/` 下的文件
2. 重新编译项目（必须带 `-DCONFIG_APP_MULTI_LANGUAGE=y`），CMake 会自动重新生成 `romfs.bin`
3. 烧录新的 `romfs.bin` 到设备 — 烧录地址必须来自
   `res/single-mic-romfs/partitions.yaml` 中 `romfs` 分区的 `offset`，不要硬编码

**示例：修改唤醒词**

```bash
# 编辑唤醒词配置
vim apps/arcs-evb/romfs/image/zh-CN/config.ini

# 修改 keyword 行，例如：
keyword=xiao du xiao du

# 重新编译（启用多语种 ROMFS 变体）
./build.sh -S ./apps/arcs-evb -DCONFIG_APP_MULTI_LANGUAGE=y -C

# 烧录新的 ROMFS 镜像（地址以 res/single-mic-romfs/partitions.yaml 为准）
adb shell recovery
adb push build/romfs.bin /RAW/NAND/<romfs.offset>
adb shell reboot hard
```

---

## UI 模块条件编译

项目支持可选的 UI 模块（基于 LVGL），通过 Kconfig 配置项 `CONFIG_APPLICATION_UI` 控制是否编译 UI 相关代码。

**模块依赖关系：**

- UI 模块**单向依赖**应用层代码，应用层代码不依赖 UI 模块
- 在无 UI 业务需求的情况下，可以关闭 `CONFIG_APPLICATION_UI` 宏来减少固件体积和内存占用
- 禁用 UI 模块不会影响语音唤醒、语音识别等核心功能

### 启用/禁用 UI 模块

**建议：** 如果项目不需要显示界面（如纯语音交互设备、无屏设备），建议禁用 UI 模块以节省Flash 空间和减少内存占用。

#### 方法一：修改 prj.conf 配置文件

编辑 [apps/arcs-evb/prj.conf](prj.conf) 文件：

```bash
# 启用 UI 模块（第 419 行）
CONFIG_APPLICATION_UI=y

# 禁用 UI 模块（注释掉该行即可）
# CONFIG_APPLICATION_UI=y
```

## 常用配置

| 配置项 | 默认 | 说明 |
|--------|------|------|
| `CONFIG_BOARD_SINGLE_MIC` | `y` | 默认单麦版型 |
| `CONFIG_BOARD_DUAL_MIC` | `n` | 通过 `-DCONFIG_BOARD_DUAL_MIC=y` 切换双麦 |
| `CONFIG_BOARD_DUAL_MIC_LITE` | `n` | 通过 `-DCONFIG_BOARD_DUAL_MIC_LITE=y` 切换双麦 lite |
| `CONFIG_APP_NET_TYPE_WIFI` | `y` | 默认 WiFi 网络，USB 为 Device 模式 |
| `CONFIG_APP_NET_TYPE_4G` | `n` | 通过 `net_4g.conf` 启用 EC801E 4G 模组，USB 切到 Host + CDC ECM 网卡模式 |
| `CONFIG_APPLICATION_UI` | `y` | 编译 `ui/` 下的 LVGL 界面 |
| `CONFIG_LS_CHAT` | `y` | 云端语音交互 |
| `CONFIG_LS_CHAT_MCP_V2` | `y` | MCP V2 工具调用 |
| `CONFIG_CLOUD_FULL_DUPLEX_ENABLE` | `y` | 全双工对话 |
| `CONFIG_APP_OTA` | `y` | Flash OTA 支持 |

切换 4G 网络时，通过 CMake 追加 `net_4g.conf` 覆盖配置：

```bash
./build.sh -S ./apps/arcs-evb -DCONFIG_APP_NET_TYPE_4G=y
```

关闭 UI 可减少固件体积和运行时内存占用：

UI 模块的编译控制位于 [apps/arcs-evb/CMakeLists.txt:82](CMakeLists.txt#L82)：

```cmake
# 条件编译 UI 模块
if (DEFINED CONFIG_APPLICATION_UI)
    add_subdirectory(${PROJECT_TOP_DIR}/apps-ui ${CMAKE_BINARY_DIR}/apps-ui)
endif()
```

**编译流程：**

1. CMake 读取 `prj.conf` 中的 `CONFIG_APPLICATION_UI` 配置
2. 如果 `CONFIG_APPLICATION_UI=y`，则编译 `apps-ui` 目录
3. `apps-ui` 目录包含 LVGL UI 库及应用界面代码

### UI 模块主函数调用

在应用程序入口 [main.c:65](main.c#L65) 中，使用条件编译控制 UI 初始化：

```c
#if CONFIG_APPLICATION_UI
    // 初始化 UI 模块
    lisa_ui_init();
#endif
```

### UI 模块目录结构

```
apps-ui/
├── CMakeLists.txt          # UI 模块构建脚本
├── lisa_ui.c               # UI 主逻辑
├── lisa_ui_nav_scr.c       # 导航屏幕
├── portable/               # 平台适配层
│   └── lisa/               # LISA 平台适配
├── apps/                   # UI 应用界面
│   └── llm/                # LLM 交互界面
│       └── views/          # 视图组件
├── assets/                 # UI 资源
│   └── fonts/              # 字体文件
└── lv-i18n/                # 国际化支持
```

### UI 模块构建配置

UI 模块的 CMake 配置位于 [apps-ui/CMakeLists.txt](../../apps-ui/CMakeLists.txt)：

```cmake
# 定义 UI 库名称
set(LISA_UI_LIB_NAME lisa_ui_app)

# 创建静态库
add_library(${LISA_UI_LIB_NAME} STATIC)

# 添加源文件
target_sources(
    ${LISA_UI_LIB_NAME}
    PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/lisa_ui.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lisa_ui_nav_scr.c
)

# 添加子目录
add_subdirectory(portable)  # 平台适配
add_subdirectory(apps)      # UI 应用
add_subdirectory(assets)    # 资源文件
add_subdirectory(lv-i18n)   # 国际化
```

### 如何添加自定义 UI 界面？

1. 在 `apps-ui/apps/` 目录下创建新的界面目录
2. 编写 LVGL UI 代码（参考 `apps-ui/apps/llm/` 示例）
3. 在对应的 `CMakeLists.txt` 中添加源文件
4. 在 `lisa_ui_nav_scr.c` 中注册新界面

---

## 常见问题

### 1. 编译时找不到工具链

**错误信息：**
```
请添加 LISTENAI_TOOLS_PATH 环境变量或者修改脚本后, 注释脚本第 135 行
```

**解决方法：**

确保工具链已正确安装，并设置环境变量：

```bash
export LISTENAI_TOOLS_PATH=/path/to/listenai-dev-tools/listenai-tools
export NUCLEI_TOOLCHAIN_PATH=/path/to/listenai-dev-tools/gcc
```

或者让脚本自动查找（确保 `listenai-dev-tools` 在项目父目录中）。

### 2. genromfs 工具未安装

> 仅 `single-mic-romfs` 变体需要打 ROMFS。默认 `single-mic` 与 `dual-mic` 不使用 `genromfs`。

**错误信息：**
```
genromfs not found in PATH, romfs.bin will not be generated automatically
```

**解决方法：**

```bash
# Ubuntu/Debian
sudo apt-get install genromfs

# macOS
brew install genromfs
```

如果机器上没有 `genromfs`，构建系统会自动回退到 `python3 tools/romfs.py`（仍位于
`single-mic-romfs` 变体下；其它两个变体不会触发 ROMFS 生成）。

### 3. UI 模块编译失败

**解决方法：**

1. 检查 `CONFIG_APPLICATION_UI=y` 是否正确配置
2. 确保 LVGL 库已正确初始化
3. 查看编译日志，定位具体错误

### 4. 烧录后设备无法启动

**排查步骤：**

1. 检查烧录地址是否正确（参考分区表）
2. 确认固件文件是否完整（对比文件大小）
3. 使用串口查看启动日志（波特率：115200）
4. 尝试重新烧录 boot.bin 和 ap.bin

## 参考资料

- [资源分区详情](../../res/arcs-evb/res-info.md)
- [ARCS SDK 文档](../../arcs-sdk/README.md)
- [LVGL 官方文档](https://docs.lvgl.io/)
- [genromfs 手册](http://romfs.sourceforge.net/)

## OTA 升级

通用 OTA 流程见 [`docs/ota.md`](../../docs/ota.md)。ARCS-EVB 采用 Flash OTA，`res/boot.bin` 已更新为支持 OTA package 的 recovery boot。

本项目按构建变体选择对应分区/打包列表：

- 单麦（zh-CN，默认）分区表：`res/single-mic/partitions.yaml`
- 单麦（zh-CN）打包列表：`res/single-mic/ota_package.json`
- 单麦（多语种 ROMFS）分区表：`res/single-mic-romfs/partitions.yaml`
- 单麦（多语种 ROMFS）打包列表：`res/single-mic-romfs/ota_package.json`
- 双麦标准版分区表：`res/dual-mic/partitions.yaml`
- 双麦标准版打包列表：`res/dual-mic/ota_package.json`
- 双麦 lite 分区表：`res/dual-mic-lite/partitions.yaml`
- 双麦 lite 打包列表：`res/dual-mic-lite/ota_package.json`

`--package-list` 直接指定实际使用的 `ota_package.json` 文件，分区表路径由该文件中的 `partitions` 字段声明。

单麦默认生成升级包：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --output build/arcs-evb-single-mic-update.txz
```

双麦默认生成升级包：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --output build/arcs-evb-dual-mic-update.txz
```

双麦 lite 默认生成升级包：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --output build/arcs-evb-dual-mic-lite-update.txz
```

默认打包内容由 `ota_package.json` 的 `default` 字段控制；资源分区已列入 `images`，需要升级资源时用 `--only` 显式选择，或调整对应打包列表的 `default`。

## 调试与排查

| 问题 | 检查项 |
|------|--------|
| 找不到工具链 | 确认 `LISTENAI_TOOLS_PATH`、`NUCLEI_TOOLCHAIN_PATH` 或父目录 `listenai-dev-tools/` |
| 找不到 SDK | 确认 `ARCS_BASE` 或仓库内 `arcs-sdk/` 子模块 |
| `romfs.bin` 未生成 | 仅 `single-mic-romfs` 变体需要；安装 `genromfs`，或确认 `python3 tools/romfs.py` 可运行 |
| 设备无法启动 | 核对版型、分区地址、AP/CP 是否匹配，必要时重刷 boot/ap/cp/resource |
| 双麦标准版唤醒异常 | 核对 `CONFIG_BOARD_DUAL_MIC=y`、`dual_mic.conf`、`res/dual-mic/algo/` |
| 双麦 lite 唤醒异常 | 核对 `CONFIG_BOARD_DUAL_MIC_LITE=y`、`dual_mic_lite.conf`、`res/dual-mic-lite/algo/` |
| BLE 配网无广播 | 确认设备未联网，K3 单击后检查日志和 BLE 配置 |
| UI 编译失败 | 确认 `CONFIG_APPLICATION_UI=y`、LVGL/lisaui 配置和 UI 资源生成 |

常用调试入口：

```bash
# 设备日志
adb shell ""

# 进入 recovery
adb shell recovery

# 硬重启
adb shell reboot hard

```

串口日志默认使用工程配置中的 console UART；常见调试命令由 `src/shell/cmd/` 提供。
