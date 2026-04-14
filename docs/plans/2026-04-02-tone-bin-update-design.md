# tone.bin 运行时更新设计

## 背景

当前提示音通过 `app_tone_init()` 解析 `tone.bin`，播放时继续直接引用 flash 中的音频数据地址，而不是把音频实体搬到 RAM。现有实现见 `src/middleware/tone/app_tone.c` 和 `src/system/platform.c`。这意味着：

- 只要正式提示音区域正在被擦写，就不能再安全播放旧提示音。
- 原地覆盖 `tone.bin` 时，一旦掉电，正式区可能处于半擦写、半写入状态。
- 由于设备没有足够空间做 A/B 双正式槽，只能使用一个正式区和一个下载临时区。

本设计采用“临时区下载校验 + 正式区全量回拷 + 掉电后基于 hash 重新判定并恢复”的方案。

## 目标

- 支持从云端下载新 `tone.bin` 到临时分区，再替换正式提示音分区。
- 更新期间不依赖 A/B 双槽，也不要求临时区切成长期活动区。
- 拷贝过程中掉电后，设备重启可以自动判断是否已经完成更新，或利用临时区重新完成拷贝。
- 正式区只有在整包写入且最终校验成功后，才被视为有效新版本。

## 非目标

- 不做 A/B 双正式分区。
- 不做“按偏移断点续拷”；恢复时直接从临时区重新全量拷贝。
- 不支持在提示音更新过程中继续播放提示音；更新窗口内默认无其他业务占用。
- 不直接修改 ROMFS 内部单文件结构；如果当前 `tone.bin` 仍放在 ROMFS 中，仅保留其作为工厂兜底源，不作为运行时可写正式区。

## 前提约束

### 存储布局

需要至少三块逻辑区域：

- `tone_active`：正式提示音原始分区，供运行时加载
- `tone_temp`：下载临时分区，仅在更新窗口保留新包
- `KV`：持久化更新状态、目标 hash、临时包信息

推荐额外保留工厂 ROMFS 中的 `tone.bin` 作为最后兜底，但不参与运行时回写。

### 业务约束

- 下载和拷贝提示音时，系统进入“更新窗口”，不再接收新的 tone 播放请求。
- 临时分区在 `tone.update.meta.state != IDLE` 时不能被其他业务复用。
- 重启恢复逻辑必须早于 `app_tone_init()` 执行，否则系统可能先加载损坏的正式区。

## 核心方案

### 总体流程

1. 云端下发新 `tone.bin` 的目标 `size` 与 `sha256`
2. 设备将新文件完整下载到 `tone_temp`
3. 对 `tone_temp` 做整包 hash 校验和 `tone.bin` 格式校验
4. 校验通过后，把目标信息和临时区信息落到 KV
5. 擦除 `tone_active`，按擦除粒度从 `tone_temp` 全量拷贝到 `tone_active`
6. 对 `tone_active` 重新计算整包 hash
7. 若与目标 hash 一致，则清理更新状态并切换为新正式包
8. 若拷贝中掉电，则重启后根据 KV 状态、正式区 hash、临时区 hash 决定收尾成功、重新拷贝或重新下载

### 为什么不做“续拷”

本设计故意不记录“已拷贝到哪个偏移”，原因是：

- 正式区已经被判定为不可信时，重新全量覆盖最容易保证一致性
- 不需要维护 sector 级 bitmap 或 copy offset，KV 写放大更小
- 恢复逻辑只需要三步判断：正式区是否已正确、临时区是否仍完整、否则重新下载

这比“断点续拷 + 进度校验”更容易验证，也更适合掉电恢复。

## 元数据设计

建议只用一个 blob 键，例如 `tone.update.meta`，避免多个 KV 键在掉电时相互不一致。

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
```

### 字段说明

- `state`：当前更新阶段
- `target_size` / `target_sha256`：云端期望的新包信息
- `temp_valid` / `temp_sha256`：临时区是否已完整且可恢复
- `active_addr` / `temp_addr`：避免地址写死在多处逻辑中
- `crc32`：用于先校验元数据本身，防止读出脏 KV

## 状态机

### `IDLE`

- 无更新进行中
- 正式区被视为当前可信版本
- 临时区可被下一次更新复用

### `DOWNLOADING`

- 已开始下载，但临时区尚未被标记为完整
- 此时掉电后，临时区直接视为不可信，走重新下载

### `TEMP_READY`

- 临时区下载、hash 校验、格式校验均完成
- 还未开始破坏性擦写正式区，或正式区状态未知
- 掉电后优先检查正式区 hash；如果未完成，再检查临时区是否可用于重拷

### `COPYING`

- 正在从临时区向正式区回拷
- 正式区此时不可被当作可信源
- 掉电后恢复时，若正式区 hash 未达标，则直接从临时区重新全量拷贝

### `VERIFYING`

- 正式区已经写完，正在做最终整包校验
- 掉电后仍按“先看正式区 hash，再看临时区”的逻辑恢复

## 下载与校验流程

### 下载阶段

1. 写 KV：`state = DOWNLOADING`
2. 擦除 `tone_temp`
3. 分块下载写入 `tone_temp`
4. 每块写入后做读回校验
5. 下载完成后计算 `tone_temp` 的整包 `sha256`
6. 调用本地 `tone.bin` 格式校验逻辑
7. 写 KV：
   - `state = TEMP_READY`
   - `temp_valid = 1`
   - `temp_size = target_size`
   - `temp_sha256 = target_sha256`

### `tone.bin` 格式校验要求

当前 `src/middleware/tone/app_tone.c` 对输入边界保护不足，因此更新流程中必须增加显式校验：

- `total_cnt` 必须大于 0，且小于配置上限
- 长度表占用空间不能超过文件大小
- 所有 `tone_len` 累加后的最终结尾不能超过 `target_size`
- 任一 tone 的起止地址都不得越出正式区映射范围

只有 hash 正确且格式合法，临时区才允许进入 `TEMP_READY`。

## 正式区回拷策略

### 拷贝粒度

推荐按 flash 擦除粒度循环处理，而不是先整包擦除、再整包写入：

1. 从 `tone_temp + offset` 读一个擦除块到 RAM buffer
2. 擦除 `tone_active + offset`
3. 写入该块数据
4. 读回正式区同一块并比较
5. 成功后处理下一块

这样即使中途失败，也能明确知道正式区整体不可信，并且不会误以为拷贝已经完整完成。

### 为什么不记录 copy offset

不记录 offset 的恢复行为如下：

- 重启后若正式区 hash 已等于目标 hash，说明实际上已经成功，直接收尾
- 否则只要临时区仍完整，就从头重新全量拷贝

这能避免“已拷贝一半但 offset 元数据还没同步”的歧义。

## 掉电恢复设计

恢复逻辑应在系统准备加载提示音之前执行，例如放在 `src/system/platform.c` 的提示音初始化前。

### 恢复判定顺序

1. 读取并校验 `tone.update.meta`
2. 若元数据无效：
   - 直接尝试加载正式区
   - 正式区失败时再回退工厂 ROMFS
3. 若 `state == IDLE`：
   - 直接使用正式区
4. 若 `state != IDLE`：
   - 先计算正式区 hash
   - 若正式区 hash 已等于 `target_sha256`，说明更新其实已经完成，只是来不及清状态：
     - 清 KV 状态为 `IDLE`
     - 正式区作为当前新版本
   - 若正式区 hash 不匹配：
     - 校验临时区是否存在且 `sha256 == temp_sha256`
     - 若临时区有效，则重新执行“从头回拷正式区”
     - 若临时区无效，则清状态并重新进入下载流程

### 典型掉电场景

#### 在 `DOWNLOADING` 掉电

- 临时区不保证完整
- 启动后直接判失败并重新下载

#### 在 `TEMP_READY` 掉电

- 正式区可能仍是旧版本，也可能刚开始改
- 启动后先以正式区 hash 为准
- 不匹配则检查临时区；临时区完整时从头重拷

#### 在 `COPYING` 或 `VERIFYING` 掉电

- 正式区先视为不可信
- 启动时先重新算正式区 hash
- 如果已经匹配目标 hash，则直接收尾成功
- 否则依赖临时区重新全量拷贝

## 运行时加载策略

### 正常启动

正常情况下系统应优先从 `tone_active` 加载提示音，不再把运行时可更新资源绑定到 ROMFS 固定偏移。

### 兜底逻辑

如果以下任一条件不满足，则回退到工厂 ROMFS：

- `tone.update.meta` 无效
- 正式区 hash / 格式校验失败
- `app_tone_init(active_addr)` 返回失败

这保证设备即使在更新流程彻底失败时，仍可使用出厂提示音工作。

## 与现有代码的集成点

### `src/middleware/tone/app_tone.c`

- 增加独立的 `tone.bin` 头部合法性校验函数
- `app_tone_init()` 在解析前先检查地址范围和文件结构
- `app_tone_reload()` 不再无条件回退固定默认地址，而是交由上层决定回退源

### `src/middleware/tone/app_tone.h`

- 增加地址/大小感知的校验接口声明
- 补充更新模块需要的对外 API

### `src/middleware/tone/tone_update.c` / `tone_update.h`

- 新增更新状态管理、KV 持久化、hash 校验、flash 拷贝与恢复入口

### `src/system/platform.c`

- 在提示音初始化前调用恢复逻辑
- 正常路径优先加载 `tone_active`
- 正式区失败时再回退 ROMFS 工厂包

### `src/category/comm/pdk_player_comm.c`

- 在更新窗口屏蔽新的 `PLAYER_CMD_PLAY_TONE`
- 拷贝前确保停止 tone 播放，避免旧 flash 地址继续被引用

### `src/middleware/tone/Kconfig`

- 增加活动区、临时区地址与大小配置
- 增加是否启用运行时更新及恢复校验的配置项

## 可靠性要求

- 所有写 flash 的步骤都要在破坏性操作前先写状态，再擦除
- 每次写完 sector 都做读回校验
- 长时间拷贝过程中需要喂狗
- 只在最终整包 hash 与目标 hash 一致时才宣布更新成功
- 成功前不得清除临时区有效标记

## 安全性建议

当前方案至少要求云端下发可信的 `sha256` 和 `size`。如果云端链路并非完全可信，建议在后续版本中增加：

- manifest 签名校验
- `tone.bin` 版本号与回滚保护
- 针对关键 tone id 的业务级自检

这些属于增强项，不是本轮方案的最小必需集。

## 测试与验收

### 功能验证

- 下载有效新包并成功替换正式区
- 重启后仍能从正式区正常加载并播放
- 正式区 hash 与目标 hash 一致

### 异常验证

- 下载完成但未开始拷贝时掉电
- 拷贝前 10% / 50% / 90% 时掉电
- 最终校验前掉电
- 临时区被清空或损坏后的恢复行为
- 临时区 hash 正确但文件格式非法

### 回归验证

- 工厂 ROMFS 兜底路径仍可工作
- 正常提示音播放路径不因更新锁死
- 未开启更新时，系统启动时序与现状保持兼容

## 最终结论

在“只有一个正式区和一个临时区”的约束下，最安全且实现复杂度可控的方案是：

- 下载到临时区并完整校验
- 将目标 hash、大小和更新状态持久化到 KV
- 以正式区 hash 为最终真相，不依赖 copy offset
- 掉电恢复时优先判断正式区是否已成功，再决定是否用临时区重新全量拷贝

该方案不需要 A/B 双槽，也能保证正式区不会在未完成最终校验前被误判为有效新版本。
