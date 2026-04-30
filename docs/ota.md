# OTA 升级流程

本文档描述 voiceassistant 工程通用 OTA 流程。各项目只维护自己的分区表、打包列表和升级源配置。

## 职责边界

- APP 侧只负责提交 OTA request，并在需要时重启进入 boot/recovery。
- boot/recovery 负责读取升级包、校验 manifest、解包并写入目标 flash 地址。
- boot 不理解 AP、CP 或资源包的业务语义，只消费升级包 manifest 中的“文件 -> flash 地址”映射。
- `boot` 分区不通过 OTA 包升级；其它分区是否参与 OTA 由项目的 `ota_package.json` 决定。

## OTA 源

### Flash OTA

Flash OTA 适用于没有 TF/eMMC 文件系统依赖的项目。APP 侧调用 `uboot_ota_start_from_flash(offset, size)`，boot 按 flash offset/size 读取已经预置好的 `update.txz`。

要求：

- boot/recovery 启用 `CONFIG_BOOT_OTA_PACKAGE=y`。
- APP 侧启用 `CONFIG_APP_OTA=y`；OTA handoff 通过 `src/system/ota` 下的本地 boot API 头文件和静态库完成。
- 升级包必须提前写入 staging 区，且 staging 区不能覆盖 `boot`、`ap`、`cp`、资源、`easyflash`、`nvds` 等业务/工厂分区。

### TF OTA

TF OTA 适用于带 TF/eMMC FAT 文件系统的项目。APP 侧调用 `uboot_ota_start_from_tf(path)`，boot/recovery 从 `/SD:/...` 读取升级包。

要求：

- boot/recovery 启用 `CONFIG_BOOT_OTA_PACKAGE=y` 和 `CONFIG_BOOT_OTA_SOURCE_TF=y`。
- APP 侧传给 boot 的 request path 使用相对路径，例如 `download/update.txz`。
- 文件系统路径通常是 `/SD:/download/update.txz`。

## 打包配置

每个项目维护两个配置文件：

- `res/partitions.yaml`：分区事实，描述分区地址、大小、存储介质和默认文件名。
- `res/ota_package.json`：OTA 打包策略，描述本项目允许打包的镜像列表。

`ota_package.json` 是项目配置，应提交到仓库；它不是每次打包自动覆盖的临时产物。可以用工具初始化生成一次，然后按项目需求 review 和维护：

`--package-list` 直接指定实际使用的 `ota_package.json` 文件。`ota_package.json` 中的 `partitions` 字段声明分区表路径，路径相对于 `ota_package.json` 所在目录解析；需要临时覆盖时可以使用 `--partitions`。

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --init-package-list
```

初始化策略：

- 排除 `boot`。
- 排除非 flash 分区。
- 排除没有 `file` 的分区。
- 有 `file` 且未标记 `pack: false` 的 `firmware` 和 `resource` 分区进入 `images`。
- 初始化生成的 `default` 与 `images` 保持一致，表示默认生成全量 OTA 包。
- `storage: flash` 会生成 `target.type: nor`；`storage: emmc` 会生成 `target.type: sdraw`，最终 OTA manifest 中对应 `copy_to.type`。

已有配置不自动覆盖；确实需要重建时显式加 `--force`。

配置示例：

```json
{
  "version": 1,
  "partitions": "partitions.yaml",
  "default": ["ap", "cp"],
  "images": [
    {"name": "ap", "partition": "ap", "path": "ap.bin"},
    {"name": "cp", "partition": "cp", "path": "cp.bin"},
    {"name": "emmc_algo", "partition": "emmc_algo", "path": "algo/algo_emmc.bin"}
  ]
}
```

## 生成升级包

默认按 `ota_package.json` 的 `images` 列表生成全量升级包：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --output build/update.txz
```

只打指定镜像：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --only ap,cp \
  --output build/update.txz
```

覆盖某个镜像的输入文件：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --only cp \
  --image cp=build/aiui.bin \
  --output build/update.txz
```

`--only` 使用 `ota_package.json` 中的镜像名；`--image name=path` 只覆盖该镜像的文件路径。未覆盖的路径相对于 `ota_package.json` 所在目录解析。

通常只需要指定 `ota_package.json`；工具会使用其中的 `partitions` 字段定位分区表：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --output build/update.txz
```

如果需要临时使用其它分区表，可以通过 `--partitions` 覆盖 `ota_package.json` 中的配置：

```bash
python3 tools/ota/gen_ota_package.py \
  --package-list ota_package.json \
  --partitions custom_partitions.yaml \
  --output build/update.txz
```

## Shell 验证命令

启用 `CONFIG_OTA_SHELL=y` 后可用：

```text
ota check [path]     # 检查当前配置 OTA 源是否可用
ota request [path]   # 写入 OTA request，不重启
ota start [path]     # 写入 request 并软重启进入 boot OTA
ota failure          # 查看上一次 boot OTA 失败原因
recovery             # 请求进入 recovery
```

Flash source 下参数含义是 flash 中 `update.txz` 的位置和实际大小：

- `ota start <offset> <size>`：运行时指定 staging offset 和实际包大小。
- Flash OTA 不支持不带参数启动，因为 `update.txz` 的实际大小由每次打包结果决定。

TF source 下 `path` 为空时使用项目默认路径。

## 版本说明

当前 boot/recovery 不消费业务版本号，因此升级包不写入应用版本。包内 `version` 仅表示 boot OTA manifest/schema 版本。

## 常见失败

- `source_unavailable`：boot 侧找不到升级源；Flash 场景通常是 offset/size 错误，TF 场景通常是卡、挂载或路径问题。
- `tf_open_failed`：boot 已能访问 TF 文件系统，但 request path 对应文件打不开。
- `flash_range_invalid`：APP 写入的 flash offset/size 非法或 size 为 0。
- `package_invalid` / `manifest_invalid`：升级包格式或 manifest 不符合 boot 解析要求。
- `image_missing`：manifest 中声明的镜像文件未出现在包内。
- `image_verify_failed`：镜像校验失败或写入后验证失败。
