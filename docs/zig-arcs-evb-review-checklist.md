# zig-arcs-evb Review Checklist

本文用于审查 `apps/arcs-evb` 到 `apps/zig-arcs-evb` 的阶段性 Zig 迁移改动，并作为后续拆分提交/PR 的索引。它不是迁移规范本身；binding 规范以 `docs/zig-binding-guidelines.md` 为准。

## 变更分组

| 分组 | 主要路径 | 审查目标 | 建议提交粒度 |
| --- | --- | --- | --- |
| SDK Zig helper/binding | `arcs-sdk/labs/zig/adapter/**` | Zig target、C include、SDK 级 binding 可被多个项目复用 | 单独提交，先于 app 迁移 |
| SDK Zig tests | `arcs-sdk/test/zig/**` | 证明 SDK binding 在 test 阶段能发现 C API 签名/ABI 不匹配 | 可与 SDK binding 同提交或紧随其后 |
| module Zig binding | `modules/ebus/zig/**`、`modules/ebus/CMakeLists.txt` | module 级 binding 位于 module 内，避免 app 复制 | 单独提交 |
| project Zig helper | `src/zig/**`、`test/zig/**` | voiceassistant 级公共 helper、binding test、MCP helper | 单独提交 |
| Zig app migration | `apps/zig-arcs-evb/**` | 新 app、Zig service/MCP/UI 迁移、ABI shim、manifest | 可按 app 基础拷贝与 Zig 迁移拆分 |
| CI and docs | `script/ci/**`、`docs/**` | 回归矩阵、manifest/compile graph、hardware smoke、维护文档 | 单独提交，通常放最后 |

## 重点审查项

- Binding 分层：SDK 通用能力只在 `arcs-sdk/labs/zig/`；module 共享能力在 `modules/<module>/zig/`；voiceassistant 项目共享能力在 `src/zig/`；app 私有 glue 才进入 `apps/zig-arcs-evb/src/`。
- C API 对齐：Zig binding 使用当前 C header 作为 source of truth；新增/修改/删除 C API 应通过 binding test、functional test 或 manifest/compile graph gate 暴露。
- ABI shim：`*_abi.c` 只承载 LVGL class layout、`sizeof(...)`、opaque 字段访问、C inline wrapper；业务逻辑应在对应 `src/ui/*.zig` 中；新增 shim 必须同步登记到 manifest 的 `abi_shims`，且不能 include 或调用 model、presenter、service、module、MCP、Zephyr lifecycle/thread 等业务符号。
- Zig dep 覆盖：`apps/zig-arcs-evb/src/**/*.zig` 除 `src/zig_app.zig` 外必须出现在 `apps/zig-arcs-evb/CMakeLists.txt` 的 Zig deps 中。
- Manifest 一致性：`apps/zig-arcs-evb/zig_migration_manifest.json` 必须分类所有 app 内 `.c` 源；legacy non-firmware C 必须有 `legacy_c_migrations` 指向 Zig 实现，且 non-firmware C 不能进入 firmware compile graph。
- 资源/二进制：`apps/zig-arcs-evb/res/**`、`romfs/**`、`tone_tool/**` 多为从 `apps/arcs-evb` 继承的资源/二进制，review 时重点确认是否需要随新 app 一起提交，避免无意改动资源内容。
- 配置开关：`CONFIG_WIFI_MANAGER`、`CONFIG_MIDDLEWARE_ALARM`、single/dual mic、dual mic lite、remote AP/package 构建路径应保持与 `apps/arcs-evb` 行为一致；Wi-Fi disabled 变体必须验证 conditional Zig deps 与 manifest mapping。
- 内存/生命周期：LVGL 对象、timer、user data、字符串拷贝、`lv_mem_alloc/free`、C callback user_data 的所有权需要逐个确认。
- 并发/事件：ebus 订阅、workqueue、UI invoke、服务初始化顺序需要保持 C app 行为，不应在 Zig 迁移中改变线程/中断约束。
- Simulator 边界：保留给 `LISA_UI_SIM` 的 C 源只能在 simulator 构建中使用，不允许回到 firmware compile graph。

## 必跑门禁

普通 runner：

```bash
script/ci/zig_host_ci.sh
```

硬件 runner：

```bash
script/ci/zig_hardware_smoke_ci.sh --serial /dev/ttyACM0
```

单项排查可使用：

```bash
script/ci/zig_regression.sh --keep-package
script/ci/zig_arcs_evb_smoke.py --image build-zig-regression-zig_arcs_evb_default_full_package/arcs-evb-all.bin --serial /dev/ttyACM0
```

## 当前验证基线

最近一次完整验证应在提交说明或 PR 描述中引用：

- Host CI summary：`/tmp/zig-host-ci-next-20260529-145631/regression/summary.tsv`
- Hardware CI regression summary：`/tmp/zig-hardware-smoke-ci-next-20260529-150345/regression/summary.tsv`
- Hardware smoke summary：`/tmp/zig-hardware-smoke-ci-next-20260529-150345/smoke/smoke_summary.tsv`

如果重新运行验证，应替换为新的 summary 路径。

## 合入前检查

- `git status --short` 中只包含本次预期路径；不要混入无关改动。
- `arcs-sdk` 和 `modules/ebus` 为 submodule 时，先提交/引用子模块变更，再提交主仓库指针。
- 确认 `build-zig-*` 已清理；硬件 CI 默认清理，调试保留时需在最终合入前手动清理。
- 文档中的验证路径与实际最新运行结果一致。
- 现有 Zig app/sample/test 必须出现在 `script/ci/zig_regression.sh` expected 清单中；新增 Zig target 可先由自动发现覆盖，但稳定后应评估是否纳入 expected 清单。
- 如果 manifest allowlist 增加新的 firmware C 类别，需要在 PR 中说明为什么不能迁移为 Zig 或为什么必须保留 C。
