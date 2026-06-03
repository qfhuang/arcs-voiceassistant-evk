/*
 * Copyright (c) 2023, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef APP_USB_CDC_H
#define APP_USB_CDC_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*app_usb_cdc_raw_cmd_handler_t)(const uint8_t *data, uint32_t len);

/**
 * @brief Initialize USB CDC audio streaming with protocol support
 * @return 0 on success, negative on error
 */
int app_usb_cdc_init(void);

/**
 * @brief Register a raw command handler for simple byte-oriented protocols.
 * @param handler Callback invoked from the CDC RX task
 * @return 0 on success
 */
int app_usb_cdc_register_raw_cmd_handler(app_usb_cdc_raw_cmd_handler_t handler);

/**
 * @brief Send raw bytes through the CDC interface.
 * @param data Buffer to send
 * @param len Buffer length
 * @return 0 on success, negative on error
 */
int app_usb_cdc_send_raw(const uint8_t *data, uint32_t len);

/**
 * @brief Write audio data to CDC interface using protocol
 * @param data Audio data buffer (PCM data)
 * @param len Audio data length
 * @return 0 on success, negative on error
 */
int app_usb_cdc_audio_write(uint8_t *data, uint32_t len);

/**
 * @brief Prepare the audio source before protocol audio transfer starts.
 *
 * The default weak implementation is a no-op. Apps can override it to reset
 * capture or algorithm state before the first transferred audio frame.
 *
 * @param wakeup_sensitivity Wakeup sensitivity level for this START_RECORD
 *                           command: 0=easy, 1=default, 2=hard.
 * @param fan_on Whether to apply the fan-on algorithm parameters.
 * @return 0 on success, negative on error
 */
int app_usb_cdc_audio_prepare_transfer(uint8_t wakeup_sensitivity, bool fan_on);

/**
 * @brief Send MD5 hash of recorded audio
 * @param md5 MD5 hash buffer (16 bytes)
 * @return 0 on success, negative on error
 */
int app_usb_cdc_send_md5(const uint8_t *md5);

/**
 * @brief Get current recording state
 * @return true if recording, false otherwise
 */
bool app_usb_cdc_is_recording(void);

/**
 * @brief Get total bytes sent
 * @return Total bytes of audio data sent
 */
uint32_t app_usb_cdc_get_total_bytes(void);

/**
 * @brief Get current sequence number
 * @return Current sequence number
 */
uint32_t app_usb_cdc_get_seq_num(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_USB_CDC_H */
