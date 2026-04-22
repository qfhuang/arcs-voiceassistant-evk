# PCM 流播放器使用说明

## 概述

本文档说明当前仓库里已经实现的 PCM 流式播放链路，重点包括：

- `PCM_STREAM` 播放器当前是如何工作的
- 现有 flash 验证通路该怎么使用
- 如何直接向播放器写入 PCM 数据
- 如何新增一个 `pcm_input_channel_t` 通道并接入 PCM 播放器

本文内容严格基于当前代码实现，不再描述已经移除的 BT/IIS 辅助通路。

## 整体组件

当前 PCM 播放链路可以分成 5 层。

### 1. `PCM_STREAM` 播放器 ID

`PCM_STREAM` 是定义在 `src/middleware/player/player_mgr.h` 里的内置播放器 ID。
它和 `CONTENT`、`TTS`、`LOCAL` 一样，由 `player_mgr` 统一管理。

只要你是通过 `player_mgr_*` 接口控制 PCM 流播放器，都应该使用这个 ID。

### 2. `pcm_stream_player`

`src/middleware/player/pcm_stream_player.c` 对底层 `lisa_player` 的流式能力做了一层封装，提供：

- `start(sample_rate)`：开始一段新的 PCM 流会话
- `write(data, size, timeout_ms)`：写入 PCM 字节流
- `finish()`：标记输入结束
- 基于焦点变化的暂停/恢复逻辑

当前实现的重要限制：

- 内部播放 URL 固定为 `stream://type=pcm`
- 输出格式固定为单声道、16-bit
- 采样率在 `start` 时由调用方传入

也就是说，`pcm_stream_player` 运行时最终消费的一定是 16-bit 单声道 PCM。
如果输入源是双声道，必须先在桥接层转换成单声道后再写进去。

### 3. `pcm_input_channel`

`src/middleware/audio/pcm_input_channel.h` 定义了统一的 PCM 输入通道抽象：

- `open`
- `start`
- `read_frame`
- `pause`
- `resume`
- `stop`
- `close`
- `get_format`
- `destroy`

这里就是“新增一个 PCM 数据源”的标准扩展点。

### 4. `pcm_channel_bridge`

`src/middleware/audio/pcm_channel_bridge.c` 负责把一个 `pcm_input_channel_t`
通道接到 `PCM_STREAM` 播放器上。

它的职责包括：

- 打开并启动输入通道
- 查询输入通道格式
- 在启动播放前校验输入格式是否合法
- 启动 worker 线程持续读帧
- 必要时把双声道转换为单声道
- 把数据转发给 `player_mgr_stream_write(...)`
- 在 `PCM_STREAM` 焦点变化时暂停/恢复输入源

当前 bridge 对输入格式的要求是：

- `bits_per_sample == 16`
- `channels == 1` 或 `channels == 2`

如果输入源上报的是双声道，bridge 会按照选定的策略转成单声道：

- `PCM_CHANNEL_BRIDGE_STEREO_LEFT`
- `PCM_CHANNEL_BRIDGE_STEREO_RIGHT`
- `PCM_CHANNEL_BRIDGE_STEREO_MIX`

### 5. `pcm_channel_service`

`src/middleware/audio/pcm_channel_service.c` 是 bridge 之上的单实例封装。

它当前提供：

- 通用启动入口 `pcm_channel_service_start_channel(...)`
- 一个现成的 flash 通路 `pcm_channel_service_start_flash(...)`
- `stop`、`pause`、`resume` 这几个给 `player_mgr` 使用的辅助接口

目前内置的便捷通路只剩 flash 一种。

## 当前支持的两种使用方式

### 方式 A：直接向 `PCM_STREAM` 写入 PCM 数据

如果你的业务已经自己持有 PCM 数据源，并且想自己控制写入节奏，那么可以直接使用
`player_mgr_stream_*` 这组接口。

对应接口位于 `src/middleware/player/player_mgr.h`：

- `player_mgr_stream_start(PCM_STREAM, sample_rate)`
- `player_mgr_stream_write(PCM_STREAM, data, size, timeout_ms)`
- `player_mgr_stream_finish(PCM_STREAM)`

典型调用顺序如下：

```c
int ret;

ret = player_mgr_stream_start(PCM_STREAM, 16000);
if (ret != 0) {
    return ret;
}

ret = player_mgr_stream_write(PCM_STREAM, pcm_data, pcm_size, 100);
if (ret < 0) {
    player_mgr_stop(PCM_STREAM);
    return ret;
}

ret = player_mgr_stream_finish(PCM_STREAM);
if (ret != 0) {
    player_mgr_stop(PCM_STREAM);
    return ret;
}
```

适合这种方式的场景：

- 不需要 `pcm_input_channel_t` 抽象
- 自己已经管理好了缓冲、时序和数据来源
- 希望完全掌控数据什么时候写入

### 方式 B：通过 `pcm_input_channel_t` + bridge/service 自动喂给播放器

如果你希望让一个“输入源对象”自动把 PCM 数据喂给播放器，那么应该走这条链路。

当前内置示例就是 flash 通道：

- `pcm_flash_channel_create(...)`
- `pcm_channel_service_start_flash(...)`

随后 bridge 会自动完成：

- 启动 `PCM_STREAM`
- 启动输入通道
- 持续读取通道帧数据
- 自动写入播放器

适合这种方式的场景：

- 希望把来源抽象成可复用通道
- 希望输入源自动跟随 `PCM_STREAM` 的 pause/resume
- 希望输入源在流结束时能够自己收尾

## 当前内置示例：Flash PCM 通路

flash 通道实现位于：

- `src/middleware/audio/pcm_flash_channel.h`
- `src/middleware/audio/pcm_flash_channel.c`

它的配置结构如下：

```c
typedef struct {
    uint32_t flash_addr;
    uint32_t data_size;
    uint32_t sample_rate;
    uint32_t frame_bytes;
    uint8_t channels;
    uint8_t bits_per_sample;
    bool loop;
} pcm_flash_channel_config_t;
```

对应 service 启动接口为：

```c
int pcm_channel_service_start_flash(const pcm_flash_channel_config_t *config,
                                    pcm_channel_bridge_event_cb_t cb,
                                    void *arg);
```

`pcmtest` 是当前推荐参考的使用示例：

- 文件：`src/shell/cmd/pcmtest.c`
- 命令：

```sh
pcmtest start [flash_addr] [data_size] [sample_rate] [frame_bytes] [loop]
```

示例：

```sh
pcmtest start 0x30C00000 445404 16000 320 1
```

这条链路实际做的事情是：

1. 创建一个 flash PCM 通道
2. 调用 `pcm_channel_service_start_flash(...)` 启动它
3. 由 bridge 持续拉取数据并喂给 `PCM_STREAM`

## 焦点、暂停与恢复语义

当前 PCM 路径的行为已经对齐到语音交互要求：

- 语音交互过程中，`PCM_STREAM` 不应恢复播放
- 语音交互结束后，如果 `PCM_STREAM` 在此之前被挂起，则应恢复播放

这套语义是播放器侧和输入源侧一起配合完成的：

- 播放器侧：`src/middleware/player/pcm_stream_player.c`
- 输入源侧：`src/middleware/audio/pcm_channel_bridge.c`

当前还有两个重要点：

- `player_mgr_pause(PCM_STREAM)` 会同时暂停：
  - `pcm_stream_player`
  - 当前由 `pcm_channel_service` 管理的输入源
- `player_mgr_resume(PCM_STREAM)` 会同时恢复这两部分

这部分同步逻辑是在 `src/middleware/player/player_mgr.c` 里完成的。

如果你走的是“方式 A”，也就是直接使用 `player_mgr_stream_*` 自己写数据，那么就不存在
额外的输入通道需要 pause/resume，此时只有播放器侧存在。

## Bridge 事件回调

bridge 运行时可以通过 `pcm_channel_bridge_event_cb_t` 上报事件。

当前支持的事件包括：

- `PCM_CHANNEL_BRIDGE_EVENT_PREEMPTED`
- `PCM_CHANNEL_BRIDGE_EVENT_RESUMED`
- `PCM_CHANNEL_BRIDGE_EVENT_STOPPED`
- `PCM_CHANNEL_BRIDGE_EVENT_ERROR`

这些事件适合用来做：

- 日志打印
- 测试命令反馈
- 输入源诊断
- 追踪播放为什么停止

`pcmtest` 就直接把这些事件打印出来了，是最直接的参考实现。

## 如何给 `PCM_STREAM` 新增一个通道

如果你想给 PCM 播放器新增一个输入源，推荐做法是：

- 新实现一个 `pcm_input_channel_t`
- 然后通过 `pcm_channel_service_start_channel(...)` 把它接进来

### 第 1 步：实现一个新的 `pcm_input_channel_t`

在 `src/middleware/audio/` 下新增一对文件，例如：

- `src/middleware/audio/pcm_custom_channel.h`
- `src/middleware/audio/pcm_custom_channel.c`

你的通道必须实现 `pcm_input_channel_ops_t` 里定义的那组接口。

下面是最小骨架：

```c
typedef struct {
    pcm_input_channel_t base;
    pcm_input_format_t format;
    bool started;
    bool paused;
    /* 你的私有字段 */
} pcm_custom_channel_t;

static int _pcm_custom_open(pcm_input_channel_t *channel)
{
    if (channel == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    channel->state = PCM_INPUT_CHANNEL_STATE_OPEN;
    return LISA_DEVICE_OK;
}

static int _pcm_custom_start(pcm_input_channel_t *channel)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    if (handle == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->started = true;
    handle->paused = false;
    channel->state = PCM_INPUT_CHANNEL_STATE_STARTED;
    return LISA_DEVICE_OK;
}

static int _pcm_custom_read_frame(pcm_input_channel_t *channel,
                                  pcm_input_frame_t *frame,
                                  uint32_t timeout_ms)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    (void)timeout_ms;

    if (handle == NULL || frame == NULL || handle->started == false) {
        return LISA_DEVICE_ERR_INVALID;
    }

    if (handle->paused) {
        return LISA_DEVICE_ERR_TIMEOUT;
    }

    /*
     * 在这里填充 frame->data 和 frame->size。
     * 返回值约定：
     * - LISA_DEVICE_OK：成功拿到一帧
     * - LISA_DEVICE_ERR_TIMEOUT：暂时没有帧
     * - LISA_DEVICE_ERR_NOT_READY：流已经结束
     */
    return LISA_DEVICE_OK;
}

static int _pcm_custom_pause(pcm_input_channel_t *channel)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    if (handle == NULL || handle->started == false) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->paused = true;
    return LISA_DEVICE_OK;
}

static int _pcm_custom_resume(pcm_input_channel_t *channel)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    if (handle == NULL || handle->started == false) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->paused = false;
    return LISA_DEVICE_OK;
}

static int _pcm_custom_stop(pcm_input_channel_t *channel)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    if (handle == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->started = false;
    handle->paused = false;
    channel->state = PCM_INPUT_CHANNEL_STATE_STOPPED;
    return LISA_DEVICE_OK;
}

static void _pcm_custom_close(pcm_input_channel_t *channel)
{
    if (channel != NULL) {
        channel->state = PCM_INPUT_CHANNEL_STATE_CLOSED;
    }
}

static int _pcm_custom_get_format(pcm_input_channel_t *channel,
                                  pcm_input_format_t *format)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    if (handle == NULL || format == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    memcpy(format, &handle->format, sizeof(*format));
    return LISA_DEVICE_OK;
}

static void _pcm_custom_destroy(pcm_input_channel_t *channel)
{
    pcm_custom_channel_t *handle = (pcm_custom_channel_t *)channel;

    if (handle == NULL) {
        return;
    }

    _pcm_custom_close(channel);
    lisa_mem_free(handle);
}
```

### 第 2 步：确保通道上报的格式满足 bridge 要求

当前 bridge 只接受：

- 16-bit PCM
- 1 声道或 2 声道

所以你的 `get_format(...)` 返回值必须满足：

```c
format.sample_rate > 0
format.channels == 1 || format.channels == 2
format.bits_per_sample == 16
```

如果你的源是双声道，bridge 可以负责折叠成单声道：

- 左声道
- 右声道
- 左右混合

如果你的源不是 16-bit，那么应该在 channel 内部先完成转换，再把结果作为标准 PCM 输出。

### 第 3 步：决定输入是单声道还是双声道

因为 `pcm_stream_player` 当前内部最终播放的是单声道 16-bit，所以双声道输入虽然可以在 bridge 入口被接受，但最终仍会被 bridge 转为单声道后再写入 `PCM_STREAM`。

启动时需要给 bridge 选定一个声道策略：

```c
PCM_CHANNEL_BRIDGE_STEREO_LEFT
PCM_CHANNEL_BRIDGE_STEREO_RIGHT
PCM_CHANNEL_BRIDGE_STEREO_MIX
```

### 第 4 步：通过通用 service 接口启动新通道

你不一定要马上扩展 `pcm_channel_service` 的专用封装。最简单的办法是直接用通用接口：

```c
pcm_input_channel_t *channel;
int ret;

channel = pcm_custom_channel_create(&config);
if (channel == NULL) {
    return -1;
}

ret = pcm_channel_service_start_channel(channel,
                                        PCM_CHANNEL_BRIDGE_STEREO_LEFT,
                                        100,
                                        my_bridge_event_cb,
                                        my_arg);
if (ret != 0) {
    return ret;
}
```

所有权注意事项：

- 一旦调用了 `pcm_channel_service_start_channel(...)`，就不要再由调用方自己销毁这个 channel
- service 会接管这个 channel 的生命周期
- 如果启动失败，service 也会负责销毁它
- 后续调用 `pcm_channel_service_stop()` 时，当前活跃通道也会被释放

### 第 5 步：只有在通道会被反复复用时，再补专用封装

如果这个新通路以后会频繁使用，那么可以像 flash 一样，再补一个便捷接口，例如：

```c
int pcm_channel_service_start_custom(const pcm_custom_channel_config_t *config,
                                     pcm_channel_bridge_event_cb_t cb,
                                     void *arg);
```

这个便捷接口通常只做三件事：

1. 创建 channel
2. 选择声道策略
3. 调用 `pcm_channel_service_start_channel(...)`

这样业务层调用会更短，但底层 bridge/service 的接入契约不用改。

## 新增通道时建议逐项确认

新增一个 channel 后，建议至少验证以下几点：

- `get_format` 返回的格式是合法的
- `read_frame` 在暂时无数据时返回 `LISA_DEVICE_ERR_TIMEOUT`
- `read_frame` 在流结束时返回 `LISA_DEVICE_ERR_NOT_READY`
- `pause` 后确实停止产出数据，或者至少让数据可被忽略
- `resume` 后可以继续正常产出
- `stop` 后资源状态可复用，或者至少能够被安全关闭
- 当 `AIP`、`TTS`、`LOCAL` 抢占 `PCM_STREAM` 时，这个输入源能正确暂停和恢复

## 当前最值得参考的文件

如果你要扩展 PCM 路径，优先参考下面这些文件：

- `src/middleware/player/pcm_stream_player.c`
- `src/middleware/audio/pcm_input_channel.h`
- `src/middleware/audio/pcm_channel_bridge.c`
- `src/middleware/audio/pcm_channel_service.c`
- `src/middleware/audio/pcm_flash_channel.c`
- `src/shell/cmd/pcmtest.c`

## 总结

当前 PCM 播放链路是：

1. 输入通道提供 PCM 帧
2. `pcm_channel_bridge` 读取并在必要时做格式转换
3. bridge 把数据写入 `PCM_STREAM`
4. `pcm_stream_player` 通过 `lisa_player` 播放

如果要新增一个输入源，正确实现 `pcm_input_channel_t`，然后通过
`pcm_channel_service_start_channel(...)` 接入，就是当前架构下的标准扩展方式。
