# Tone Bin Runtime Update Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 为 `tone.bin` 增加“临时区下载、正式区回拷、掉电恢复”的运行时更新能力，在无 A/B 分区的条件下安全替换提示音资源。

**Architecture:** 新增 `tone_update` 模块统一管理 KV 元数据、临时区校验、正式区拷贝与启动恢复。运行时提示音优先从正式原始分区加载，工厂 ROMFS 仅作为最终兜底源。更新时通过状态机屏蔽新的提示音播放请求，并以正式区最终 hash 作为唯一成功判据。

**Tech Stack:** C (C99), ARCS SDK, FreeRTOS, lisa_flash, lisa_kv, app_tone, build.sh/CMake/Ninja

**Design Doc:** `docs/plans/2026-04-02-tone-bin-update-design.md`

---

## Task 1: 定义提示音更新配置与元数据接口

**Files:**
- Modify: `src/middleware/tone/Kconfig`
- Modify: `apps/arcs-evb/prj.conf`
- Create: `src/middleware/tone/tone_update.h`

**Step 1: 为提示音更新增加 Kconfig 配置**

在 `src/middleware/tone/Kconfig` 中新增以下配置项：

```kconfig
config MIDDLEWARE_TONE_RUNTIME_UPDATE
    bool "Enable runtime tone.bin update"
    depends on MIDDLEWARE_TONE
    default y

config TONE_ACTIVE_ADDR
    hex "Active tone partition address"
    default 0x30100000

config TONE_ACTIVE_SIZE
    hex "Active tone partition size"
    default 0x00100000

config TONE_TEMP_ADDR
    hex "Temporary tone download partition address"
    default 0x30200000

config TONE_TEMP_SIZE
    hex "Temporary tone download partition size"
    default 0x00100000

config TONE_UPDATE_META_KV_KEY
    string "Tone update meta KV key"
    default "tone.update.meta"
```

**Step 2: 在应用配置中显式填入分区值**

在 `apps/arcs-evb/prj.conf` 中增加：

```kconfig
CONFIG_MIDDLEWARE_TONE_RUNTIME_UPDATE=y
CONFIG_TONE_ACTIVE_ADDR=0x30100000
CONFIG_TONE_ACTIVE_SIZE=0x00100000
CONFIG_TONE_TEMP_ADDR=0x30200000
CONFIG_TONE_TEMP_SIZE=0x00100000
```

如果当前 `0x30100000` 仍指向整块 ROMFS，则先改为独立的原始提示音分区地址，不允许继续把运行时更新目标放在 ROMFS 文件内部。

**Step 3: 创建更新模块头文件**

在 `src/middleware/tone/tone_update.h` 中定义：

```c
typedef enum {
    TONE_UPDATE_STATE_IDLE = 0,
    TONE_UPDATE_STATE_DOWNLOADING,
    TONE_UPDATE_STATE_TEMP_READY,
    TONE_UPDATE_STATE_COPYING,
    TONE_UPDATE_STATE_VERIFYING,
} tone_update_state_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t state;
    uint32_t active_addr;
    uint32_t active_size;
    uint32_t temp_addr;
    uint32_t temp_size;
    uint32_t target_size;
    uint8_t target_sha256[32];
    uint8_t temp_valid;
    uint8_t reserved2[3];
    uint8_t temp_sha256[32];
    uint32_t crc32;
} tone_update_meta_t;

int tone_update_init(void);
int tone_update_mark_download_start(uint32_t target_size, const uint8_t target_sha256[32]);
int tone_update_mark_temp_ready(uint32_t temp_size, const uint8_t temp_sha256[32]);
int tone_update_copy_temp_to_active(void);
int tone_update_recover_if_needed(void);
bool tone_update_is_busy(void);
```

**Step 4: 先检查配置编译可见性**

Run: `./build.sh -S ./apps/arcs-evb -t menuconfig`

Expected: 在 `Tone Manager` 下能看到运行时更新开关和分区地址配置项。

**Step 5: 提交本任务**

```bash
git add src/middleware/tone/Kconfig apps/arcs-evb/prj.conf src/middleware/tone/tone_update.h
git commit -m "feat: add tone update configuration and metadata api"
```

---

## Task 2: 加固 `tone.bin` 解析并让提示音从正式分区加载

**Files:**
- Modify: `src/middleware/tone/app_tone.c`
- Modify: `src/middleware/tone/app_tone.h`
- Modify: `src/system/platform.c`

**Step 1: 在 `app_tone` 中增加镜像合法性校验函数**

在 `src/middleware/tone/app_tone.h` / `src/middleware/tone/app_tone.c` 中新增类似接口：

```c
int app_tone_validate_image(uint32_t flash_addr, uint32_t image_size, uint16_t *out_count);
int app_tone_init_ex(uint32_t flash_addr, uint32_t image_size);
```

校验逻辑必须覆盖：

- `total_cnt > 0`
- `total_cnt <= MAX_TONE_CNT`
- 长度表总长度不超过 `image_size`
- 所有 tone 长度累加后不越界

**Step 2: 让原有 `app_tone_init()` 复用新校验逻辑**

最小实现：

```c
int app_tone_init(uint32_t flash_addr)
{
    return app_tone_init_ex(flash_addr, CONFIG_TONE_ACTIVE_SIZE);
}
```

如果需要兼容工厂 ROMFS，则在上层显式传入实际大小，不要继续在底层猜测。

**Step 3: 修改平台启动路径优先加载正式提示音分区**

在 `src/system/platform.c` 中把当前“直接从 ROMFS 获取 `zh-CN/tone.bin` 再初始化”的路径改成：

1. `tone_update_recover_if_needed()`
2. `app_tone_init_ex(CONFIG_TONE_ACTIVE_ADDR, CONFIG_TONE_ACTIVE_SIZE)`
3. 失败时再回退 ROMFS 工厂包

保留 ROMFS 作为兜底，不再把 ROMFS 当作正常更新目标。

**Step 4: 构建并检查提示音初始化路径**

Run: `./build.sh -S ./apps/arcs-evb`

Expected: 构建成功，且 `platform.c`、`app_tone.c` 无未声明符号。

**Step 5: 提交本任务**

```bash
git add src/middleware/tone/app_tone.c src/middleware/tone/app_tone.h src/system/platform.c
git commit -m "feat: validate tone images and load active tone partition"
```

---

## Task 3: 实现更新元数据、临时区校验与正式区拷贝引擎

**Files:**
- Create: `src/middleware/tone/tone_update.c`
- Modify: `src/middleware/tone/CMakeLists.txt`
- Reference: `src/middleware/vendor_storage/vendor_ops.c`
- Reference: `src/middleware/alarm/alarm.c`

**Step 1: 把新模块加入构建**

在 `src/middleware/tone/CMakeLists.txt` 中追加：

```cmake
listenai_library_sources(
    app_tone.c
    tone_update.c
)
```

**Step 2: 实现 KV 元数据读写**

在 `tone_update.c` 中实现：

- `meta_load()`
- `meta_store()`
- `meta_clear()`
- `meta_crc32()`

KV 使用 `lisa_kv_get_blob()` / `lisa_kv_set_blob()`，读写单一 blob 键，不要拆成多个键。

**Step 3: 实现临时区 hash 校验与格式校验**

在 `tone_update_mark_temp_ready()` 前完成：

```c
static int verify_temp_image(uint32_t temp_addr,
                             uint32_t temp_size,
                             const uint8_t expected_sha256[32]);
```

内部顺序固定为：

1. 计算临时区 `sha256`
2. 对比目标 hash
3. 调用 `app_tone_validate_image()`
4. 成功后再写 `TEMP_READY`

**Step 4: 实现正式区回拷**

在 `tone_update_copy_temp_to_active()` 中按擦除粒度循环：

```c
for (offset = 0; offset < target_size; offset += chunk_size) {
    read temp -> buffer;
    erase active chunk;
    write active chunk;
    read back active chunk and compare;
}
```

状态切换顺序：

1. `meta.state = TONE_UPDATE_STATE_COPYING`
2. 落盘 KV
3. 执行回拷
4. `meta.state = TONE_UPDATE_STATE_VERIFYING`
5. 计算正式区整包 hash
6. 匹配则 `meta_clear()`；不匹配则返回失败并保留 `TEMP_READY` 所需信息

**Step 5: 构建并检查链接**

Run: `./build.sh -S ./apps/arcs-evb`

Expected: 新增 `tone_update.c` 后构建成功，无重复符号或缺失的 flash/KV 接口。

**Step 6: 提交本任务**

```bash
git add src/middleware/tone/CMakeLists.txt src/middleware/tone/tone_update.c
git commit -m "feat: add tone update metadata and copy engine"
```

---

## Task 4: 集成启动恢复与播放屏蔽逻辑

**Files:**
- Modify: `src/system/platform.c`
- Modify: `src/category/comm/pdk_player_comm.c`
- Modify: `src/middleware/tone/tone_update.h`

**Step 1: 在启动路径接入恢复逻辑**

在 `src/system/platform.c` 中保证提示音初始化前调用：

```c
int rc = tone_update_recover_if_needed();
if (rc != 0) {
    LOGW("tone recover failed, fallback to factory tone");
}
```

恢复逻辑必须按以下顺序判断：

1. 元数据是否有效
2. 正式区 hash 是否已经等于目标 hash
3. 临时区是否仍完整
4. 临时区有效则重新全量拷贝，否则清状态并等待重新下载

**Step 2: 在播放器入口屏蔽更新窗口的 tone 播放**

在 `src/category/comm/pdk_player_comm.c` 中的 `PLAYER_CMD_PLAY_TONE` 分支前加入：

```c
if (tone_update_is_busy()) {
    LOGW("tone update busy, drop tone play request");
    break;
}
```

开始回拷前额外调用：

```c
app_player_stop_sync(PLAYER_T_TONE);
```

以确保旧正式区地址不再被播放器继续使用。

**Step 3: 给恢复与拷贝流程补充日志**

关键日志至少覆盖：

- 进入的 update state
- 正式区 hash 校验结果
- 临时区 hash 校验结果
- 是否触发重新拷贝
- 是否回退到工厂 ROMFS

**Step 4: 构建并检查启动路径**

Run: `./build.sh -S ./apps/arcs-evb`

Expected: 构建成功，`tone_update_recover_if_needed()` 与 `tone_update_is_busy()` 均已接入。

**Step 5: 提交本任务**

```bash
git add src/system/platform.c src/category/comm/pdk_player_comm.c src/middleware/tone/tone_update.h
git commit -m "feat: recover interrupted tone updates on boot"
```

---

## Task 5: 补充验收文档并执行手工验证

**Files:**
- Modify: `apps/arcs-evb/docs/09-memory-layout.md`
- Modify: `docs/plans/2026-04-02-tone-bin-update-design.md`

**Step 1: 更新内存布局文档**

在 `apps/arcs-evb/docs/09-memory-layout.md` 中补充：

- `tone_active` 分区地址与大小
- `tone_temp` 分区地址与大小
- 提示音更新期间临时区不可复用的说明

**Step 2: 补充最终设计文档中的实际配置值**

把实现过程中最终确定的地址、大小、KV 键名、恢复行为回填到设计文档中，避免设计与实现漂移。

**Step 3: 手工验证正常更新**

手工执行以下序列：

1. 下载完整新包到临时区
2. 写 `TEMP_READY`
3. 触发 `tone_update_copy_temp_to_active()`
4. 重启设备
5. 播放一个已知 tone id

Expected:

- 启动日志显示正式区 hash 与目标 hash 一致
- 提示音可正常播放
- `tone.update.meta` 已清空或处于 `IDLE`

**Step 4: 手工验证掉电恢复**

分别在以下时刻断电再上电：

- 临时区下载完成后、正式区未开始擦除前
- 正式区拷贝 10% / 50% / 90%
- 正式区写完、最终校验前

Expected:

- 若正式区已完整，系统直接收尾成功
- 若正式区不完整但临时区完整，系统自动从头重拷
- 若临时区损坏，系统清状态并重新进入下载流程

**Step 5: 提交本任务**

```bash
git add apps/arcs-evb/docs/09-memory-layout.md docs/plans/2026-04-02-tone-bin-update-design.md
git commit -m "docs: record tone update flash layout and recovery flow"
```
