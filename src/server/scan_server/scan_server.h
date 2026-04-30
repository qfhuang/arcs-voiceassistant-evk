#ifndef __SCAN_SERVER_H__
#define __SCAN_SERVER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* Callback type is defined in scan_cv.h */
#include "scan_cv.h"

/**
 * @brief 注册/注销切行图片回调
 *
 * 注册后，扫描完成时会通过回调返回切行图片，并跳过 OCR/TTS/翻译流程。
 * 传入 NULL 注销回调，恢复正常扫描流程。
 *
 * @param cb         切行图片回调，NULL 表示注销
 * @param user_data  传递给回调的用户数据
 */
void scan_server_set_cutline_cb(scan_cutline_image_cb_t cb, void *user_data);

/**
 * @brief 初始化 scan_server
 * @return 0 成功, 其他失败
 */
int scan_server_init(void);

/**
 * @brief 设置多行扫描超时时间
 * @param timeout_ms 超时时间（毫秒），0 表示禁用多行等待
 */
void scan_server_set_multiline_timeout(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* __SCAN_SERVER_H__ */
