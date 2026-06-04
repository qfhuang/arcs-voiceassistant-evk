# Zig Binding 分层规范

本文定义 voiceassistant 仓库中 Zig binding 的归属、目录与测试规则。核心原则是：binding 跟随 C API 的所有者，而不是跟随第一个使用它的 app。

## 分层归属

| C API 来源 | Zig binding 位置 | 适用范围 |
| --- | --- | --- |
| `arcs-sdk/` 通用 SDK API | `arcs-sdk/labs/zig/adapter/src/bindings/` | 所有 ARCS SDK 工程 |
| `modules/<module>/` 独立模块 API | `modules/<module>/zig/` | 其它项目也可复用的模块级能力 |
| `src/` 下 voiceassistant/PDK 项目级 API | `src/zig/` | 本仓多个 app 共享 |
| `apps/<app>/` app 私有 API | `apps/<app>/src/zig/` 或 `apps/<app>/src/c_shims/` | 单个 app 的策略、状态机、板级 glue |

禁止多个 app 重复实现同一个公共 binding。若第二个 app 也需要某个 binding，应将它提升到 API 所属组件层。

## SDK 通用 binding

`arcs-sdk/labs/zig/adapter` 只放 SDK 通用能力，例如：

- `lisa_device`、`lisa_gpio`、`lisa_uart`、`lisa_i2c`、`lisa_spi`、`lisa_adc`、`lisa_pwm`
- `lisa_display`、`lisa_camera`、`lisa_audio`、`lisa_touch`
- `lisa_thread`、`lisa_mutex`、`lisa_queue`、`lisa_timer`、`lisa_mem`、`sysheap`、`lisa_log`
- SDK 级组件如 `lisa_kv`、`lisa_wifi`、`lisa_bluetooth`

SDK binding 的测试应位于 `arcs-sdk/test/zig/`。

## 模块级 binding

独立模块可以在自身目录导出 Zig package：

```text
modules/<module>/zig/
  root.zig
  bindings.zig
  hal.zig            # 可选
  README.md
  tests/             # 可选
```

模块 CMake 可注册自身 Zig package：

```cmake
listenai_zig_register_module(
    NAME ebus
    ROOT ${CMAKE_CURRENT_SOURCE_DIR}/zig/root.zig
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/zig/bindings.zig
    C_INCLUDE_DIRS
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
```

app 或测试 target 通过 `USE_REGISTERED_MODULES` 使用：

```cmake
listenai_maybe_enable_zig_target(${PROJECT_NAME}
    USE_REGISTERED_MODULES ebus
)
```

## 项目级 pdk package

voiceassistant/PDK 项目级 API 统一从 `src/zig/root.zig` 导出，app 侧使用：

```zig
const pdk = @import("pdk");
```

项目级 CMake helper 会把 `pdk` 注册为 Zig module。项目级 binding 的测试应位于 `test/zig/`。

示例：`src/server/lschat_server/mcp/mcp.h` 的通用类型与 helper 函数放在 `src/zig/bindings/server/mcp.zig`；
具体 app 的 MCP 工具名称、描述、处理函数和 `.mcp_tool` linker section 实例仍属于 app 私有策略。

## App 私有 Zig 代码

`apps/<app>/src/zig/` 只放该 app 的策略、状态机、UI 模型、板级 pinmux、迁移期 glue。以下内容适合暂时留在 app 内：

- EVB 按键电压档位、GPIO pin、IOMux 配置
- app-local `tone.h` 资源使用
- app-local MCP 工具组合策略
- C linker section、`SYS_INIT`、复杂宏、`static inline` 包装 shim

若 app 私有 binding 被其它 app 需要，应提升到 `src/zig/` 或 `modules/<module>/zig/`。

## Binding 文件要求

每个 binding 文件应说明：

- 对应 C header
- 依赖的 `CONFIG_*` 或 include 目录
- 暴露的类型、函数、常量、callback
- 对应的 contract test 位置

raw binding 应保持 C API 语义，不在 binding 层实现 app 策略。Zig 风格封装应放在 `hal/` 或 app 逻辑层。

若 binding 使用 `@cImport` 直接引入 C header，建议在 binding 内导出同一个 C import 命名空间，例如 `pub const c_api = c;`。contract test 对含 C struct pointer、callback typedef 或 opaque pointer 的函数签名做 `@TypeOf(...)` 检查时，应优先使用该 `c_api` 作为 source-of-truth：

```zig
const bt_c = bluetooth.c_api;
const check: @TypeOf(bt_c.lisa_bluetooth_connect_by_addr) =
    bluetooth.lisa_bluetooth_connect_by_addr;
```

不要把两个独立 `@cImport` 实例中生成的同名 C struct 类型直接用于函数类型赋值比较；Zig 会把它们视为不同类型。若需要独立验证 header 布局，可用另一份 `@cImport` 做 `sizeof`、`alignof`、`offsetof`、macro/enum 值比较。

## 测试要求

公共 binding 必须有 contract test。contract test 至少覆盖：

- C 声明存在性
- `sizeof` / `alignof`
- 关键字段 `offsetof`
- enum/macro 值
- callback `callconv(.C)` 和 payload ABI
- module 级 binding 还要覆盖 `listenai_zig_register_module(... MODULE_DEPS ...)`
  的传递依赖，避免多个 app 复用时漏传 Zig module 或 C include 目录

功能测试用于验证运行时行为，但不能替代 contract test。结构体大小一致也不能证明字段顺序、常量值或函数签名兼容。

## 回归验证

阶段性迁移合入前，先按 `docs/zig-arcs-evb-review-checklist.md` 做变更分组、审查重点和验证证据检查。

修改以下任一路径时，需要跑 Zig 回归矩阵：

- `arcs-sdk/labs/zig/**`
- `src/zig/**`
- `modules/*/zig/**`
- `apps/zig-*` 或 `apps/zig_*`
- `arcs-sdk/test/zig/**`
- `arcs-sdk/samples/libraries/zig/**`
- `test/zig/**`

统一入口：

```bash
script/ci/zig_regression.sh
```

CI 分层入口：

```bash
# 普通 runner：语法/manifest/whitespace 检查 + 全量 Zig 回归 + compile graph 检查
script/ci/zig_host_ci.sh

# 硬件 runner：全量 Zig 回归并保留整包 + 烧录后串口 smoke
script/ci/zig_hardware_smoke_ci.sh --serial /dev/ttyACM0
```

两个 wrapper 都支持 `--board` 与 `--out-dir`。硬件入口额外支持 `--serial`、`--burn-baud`、`--log-baud` 和 `--duration`，默认沿用 `apps/arcs-evb` 的 `/dev/ttyACM0`、`3000000`、`921600`。
硬件入口会在 smoke 完成后默认清理临时的 `build-zig-regression-zig_arcs_evb_default_full_package`；需要保留构建目录排查时显式传入 `--keep-build-dir`。

脚本默认使用 `arcs_evb`。现有 Zig app/sample/test 采用显式基线清单，不允许因为目录重命名、删除 `CMakeLists.txt` 或移除 Zig 源而静默跳过；新增 target 则通过自动发现补充覆盖。若有意删除或退役某个现有 Zig target，需要同步更新 `script/ci/zig_regression.sh` 中的 expected 列表并在 review 中说明原因。

自动发现范围为以下目录中包含 `CMakeLists.txt` 和 Zig 源码的 target：

- `test/zig/*`
- `apps/zig-*` 和 `apps/zig_*`，其中 `apps/zig-arcs-evb` 作为主迁移 app 单独构建
- `arcs-sdk/test/zig/*`
- `arcs-sdk/samples/libraries/zig/*`

当前矩阵覆盖：

- project Zig test：`test/zig/voiceassistant_binding_test`
  - 同时覆盖 `modules/ebus/zig` 引用、registered module 的传递 `MODULE_DEPS`，以及 ebus Zig callback 的同步 publish/subscribe/filter/user_data 闭环
- `apps/zig-arcs-evb` 默认配置、`CONFIG_MIDDLEWARE_ALARM=n`、`CONFIG_WIFI_MANAGER=n`、双麦、双麦 lite
- `CONFIG_WIFI_MANAGER=n` 变体会额外运行 compile graph/manifest 检查，验证 conditional Zig deps 与 `legacy_c_migrations[].config`
- 现有项目 Zig app：`apps/zig_helloworld`、`apps/zig-audio-play-rec`
- SDK Zig test：`binding_test`、`functional_test`、`display_test`
- SDK Zig sample：`helloworld`、`blinky`、`audio_play`、`wifi_demo`
- `apps/zig-arcs-evb` 整包构建
- `apps/zig-arcs-evb` 迁移 manifest 与固件编译图 allowlist 检查，确保 app/model/presenter/UI portable 等已迁移 C 源不再进入固件编译图

`apps/zig-arcs-evb/zig_migration_manifest.json` 是该 app 的迁移状态清单。新增、迁移或删除 app 内 C/Zig 源时必须同步更新 manifest。CI 中的 `script/ci/check_zig_arcs_evb_compile_graph.py` 会校验：

- manifest 中声明的文件/目录必须存在。
- `apps/zig-arcs-evb` 下每个 `.c` 源必须被 manifest 分类为 firmware C、ABI shim 或 non-firmware C。
- 作为 simulator/reference 保留的 legacy non-firmware C 必须在 `legacy_c_migrations` 中声明对应 Zig 实现；一个 legacy C 可对应多个 Zig 文件，例如拆分后的 voice model。
- `legacy_c_migrations[].zig` 必须存在并进入 app Zig deps；若迁移只在特定 Kconfig 下启用，需要声明 `config`，checker 会按当前 build 配置判断是否要求进入 deps。
- app 内所有 `*_abi.c` 必须列入 `abi_shims`，且 `abi_shims[].c` 必须保持 `_abi.c` 后缀。
- ABI shim 必须声明至少一个 `extern *_zig_*` 入口，且这些入口名称必须出现在 manifest 指向的 Zig 实现文件中。
- ABI shim 只能 include 自身对应 view/widget header、`lvgl.h` 和少量标准头；不能 include model、presenter、service、module 或 MCP 业务头。
- ABI shim 中不允许出现 ebus、MCP、KV、Bluetooth、HTTP、app service、UI model/presenter、Zephyr lifecycle/thread 等业务或生命周期符号；这些逻辑必须保留在 Zig 实现或公共 binding 中。
- non-firmware C 不允许进入 firmware compile graph。
- ABI shim 必须有对应 Zig 实现，且该 Zig 实现列入 app 的 Zig 构建依赖。
- `apps/zig-arcs-evb/src/**/*.zig` 除入口文件外，必须列入 app 的 Zig 构建依赖。

`apps/zig-arcs-evb` 固件中允许保留的 app 内 C 源仅限 manifest 中的以下类别：

- `apps/zig-arcs-evb/ui/apps/llm/views/**/*_abi.c`：LVGL class layout、`sizeof(...)`、opaque 字段访问、C inline wrapper 等最小 ABI shim；每个 ABI shim 必须有对应的 `apps/zig-arcs-evb/src/ui/<name>.zig`，并列入 `apps/zig-arcs-evb/CMakeLists.txt` 的 Zig 构建依赖。
- `apps/zig-arcs-evb/misc/tiny_jpeg_impl.c`：第三方 `tiny_jpeg.h` 的 implementation unit。
- `apps/zig-arcs-evb/ui/assets/ble_qr.c`、`apps/zig-arcs-evb/ui/assets/fonts/**/*.c`、`apps/zig-arcs-evb/ui/lv-i18n/lv_i18n.c`：资源、字体和 i18n 数据。
- `<build>/generated/assets/**/*.c`：构建期生成的 LVGL 资源数据。

其他 `apps/zig-arcs-evb` 下的 C 源进入 firmware compile graph 都应视为迁移回退或新增未迁移 glue，需要先迁移为 Zig 或明确更新 manifest 原因。保留给 simulator 使用的 `ui/apps/llm` C 源只应在 `LISA_UI_SIM` 下参与编译。

同时，`apps/zig-arcs-evb/src/**/*.zig` 除入口 `src/zig_app.zig` 外，必须列入 `apps/zig-arcs-evb/CMakeLists.txt` 的 Zig 构建依赖。这样新增 Zig 源不会因为漏加 `ZIG_APP_DEPENDS` 而逃过增量构建、CI 回归和 ABI shim 对应关系检查。

需要保留整包给板端 smoke test 时：

```bash
script/ci/zig_regression.sh --keep-package
```

脚本会输出 `summary.tsv` 和每个 target 的构建日志。失败 target 的 build 目录会保留用于排查；成功 target 默认清理 build 目录以降低磁盘占用。

## 板端 smoke test

`apps/zig-arcs-evb` 的最终验收需要在真实 EVB 上执行烧录后串口日志 smoke test。默认沿用 `apps/arcs-evb` 的串口整包烧录方式：

```bash
script/ci/zig_arcs_evb_smoke.py \
  --image build-zig-regression-zig_arcs_evb_default_full_package/arcs-evb-all.bin \
  --serial /dev/ttyACM0
```

默认行为：

- 使用 `arcs-sdk/tools/burn/cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 <image>` 烧录整包。
- 以 `921600` 波特率采集串口日志，默认采集 60 秒。
- 烧录后发送 `reboot`，确保日志覆盖一次完整启动。
- 输出 `burn.log`、`serial.log`、`serial.clean.log` 和 `smoke_summary.tsv`。

只检查已有串口日志时：

```bash
script/ci/zig_arcs_evb_smoke.py --log /tmp/zig-arcs-evb-smoke.log
```

smoke test 的失败条件：

- 串口日志出现 `HardFault`、`MemManage`、`panic`、`assert`、`watchdog`、`stack overflow`、`zig-arcs-evb init failed` 等 fatal 模式。
- 缺少关键启动标记，例如 `Application Ready`、`BLE init end`、`Zig contract self-test PASS`、`Zig app services initialized`、LED/音量/亮度/按键服务初始化日志。

Wi-Fi 未配置、KV 默认值缺失、当前硬件未接 camera sensor 等环境相关日志不作为 smoke test 的默认失败条件，除非它们导致 fatal 模式或关键启动标记缺失。
