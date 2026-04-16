# PDK 播放器框架说明

## 概述

PDK 播放器框架提供了通用的音频播放功能，适用于所有需要音频播放的应用。

> **历史命名说明**：虽然 API 使用 `pdk_player_*` 前缀（历史原因），但这是**通用的播放器框架**，不仅限于语音应用。扫描笔、电动车等应用都可以使用这些 API 进行音频播放。

## 核心功能

### 1. 提示音播放

播放预定义的提示音（tone）：

```c
player_cmd_t cmd = {
    .cmd = PLAYER_CMD_PLAY_TONE,
    .tone_id = TONE_POWER_ON
};
pdk_player_send_cmd(&cmd);
```

### 2. TTS 播放

播放文本转语音（Text-to-Speech）：

```c
player_cmd_t cmd = {
    .cmd = PLAYER_CMD_PLAY_TTS
};
strncpy(cmd.tts_url, "http://example.com/tts.mp3", sizeof(cmd.tts_url));
pdk_player_send_cmd(&cmd);
```

### 3. 音乐播放列表

播放音频列表：

```c
struct voice_msg_audio_item items[] = {
    {.playable = 1, .id = "001", .name = "Song 1"},
    {.playable = 1, .id = "002", .name = "Song 2"}
};
pdk_player_play_array(items, 2);
```

### 4. 播放控制

```c
// 暂停
player_cmd_t cmd = {.cmd = PLAYER_CMD_MUSIC_PAUSE};
pdk_player_send_cmd(&cmd);

// 继续播放
cmd.cmd = PLAYER_CMD_MUSIC_RESUME;
pdk_player_send_cmd(&cmd);

// 下一首
pdk_player_play_next();

// 上一首
pdk_player_play_prev();

// 重播当前
pdk_player_replay_current();
```

### 5. 音量控制

```c
// 设置音量（0-100）
pdk_player_set_system_volume(50);

// 获取当前音量
int volume = pdk_player_get_system_volume();
```

## API 参考

### 初始化

```c
int pdk_player_platform_init(void);
```

初始化播放器平台，在应用启动时调用。

### 发送播放命令

```c
int pdk_player_send_cmd(const player_cmd_t *cmd);
```

向播放器任务发送命令（非阻塞）。

**参数：**
- `cmd` - 播放器命令结构体指针

**返回值：**
- `0` - 成功入队
- `-1` - 队列满或失败

### 播放命令类型

```c
typedef enum {
    PLAYER_CMD_PLAY_TONE,      // 播放提示音
    PLAYER_CMD_PLAY_TTS,       // 播放 TTS
    PLAYER_CMD_PLAY_ARRAY,     // 播放列表
    PLAYER_CMD_MUSIC_RESUME,   // 继续播放
    PLAYER_CMD_MUSIC_PAUSE,    // 暂停
    PLAYER_CMD_MUSIC_NEXT,     // 下一首
    PLAYER_CMD_MUSIC_PREV,     // 上一首
    PLAYER_CMD_MUSIC_REPLAY,   // 重播
    PLAYER_CMD_STOP_TTS,       // 停止 TTS
    PLAYER_CMD_STOP_MUSIC,     // 停止音乐
    PLAYER_CMD_SET_VOLUME,     // 设置音量
} player_cmd_type_t;
```

## 使用场景

### 语音助手应用

- TTS 播放：播放语音助手的回复
- 提示音：播放唤醒提示音、操作反馈音
- 音乐播放：播放用户请求的音乐

### 扫描笔应用

- 提示音：扫描成功/失败提示音
- TTS 播放：播放扫描结果的语音朗读
- 音量控制：调整提示音音量

### 电动车应用

- 提示音：启动、转向、报警提示音
- TTS 播放：语音导航、语音提醒
- 音量控制：根据环境调整音量

## 架构说明

播放器框架采用命令队列模式：

```
应用层
  ↓ pdk_player_send_cmd()
命令队列
  ↓
播放器任务
  ↓
底层播放器（lisa_player）
  ↓
音频输出
```

### 品类适配

不同品类可以实现自己的播放器逻辑：

- `src/category/comm/pdk_player_comm.c` - 通用播放器框架
- `src/category/evb/pdk_player.c` - EVB 品类实现
- `src/category/yuba/pdk_player.c` - YUBA 品类实现
- `src/category/ebike/pdk_player.c` - 电动车品类实现

## 消息事件

播放器会发布以下消息事件：

```c
PDK_MSG_PLAYER_TTS_PLAYING  // TTS 播放中
PDK_MSG_PLAYER_TTS_PAUSED   // TTS 暂停
PDK_MSG_PLAYER_TTS_STOPED   // TTS 停止
```

订阅这些事件以响应播放状态变化：

```c
static void on_player_state(void *unused, uint32_t msg_id,
                             void *data, uint32_t len, void *user_data) {
    if (msg_id == PDK_MSG_PLAYER_TTS_PLAYING) {
        LOGI("TTS started playing");
    }
}

pdk_msg_sub(PDK_MSG_PLAYER_TTS_PLAYING, on_player_state, NULL);
```

## 配置

通过 Kconfig 启用播放器功能：

```ini
# 启用播放器
CONFIG_PLAYER=y

# 启用提示音
CONFIG_TONE=y

# 启用 ACMF 音频框架
CONFIG_ACMF=y
```

## 注意事项

1. **线程安全**：`pdk_player_send_cmd()` 是线程安全的，可以从任何线程调用
2. **内存管理**：播放列表的内存由播放器任务负责释放
3. **音量范围**：音量值范围为 0-100
4. **命令队列**：命令队列有大小限制，如果队列满会返回失败

## 扩展阅读

- [PDK 消息框架文档](message-framework.md)
- [ACMF 音频框架文档](../../docs/superpowers/specs/2026-03-27-acmf-refactor-design.md)
- [品类适配指南](../category-adaptation.md)
