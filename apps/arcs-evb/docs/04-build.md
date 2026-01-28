# 工程构建

## 构建系统

项目使用 **CMake + Ninja** 构建系统，通过 `build.sh` 脚本简化操作。

## 环境要求

- **ARCS SDK**: 需要 `arcs-sdk` 子模块
- **工具链**: Nuclei GCC 工具链
- **构建工具**: CMake, Ninja

## 环境变量

```bash
# SDK 路径（自动查找或手动设置）
export ARCS_BASE=/path/to/arcs-sdk

# 工具链路径
export NUCLEI_TOOLCHAIN_PATH=/path/to/gcc

# LISA 工具路径（含 CMake、Ninja）
export LISTENAI_TOOLS_PATH=/path/to/listenai-tools
```

## 构建命令

```bash
# 基本构建（默认使用 arcs_evb 板型）
./build.sh -S ./apps/arcs-evb

# 指定板型
./build.sh -S ./apps/arcs-evb -DBOARD=arcs_mini

# 使用自定义板型
./build.sh -S ./apps/arcs-evb -DBOARD=my_board -DBOARD_SEARCH_PATH=/path/to/boards

# 清理并重新构建
./build.sh -S ./apps/arcs-evb -C

# Release 模式（移除调试信息）
./build.sh -S ./apps/arcs-evb -r

# 显示详细编译命令
./build.sh -S ./apps/arcs-evb -v

# 运行 menuconfig 配置
./build.sh -S ./apps/arcs-evb -t menuconfig

# 传递 CMake 变量
./build.sh -S ./apps/arcs-evb -DCONFIG_MY_FEATURE=y
```

## 构建输出

```
build/
├── arcs-evb.bin             # 最终固件
├── arcs-evb.elf             # ELF 文件
├── arcs-evb.map             # 链接映射
├── compile_commands.json    # 编译命令数据库（用于 IDE）
├── generated/               # 自动生成的文件
│   ├── include/
│   └── tone/
└── ...
```

## Kconfig 配置

项目使用 Kconfig 进行功能配置，主要配置文件：

- `apps/arcs-evb/prj.conf` - 应用配置
- `src/Kconfig` - 源码配置
- `boards/*/Kconfig` - 板级配置

**常用配置项**：
```kconfig
# 核心配置
CONFIG_ARCS_CP_CORE=y              # CP 核启用
CONFIG_MODULE_FREERTOS=y           # FreeRTOS
CONFIG_MODULE_HEAP=y               # 堆管理

# 网络配置
CONFIG_LWIP=y                      # LwIP 协议栈
CONFIG_WIFI=y                      # WiFi
CONFIG_BLE=y                       # 蓝牙

# 显示配置
CONFIG_LISA_DISPLAY=y              # 显示驱动
CONFIG_SDK_MODULE_LVGL8=y          # LVGL 8

# 音频配置
CONFIG_LISA_AUDIO_DEVICE=y         # 音频设备
CONFIG_SDK_MODULE_LISA_PLAYER=y    # 播放器

# 产品分类
CONFIG_CATEGORY_EVB=y              # EVB 产品

# 云端配置
CONFIG_LS_CHAT=y                   # LSChat 云端通信
CONFIG_CLOUD_FULL_DUPLEX_ENABLE=y  # 全双工模式
```
