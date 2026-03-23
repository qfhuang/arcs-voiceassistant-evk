# ARCS-EVB 语音交互应用

## 项目概述

ARCS-EVB 是基于 ARCS SDK 开发的语音交互应用，运行在 CP 核心上，支持语音唤醒、语音识别、TTS 播放等功能。项目支持**单麦**和**双麦**两种麦克风配置模式。

## 目录结构

```
apps/arcs-evb/
├── main.c              # 应用程序入口
├── prj.conf            # 项目配置文件（Kconfig）
├── CMakeLists.txt      # CMake 构建脚本
├── services/           # 业务服务模块
├── mcp-tools/          # MCP 工具模块
├── misc/               # 杂项功能
├── tone/               # 提示音模块
├── tone_tool/          # 提示音打包工具
└── romfs/              # ROMFS 镜像配置
    ├── CMakeLists.txt  # ROMFS 构建配置
    └── image/          # ROMFS 源文件目录（目录结构固定，不可修改）
        ├── zh-CN/      # 【必需】中文语言资源目录
        │   ├── algo.bin    # 【必需】算法模型文件
        │   ├── wrap.json   # 【必需】算法参数配置
        │   ├── tone.bin    # 【必需】本地提示音文件
        │   └── config.ini  # 【可选】唤醒词配置
        └── en-GB/      # 【可选】英文语言资源目录
            ├── algo.bin    # 【必需】算法模型文件
            ├── wrap.json   # 【必需】算法参数配置
            ├── tone.bin    # 【必需】本地提示音文件
            └── config.ini  # 【可选】唤醒词配置
```

---

## 快速开始

### 1. 编译应用

EVB 工程支持**单麦**和**双麦**两种模式，编译命令不同：

#### UI Boot + TF 卡双应用流程

如果当前 EVB 使用 `ui_boot` 作为 `boot.bin`，并希望把**单麦**和**双麦**两套固件同时放入 TF 卡，由 `ui_boot` 选择加载，可直接执行：

```bash
bash ./tools/build_evb_uiboot_multiapps.sh
```

执行前请确认主机已安装 `uv`。

`uvx multiapp-packager` 只负责**打包**，不会自动编译产物，但它会按照工程根目录的 [multiapp_config.json](/home/yjh/code/arcs/arcs_sw_ui/voiceassistant/multiapp_config.json) 一次性把**单麦**和**双麦**两套应用同时打包完成。

如果你已经有以下前置产物：

- `../ui_boot/build/boot.bin`
- `./build_single/arcs-evb.bin`
- `./build_dual/arcs-evb.bin`

那么可以直接执行下面两条命令完成资源准备和双应用打包：

```bash
cd /home/yjh/code/arcs/arcs_sw_ui/voiceassistant
python3 ./tools/prepare_uiboot_multiapps_assets.py \
  --ui-boot-bin ../ui_boot/build/boot.bin \
  --single-cp-bin ./build_single/arcs-evb.bin \
  --dual-cp-bin ./build_dual/arcs-evb.bin \
  --dual-algo-bin ./res/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin \
  --resource-root ./res \
  --assets-root ./out/uiboot_evb_sdcard/assets
uvx multiapp-packager -c multiapp_config.json -o out/uiboot_evb_sdcard/multiapps
```

如果你希望**从零开始**一键完成 `ui_boot` 编译、单麦编译、双麦编译和最终打包，使用：

```bash
cd /home/yjh/code/arcs/arcs_sw_ui/voiceassistant
bash ./tools/build_evb_uiboot_multiapps.sh
```

该脚本会完成 4 件事：

1. 编译 `ui_boot` 并生成新的 `ui_boot/build/boot.bin`
2. 编译 `apps/arcs-evb` 单麦产物到 `build_single/`
3. 编译 `apps/arcs-evb` 双麦产物到 `build_dual/`
4. 预处理 `out/uiboot_evb_sdcard/assets/` 下的稳定文件名，再通过工程根目录的 `multiapp_config.json` 调用 `uvx multiapp-packager` 输出 `out/uiboot_evb_sdcard/multiapps/`

生成后：

- 将 [voiceassistant/out/uiboot_evb_sdcard/multiapps](/home/yjh/code/arcs/arcs_sw_ui/voiceassistant/out/uiboot_evb_sdcard/multiapps) 复制到 TF 卡根目录
- 将 [ui_boot/build/boot.bin](/home/yjh/code/arcs/arcs_sw_ui/ui_boot/build/boot.bin) 烧录到 `0x0`
- `ui_boot` 会显示两个应用：
  - `ARCS EVB Single Mic`
  - `ARCS EVB Dual Mic`

> 该流程下，TF 卡包采用**资源分散加载**方式，单麦/双麦包都会包含 `ap.bin`、`tone.bin`、算法文件、`wrap.json` 和对应的 `cp.bin`。

#### 单麦模式（默认）

```bash
# 进入项目根目录
cd /path/to/arcs-evb

# 编译单麦模式（默认配置）
./build.sh -S ./apps/arcs-evb

# 清理并重新编译
./build.sh -S ./apps/arcs-evb -C

# 编译成功后，固件位于：
# build/arcs-evb.bin
```

#### 双麦模式

```bash
# 编译双麦模式（指定 arcs_evb.conf 配置文件）
./build.sh -S ./apps/arcs-evb -DCONFIG_FILES=arcs_evb.conf

# 清理并重新编译
./build.sh -S ./apps/arcs-evb -C -DCONFIG_FILES=arcs_evb.conf

# 编译成功后，固件位于：
# build/arcs-evb.bin
```


---

### 2. 烧录固件

项目支持两种资源打包方式，**二选一**即可：

- **方式一：资源分散方式** — 将资源文件分别烧录到各自的 FLASH 分区
- **方式二：ROMFS 打包方式（推荐）** — 将所有资源打包成一个 `romfs.bin` 镜像，简化烧录流程

> **注意：** 两种方式互斥，选择其中一种即可，不要混用。

**资源目录说明：**

| 麦克风模式 | 资源目录 | boot.bin |
|:---------|:-------|:---------|
| 单麦（默认） | `res/arcs-evb/` | `res/arcs-evb/boot.bin`（通用） |
| 双麦       | `res/arcs-evb_double_mic/` | `res/arcs-evb/boot.bin`（通用） |

> **说明：** `boot.bin` 单麦双麦通用，均使用 `res/arcs-evb/boot.bin`；其他资源文件（ap.bin、算法、提示音等）根据麦克风模式从对应目录获取。

#### 单麦烧录（默认）

以下两种烧录方式**二选一**。

##### 方式一：资源分散烧录

| 文件名           | 烧录地址   | 说明                                      |
|:---------------|:---------|:----------------------------------------|
| boot.bin       | 0x000000 | BOOT 固件（基于 0x30000000 的偏移地址）         |
| ap.bin         | 0x100000 | AP 核固件                                 |
| tone.bin       | 0x200000 | 本地提示音文件                               |
| algo/algo.bin  | 0x300000 | 算法资源文件                                |
| algo/wrap.json | 0x5D0000 | 算法配置文件                                |
| cp.bin         | 0x800000 | CP 核应用固件（本应用编译产物：arcs-evb.bin）       |

ADB 方式：

```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb/ap.bin /RAW/NAND/100000
adb push res/arcs-evb/tone.bin /RAW/NAND/200000
adb push res/arcs-evb/algo/algo.bin /RAW/NAND/300000
adb push res/arcs-evb/algo/wrap.json /RAW/NAND/5d0000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

cskburn 方式：

```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb/tone.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x300000 ./res/arcs-evb/algo/algo.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x5d0000 ./res/arcs-evb/algo/wrap.json
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```

##### 方式二：ROMFS 打包烧录（推荐）

| 文件名      | 烧录地址   | 说明                                |
|:----------|:---------|:----------------------------------|
| boot.bin  | 0x000000 | BOOT 固件（基于 0x30000000 的偏移地址）   |
| ap.bin    | 0x100000 | AP 核固件                           |
| romfs.bin | 0x200000 | ROMFS 镜像（包含 algo.bin、wrap.json、tone.bin、config.ini） |
| cp.bin    | 0x800000 | CP 核应用固件（本应用编译产物：arcs-evb.bin） |

ADB 方式：

```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb/ap.bin /RAW/NAND/100000
adb push res/arcs-evb/romfs.bin /RAW/NAND/200000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

cskburn 方式：

```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb/romfs.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```

#### 双麦烧录

以下两种烧录方式**二选一**。

##### 方式一：资源分散烧录

| 文件名            | 烧录地址   | 说明                                      |
|:----------------|:---------|:----------------------------------------|
| boot.bin        | 0x000000 | BOOT 固件（单麦双麦通用）                      |
| ap.bin          | 0x100000 | AP 核固件                                 |
| tone.bin        | 0x200000 | 本地提示音文件                               |
| algo/model.bin  | 0x300000 | 双麦算法资源文件                              |
| algo/wrap.json  | 0x5D0000 | 算法配置文件                                |
| cp.bin          | 0x800000 | CP 核应用固件（本应用编译产物：arcs-evb.bin）       |

ADB 方式：

```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb_double_mic/ap.bin /RAW/NAND/100000
adb push res/arcs-evb_double_mic/tone.bin /RAW/NAND/200000
adb push res/arcs-evb_double_mic/algo/model.bin /RAW/NAND/300000
adb push res/arcs-evb_double_mic/algo/wrap.json /RAW/NAND/5d0000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

cskburn 方式：

```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb_double_mic/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb_double_mic/tone.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x300000 ./res/arcs-evb_double_mic/algo/model.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x5d0000 ./res/arcs-evb_double_mic/algo/wrap.json
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```

##### 方式二：ROMFS 打包烧录（推荐）

| 文件名      | 烧录地址   | 说明                                |
|:----------|:---------|:----------------------------------|
| boot.bin  | 0x000000 | BOOT 固件（单麦双麦通用）               |
| ap.bin    | 0x100000 | AP 核固件                           |
| romfs.bin | 0x200000 | ROMFS 镜像（包含 model.bin、wrap.json、tone.bin、config.ini） |
| cp.bin    | 0x800000 | CP 核应用固件（本应用编译产物：arcs-evb.bin） |

ADB 方式：

```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb_double_mic/ap.bin /RAW/NAND/100000
adb push res/arcs-evb_double_mic/romfs.bin /RAW/NAND/200000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

cskburn 方式：

```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb_double_mic/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb_double_mic/romfs.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```

---

## ROMFS 打包方式详解

### 什么是 ROMFS？

ROMFS（Read-Only Memory File System）是一种只读文件系统，用于将多个资源文件打包成一个镜像文件。相比资源分散方式，ROMFS 具有以下优势：

- **简化烧录**：只需烧录一个 `romfs.bin` 文件，而非多个资源文件
- **统一管理**：所有资源文件集中管理，便于版本控制
- **节省分区**：减少 FLASH 分区数量，降低分区管理复杂度

### ROMFS 镜像生成流程

编译时，CMake 会自动调用 `genromfs` 工具，将 `apps/arcs-evb/romfs/image/` 目录下的所有文件打包成 `romfs.image`。

#### 自动生成配置

项目在编译时会自动生成 ROMFS 镜像，配置位于 [apps/arcs-evb/romfs/CMakeLists.txt](romfs/CMakeLists.txt)：

```cmake
# ROMFS 源文件目录
set(ROMFS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/image")

# ROMFS 输出目录
set(ROMFS_OUTPUT_DIR "${CMAKE_BINARY_DIR}")
set(ROMFS_IMAGE_FILE "${ROMFS_OUTPUT_DIR}/romfs.image")

# 检查 genromfs 工具是否可用
find_program(GENROMFS_EXECUTABLE genromfs)

# 添加自定义目标：生成 romfs 镜像
add_custom_target(generate_romfs_image ALL
    COMMAND ${GENROMFS_EXECUTABLE} -f ${ROMFS_IMAGE_FILE} -d ${ROMFS_SOURCE_DIR} -V arcs-evb
    BYPRODUCTS ${ROMFS_IMAGE_FILE}
    COMMENT "Generating ROMFS image: ${ROMFS_IMAGE_FILE}"
)
```

编译完成后，ROMFS 镜像文件将生成到 `build/romfs.image`。

#### 手动生成 ROMFS 镜像

如果需要手动生成 ROMFS 镜像，可以使用以下命令：

```bash
# 安装 genromfs 工具（Ubuntu/Debian）
sudo apt-get install genromfs

# 生成 ROMFS 镜像
genromfs -f romfs.image -d apps/arcs-evb/romfs/image -V arcs-evb

# 查看镜像信息
file romfs.image
# 输出：romfs.image: romfs filesystem, version 1 2956368 bytes, named arcs-evb.
```

**genromfs 参数说明：**

- `-f romfs.image`：指定输出的镜像文件名
- `-d apps/arcs-evb/romfs/image`：指定源文件目录
- `-V arcs-evb`：指定卷标名称（volume label）

### ROMFS 目录结构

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

提示音默认播放地址现在通过 Kconfig 配置，不再在代码中写死：

- 配置定义在 [apps/arcs-evb/tone/Kconfig](/home/yjh/code/arcs/arcs_sw_ui/voiceassistant/apps/arcs-evb/tone/Kconfig)
- 默认值配置在 [apps/arcs-evb/prj.conf](/home/yjh/code/arcs/arcs_sw_ui/voiceassistant/apps/arcs-evb/prj.conf) 的 `CONFIG_APP_TONE_FLASH_ADDR`
- 代码读取位置在 [apps/arcs-evb/tone/app_tone.c](/home/yjh/code/arcs/arcs_sw_ui/voiceassistant/apps/arcs-evb/tone/app_tone.c)

当前默认值为：

```conf
CONFIG_APP_TONE_FLASH_ADDR=0x30200000
```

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

1. 修改源文件目录 `apps/arcs-evb/romfs/image/` 下的文件
2. 重新编译项目，CMake 会自动重新生成 `romfs.image`
3. 烧录新的 `romfs.bin` 到设备

**示例：修改唤醒词**

```bash
# 编辑唤醒词配置
vim apps/arcs-evb/romfs/image/zh-CN/config.ini

# 修改 keyword 行，例如：
keyword=xiao du xiao du

# 重新编译
./build.sh -S ./apps/arcs-evb -C

# 烧录新的 ROMFS 镜像
adb push build/romfs.image /RAW/NAND/100000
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

#### 方法二：使用 menuconfig 图形界面

```bash
# 运行 menuconfig
./build.sh -S ./apps/arcs-evb -t menuconfig

# 在菜单中找到 "Application UI" 选项，按空格键启用/禁用
# 保存并退出
```

### UI 模块编译逻辑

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

**错误信息：**
```
genromfs not found in PATH, romfs.image will not be generated automatically
```

**解决方法：**

```bash
# Ubuntu/Debian
sudo apt-get install genromfs

# macOS
brew install genromfs
```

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

---
详细开发文档见[开发文档](./docs/README.md)
## 参考资料

- [资源分区详情](../../res/arcs-evb/res-info.md)
- [ARCS SDK 文档](../../arcs-sdk/README.md)
- [LVGL 官方文档](https://docs.lvgl.io/)
- [genromfs 手册](http://romfs.sourceforge.net/)
