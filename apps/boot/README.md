# Boot 固件工程

`apps/boot` 是各应用项目共用的 boot 固件工程，用于生成并刷新项目资源目录中的 `boot.bin`。

该工程基于 SDK 的 U-Boot recovery 流程。各应用通过自己的 `build_boot.cmake` 接入，并把当前项目的分区信息传给 `apps/boot/build_boot_common.cmake`。公共脚本会根据分区生成 boot 需要的 Kconfig 片段，再编译独立 boot 镜像。

## 使用方式

在应用项目中开启 boot 编译：

```bash
./build.sh -S ./apps/aopu-yuba -DBUILD_BOOT=y
```

只生成 boot，不覆盖资源文件：

```bash
./build.sh -S ./apps/aopu-yuba -DBUILD_BOOT=y -t build_boot_firmware
```

生成 boot 并覆盖资源文件时，需要同时开启 `COPY_BINARY`：

```bash
./build.sh -S ./apps/aopu-yuba -DBUILD_BOOT=y -DCOPY_BINARY=y -t copy_boot_firmware
```

`apps/arcs-evb` 会根据当前版型选择资源目录。需要覆盖对应 `boot.bin` 时同样要打开 `COPY_BINARY`：

```bash
./build.sh -S ./apps/arcs-evb -DBUILD_BOOT=y -DCOPY_BINARY=y
./build.sh -S ./apps/arcs-evb -DBUILD_BOOT=y -DCOPY_BINARY=y -DCONFIG_BOARD_DUAL_MIC=y
```

## 输出文件

开启 `BUILD_BOOT=y` 会生成 boot 镜像；同时开启 `COPY_BINARY=y` 时，生成后的 boot 镜像会覆盖当前项目对应的资源文件：

- `apps/aopu-yuba/res/boot.bin`
- `apps/scanpen/res/boot.bin`
- `apps/smart-door-lock/res/boot.bin`
- `apps/sunra-e-bike/res/boot.bin`
- `apps/arcs-evb/res/single-mic/boot.bin`
- `apps/arcs-evb/res/dual-mic/boot.bin`

## 配置来源

`build_boot_common.cmake` 会从应用项目 `partitions.cmake` 生成的分区变量中推导 boot 配置：

- `CONFIG_MEM_FLASH_BASE`：boot 分区起始地址
- `CONFIG_MEM_FLASH_SIZE`：boot 分区大小
- `CONFIG_BOOT_FLASH_SIZE`：boot 分区大小
- `CONFIG_APPLICATION_ADDRESS`：AP 分区起始地址
- `CONFIG_BOOT_CP_ENTRY`：AP 分区起始地址
- `CONFIG_BOOT_CONTROL_STORE_BASE_ADDR`：优先使用项目显式配置；未配置时使用 boot 尾部保留区前的 4KB 页面
- `CONFIG_BOOT_CONTROL_STORE_SIZE`：默认 `4096`，可由项目覆盖

如果项目需要额外 boot 配置，可以在项目自己的 `build_boot.cmake` 中设置 `BOOT_EXTRA_CONFIGS`。例如 `apps/scanpen` 会通过该机制增加 SDMMC/TF 相关配置。

`apps/boot/prj.conf` 中显式打开 CherryUSB/ADB 相关宏：

- `CONFIG_BOOT_ADB_BACKEND_CHERRYUSB=y`
- `CONFIG_CHERRYUSB=y`
- `CONFIG_CHERRYUSB_DEVICE=y`
- `CONFIG_CHERRYUSB_DEVICE_SPEED_HS=y`
- `CONFIG_CHERRYUSB_DEVICE_MUSB_LISA=y`
- `CONFIG_CHERRYUSB_APP_CLASS=y`
- `CONFIG_ADB=y`
- `CONFIG_ADB_SYNC=y`
- `CONFIG_ADB_PERF_MODE=y`
- `CONFIG_FREERTOS_STATIC_ALLOCATION_ENABLE=y`

这样 boot 工程不依赖隐式 `select` 或生成配置来表达 CherryUSB 后端需求。

## 与整包打包的关系

当同时开启 `BUILD_BOOT=y`、`COPY_BINARY=y` 和 `PACK_IMAGES=y` 时，boot 公共脚本会让 `pack_images` 依赖 `copy_boot_firmware`。这样整包打包前会先刷新 `res/boot.bin`，避免打包到旧的 boot 镜像。

如果只开启 `BUILD_BOOT=y` 和 `PACK_IMAGES=y`，则只构建 boot，不覆盖 `res/boot.bin`；打包流程仍使用资源目录中已有的 boot 镜像。
