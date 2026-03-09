#ifndef __VOICE_PLAYER_COMM_H__
#define __VOICE_PLAYER_COMM_H__

#include <stdint.h>
#include <stdbool.h>
#include "voice_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化语音播放器平台
 * @return 0 成功, 其他失败
 */
int voice_player_platform_init(void);

/**
 * @brief 播放音频数组（播放列表）
 * @param items 音频项数组
 * @param count 数组长度
 * @return 0 成功, 其他失败
 */
int voice_player_play_array(const struct voice_msg_audio_item *items, int count);

/**
 * @brief 播放下一首
 * @return 0 成功, 其他失败
 */
int voice_player_play_next(void);

/**
 * @brief 播放上一首
 * @return 0 成功, 其他失败
 */
int voice_player_play_prev(void);

/**
 * @brief 重新播放当前歌曲
 * @return 0 成功, 其他失败
 */
int voice_player_replay_current(void);

/**
 * @brief 设置系统音量（设置所有已创建播放器的音量）
 * @param volume 音量值 (0-100)
 * @return 0 成功, 其他失败
 */
int voice_player_set_system_volume(int volume);

/**
 * @brief 设置系统音量（不写入flash，仅调节播放器音量）
 * @param volume 音量值 (0-100)
 * @return 0 成功, 其他失败
 */
int voice_player_set_system_volume_no_save(int volume);

/**
 * @brief 将当前系统音量保存到flash
 * @return 0 成功, 其他失败
 */
int voice_player_save_system_volume(void);

/**
 * @brief 获取系统音量
 * @return 音量值 (0-100), 失败返回 -1
 */
int voice_player_get_system_volume(void);

/**
 * @brief 设置是否预期TTS播放
 * @param expected true表示session进行中可能有TTS，false表示session结束不再等待TTS
 */
void voice_player_set_tts_expected(bool expected);

/**
 * @brief 设置用户是否主动暂停/停止了音乐
 * @param paused true表示用户主动暂停/停止，false表示清除标志
 * @note 用户通过MCP/语音命令暂停或退出播放时设置为true，播放新音乐或恢复时清除
 */
void voice_player_set_music_user_paused(bool paused);

#ifdef __cplusplus
}
#endif

#endif /* __VOICE_PLAYER_COMM_H__ */
