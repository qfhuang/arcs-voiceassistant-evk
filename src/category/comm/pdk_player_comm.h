#ifndef __VOICE_PLAYER_COMM_H__
#define __VOICE_PLAYER_COMM_H__

/**
 * @file voice_player_comm.h
 * @brief PDK 通用播放器框架 - 品类通用播放器接口
 *
 * 历史说明：虽然使用 voice_player_* 命名（历史原因），但这是通用的播放器框架，
 * 适用于所有需要音频播放功能的应用（语音助手、扫描笔、电动车等）。
 *
 * 功能：
 * - 提示音播放
 * - TTS 播放
 * - 音乐播放列表
 * - 音量控制
 */

#include <stdint.h>
#include "pdk_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 播放列表最大长度
 */
#define MAX_PLAYLIST_SIZE 100

/**
 * @brief 播放器命令类型
 */
typedef enum {
    PLAYER_CMD_PLAY_TONE,      // 播放提示音 (tone_id)
    PLAYER_CMD_PLAY_TTS,       // 播放 TTS (url 字符串)
    PLAYER_CMD_PLAY_ARRAY,     // 播放列表 (动态分配的 items 指针)
    PLAYER_CMD_MUSIC_RESUME,
    PLAYER_CMD_MUSIC_PAUSE,
    PLAYER_CMD_MUSIC_NEXT,
    PLAYER_CMD_MUSIC_PREV,
    PLAYER_CMD_MUSIC_REPLAY,
    PLAYER_CMD_STOP_TONE,
    PLAYER_CMD_STOP_TTS,
    PLAYER_CMD_STOP_MUSIC,
    PLAYER_CMD_SET_VOLUME,     // 设置音量
} player_cmd_type_t;

/**
 * @brief 播放器命令结构体，通过队列传递给播放任务
 */
typedef struct {
    player_cmd_type_t cmd;
    union {
        int tone_id;
        char tts_url[256];
        struct {
            struct pdk_msg_audio_item *items; // 动态分配，task 中释放
            int count;
        } playlist;
        int volume;
    };
} player_cmd_t;

/**
 * @brief 向播放器任务发送命令（非阻塞）
 * @param cmd 命令指针
 * @return 0 成功入队, -1 队列满或失败
 */
int pdk_player_send_cmd(const player_cmd_t *cmd);

/**
 * @brief 初始化播放器平台（通用播放器，适用于所有应用）
 * @return 0 成功, 其他失败
 */
int pdk_player_platform_init(void);

/**
 * @brief 播放音频数组（播放列表）
 * @param items 音频项数组
 * @param count 数组长度
 * @return 0 成功, 其他失败
 */
int pdk_player_play_array(const struct pdk_msg_audio_item *items, int count);

/**
 * @brief 停止所有本地播放器输出（提示音/TTS/音乐）
 * @return 0 成功, 其他失败
 */
int pdk_player_stop_all(void);

/**
 * @brief 播放下一首
 * @return 0 成功, 其他失败
 */
int pdk_player_play_next(void);

/**
 * @brief 播放上一首
 * @return 0 成功, 其他失败
 */
int pdk_player_play_prev(void);

/**
 * @brief 重新播放当前歌曲
 * @return 0 成功, 其他失败
 */
int pdk_player_replay_current(void);

/**
 * @brief 设置系统音量（设置所有已创建播放器的音量）
 * @param volume 音量值 (0-100)
 * @return 0 成功, 其他失败
 */
int pdk_player_set_system_volume(int volume);

/**
 * @brief 获取系统音量
 * @return 音量值 (0-100), 失败返回 -1
 */
int pdk_player_get_system_volume(void);

/**
 * @brief 播放列表项
 */
typedef struct {
    union {
        char id[32];
        char url[512];
    };
    char name[64];
    uint8_t playable;
} playlist_item_t;

/**
 * @brief 获取当前播放项
 * @param item 输出参数，当前播放项
 * @return 0 成功, -1 无当前播放项
 */
int pdk_player_current_play_item_get(playlist_item_t *item);

#ifdef __cplusplus
}
#endif

#endif /* __VOICE_PLAYER_COMM_H__ */
