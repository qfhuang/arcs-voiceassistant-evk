#ifndef __SCAN_CV_H__
#define __SCAN_CV_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the CV (computer vision) module for scanning
 * @return 0 on success, negative on error
 */
int scan_cv_init(void);

/**
 * @brief Start camera capture and CV processing
 * @return 0 on success, negative on error
 */
int scan_cv_start_capture(void);

/**
 * @brief Check whether camera capture and CV processing are active
 * @return true if capture is active, false otherwise
 */
bool scan_cv_is_capturing(void);

/**
 * @brief Capture and send one frame to CV (non-blocking)
 * @return 0 on success, negative on error, 1 if no frame available
 */
int scan_cv_capture_one_frame(void);

/**
 * @brief Stop capture, send END frame, and wait for OCR result
 * @param timeout_ms Timeout in milliseconds to wait for OCR result
 * @return 0 on success (OCR result ready), negative on error/timeout
 */
int scan_cv_stop_capture(uint32_t timeout_ms);

/**
 * @brief Get the OCR result string
 * @return Pointer to OCR result string, or NULL if not ready
 */
const char *scan_cv_get_ocr_result(void);

/**
 * @brief Clean up CV module resources
 */
void scan_cv_cleanup(void);

/**
 * @brief Callback type for cutline image delivery
 * @param image_data Pointer to grayscale image data
 * @param width Image width in pixels
 * @param height Image height in pixels
 * @param user_data User-provided context pointer
 */
typedef void (*scan_cutline_image_cb_t)(const uint8_t *image_data, uint32_t width,
                                        uint32_t height, void *user_data);

/**
 * @brief Set cutline image callback
 *
 * When set, cutline images from AP will be delivered via this callback.
 * Set to NULL to disable cutline image delivery.
 *
 * @param cb Callback function (NULL to disable)
 * @param user_data User data passed to callback
 */
void scan_cv_set_cutline_cb(scan_cutline_image_cb_t cb, void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* __SCAN_CV_H__ */
