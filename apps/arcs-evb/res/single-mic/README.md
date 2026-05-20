# ARCS-EVB 单麦（分区式 zh-CN）资源打包与烧录说明

> 本变体只包含中文（zh-CN）资源，算法、wrap、tone 由分区表直接定义位置，
> 不再打 ROMFS。如需 zh-CN + en-GB 多语种切换，请改用 `res/single-mic-romfs/`
> 并在构建时加 `-DCONFIG_APP_MULTI_LANGUAGE=y`。

## 分区布局

> 分区文件、烧录路径和起始地址的单一来源是 `apps/arcs-evb/res/single-mic/partitions.yaml`。
> 本文不维护具体地址值；烧录前请打开 `partitions.yaml` 核对对应分区的 `file`、`storage` 和 `offset`。

预置烧录分区：

| 分区 | 说明 |
|------|------|
| `boot` | 引导固件 |
| `ap` | AP 固件 |
| `tone` | 本地提示音（zh-CN） |
| `algo_model` | 单麦唤醒模型（zh-CN） |
| `algo_wrap` | 单麦算法包装配置（zh-CN） |
| `cp` | CP 应用固件 |

地址查询规则：

- Flash 分区：`storages.flash.burn_path` + 对应分区的 `offset`。
- 烧录文件：查看对应分区的 `file` 字段；没有 `file` 的分区通常不需要预置烧录。
- 开发阶段如需烧录最新 CP 构建产物，可将 `<cp.file>` 替换为 `build/arcs-evb.bin`。
- `easyflash` 由运行时初始化，`nvds` 为底层 NVDS/RF 校准数据，通常无需手动预置烧录。

> 整包镜像 `build/arcs-evb-all.bin` 的布局以 `partitions.yaml` 为准，构建时由 `PACK_IMAGES=y` 生成；如同时开启 `COPY_BINARY=y`，会先同步当前版型最新编译的 `ap.bin` 和 `cp.bin` 到 `apps/arcs-evb/res/single-mic/`。

## 烧录

> **首次使用新硬件时，必须根据 `partitions.yaml` 对所有预置烧录分区进行完整烧录。**

支持 ADB 烧录和 cskburn 串口烧录两种方式。设备能正常进入系统或 recovery 时，推荐使用 ADB；设备无法进入 ADB/recovery 时，使用 cskburn 并让设备进入 ROM Boot 模式。

cskburn 工具位于 `arcs-sdk/tools/burn/`。

### 首次烧录流程（全量）

以下命令使用占位符描述地址来源。请从 `partitions.yaml` 读取 `storages.flash.burn_path`、对应分区的 `offset` 和 `file` 后替换。

#### ADB 全量烧录

```bash
adb shell recovery

adb push apps/arcs-evb/res/single-mic/<boot.file> /RAW/NAND/<boot.offset>
adb push apps/arcs-evb/res/single-mic/<ap.file> /RAW/NAND/<ap.offset>
adb push apps/arcs-evb/res/single-mic/<tone.file> /RAW/NAND/<tone.offset>
adb push apps/arcs-evb/res/single-mic/<algo_model.file> /RAW/NAND/<algo_model.offset>
adb push apps/arcs-evb/res/single-mic/<algo_wrap.file> /RAW/NAND/<algo_wrap.offset>
adb push apps/arcs-evb/res/single-mic/<cp.file> /RAW/NAND/<cp.offset>

adb shell reboot hard
```

#### cskburn 全量烧录

```bash
# 按住 Boot 键上电或复位，使设备进入 ROM Boot 模式
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <boot.offset> apps/arcs-evb/res/single-mic/<boot.file>
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <ap.offset> apps/arcs-evb/res/single-mic/<ap.file>
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <tone.offset> apps/arcs-evb/res/single-mic/<tone.file>
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <algo_model.offset> apps/arcs-evb/res/single-mic/<algo_model.file>
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <algo_wrap.offset> apps/arcs-evb/res/single-mic/<algo_wrap.file>
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <cp.offset> apps/arcs-evb/res/single-mic/<cp.file>
```

### 日常开发烧录

系统已正常运行时，通常只需单独烧录 CP 固件。CP 固件地址来自 `cp` 分区的 `offset`，烧录路径来自 `storages.flash.burn_path`。

```bash
adb shell recovery
adb push build/arcs-evb.bin /RAW/NAND/<cp.offset>
adb shell reboot hard
```

如需更新提示音或算法资源，请按 `tone`、`algo_model`、`algo_wrap` 分区的 `offset` 和 `file` 分别烧录。

### 串口恢复烧录

当系统崩溃无法进入 ADB/recovery 时，可以只通过 cskburn 恢复需要更新的分区；地址仍然必须从 `partitions.yaml` 读取。

```bash
# 示例：恢复 CP 固件
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 <cp.offset> build/arcs-evb.bin
```
