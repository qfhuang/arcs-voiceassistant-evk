/**
 * @file qrcode_manager.h
 * @brief QR code manager for handling cloud-delivered QR codes
 * @date 2025-11-03
 */

#ifndef __QRCODE_MANAGER_H__
#define __QRCODE_MANAGER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

/* QR code image dimensions: 168x168 pixels, RGB565 format */
#define QR_IMAGE_WIDTH (168)
#define QR_IMAGE_HEIGHT (168)
#define QR_IMAGE_SIZE (QR_IMAGE_WIDTH * QR_IMAGE_HEIGHT * 2)  /* 2 bytes per pixel for RGB565 */

/* QR code status */
typedef enum {
    QR_STATUS_OFFLINE = 0,      /* 未联网 */
    QR_STATUS_NORMAL = 1,       /* 联网正常 */
    QR_STATUS_OUT_OF_LIMIT = 2, /* 额度用完 */
} qrcode_status_e;

/**
 * @brief Initialize QR code manager
 */
void qrcode_manager_init(void);

/**
 * @brief Download QR code image from URL and save to PSRAM
 * @param url QR code image URL
 * @return true if success, false if failed
 */
bool qrcode_manager_download_image(const char *url);

/**
 * @brief Get QR code image data from PSRAM
 * @param size pointer to store image size (in bytes)
 * @return image data pointer (RGB565 format), or NULL if not available
 */
const uint16_t *qrcode_manager_get_image(uint32_t *size);

/**
 * @brief Check if QR code image is available
 * @return true if image is available, false otherwise
 */
bool qrcode_manager_has_image(void);

/**
 * @brief Clear saved QR code image
 */
void qrcode_manager_clear_image(void);

/**
 * @brief Get QR code status
 * @return current QR code status
 */
qrcode_status_e qrcode_manager_get_status(void);

/**
 * @brief Set QR code status
 * @param status new status
 */
void qrcode_manager_set_status(qrcode_status_e status);

/**
 * @brief Get error message for current status
 * @return error message string (or NULL if no error)
 */
const char *qrcode_manager_get_error_message(void);

/**
 * @brief Set error message
 * @param message error message (will be copied)
 */
void qrcode_manager_set_error_message(const char *message);

#ifdef __cplusplus
}
#endif

#endif /* __QRCODE_MANAGER_H__ */
