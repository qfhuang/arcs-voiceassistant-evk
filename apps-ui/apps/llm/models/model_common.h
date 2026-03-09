#ifndef __MODEL_COMMON_H__
#define __MODEL_COMMON_H__

#include <stdint.h>

/**
 * @brief Get current volume level
 * @return Volume level (0-100)
 */
uint8_t model_common_volume_get(void);

/**
 * @brief Set volume level
 * @param volume Volume level (0-100)
 * @return 0 on success, -1 on error
 */
int model_common_volume_set(uint8_t volume);

/**
 * @brief 设置音量（不写入flash，仅调节播放器音量）
 * @param volume Volume level (0-100)
 * @return 0 on success, -1 on error
 */
int model_common_volume_set_no_save(uint8_t volume);

/**
 * @brief 将当前音量保存到flash
 * @return 0 on success, -1 on error
 */
int model_common_volume_save(void);

/**
 * @brief Get current brightness level
 * @return Brightness level (0-100)
 */
uint8_t model_common_brightness_get(void);

/**
 * @brief Set brightness level
 * @param brightness Brightness level (0-100)
 * @return 0 on success, -1 on error
 */
int model_common_brightness_set(uint8_t brightness);

/**
 * @brief 设置亮度（不写入flash，仅调节屏幕亮度）
 * @param brightness Brightness level (0-100)
 * @return 0 on success, -1 on error
 */
int model_common_brightness_set_no_save(uint8_t brightness);

/**
 * @brief 将当前亮度保存到flash
 * @return 0 on success, -1 on error
 */
int model_common_brightness_save(void);

/**
 * @brief Initialize common model
 * @return 0 on success, -1 on error
 */
int model_common_init(void);

/**
 * @brief Synchronize current state from system services
 * @return 0 on success, -1 if unavailable
 */
int model_common_sync_from_system(void);

#endif
