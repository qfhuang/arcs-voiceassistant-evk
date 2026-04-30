#ifndef __SCAN_TRANSLATION_H__
#define __SCAN_TRANSLATION_H__

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the translation module
 * @return 0 on success, negative on error
 */
int scan_translation_init(void);

/**
 * @brief Translate text and wait for result
 * @param text Text string to translate
 * @param language Source language: 0=Chinese, 1=English
 * @return 0 on success, negative on error
 */
int scan_translation_translate(const char *text, uint8_t language);

/**
 * @brief Get the translation result string
 * @return Pointer to result string, or NULL if not ready
 */
const char *scan_translation_get_result(void);

/**
 * @brief Clean up translation module resources
 */
void scan_translation_cleanup(void);

#ifdef __cplusplus
}
#endif

#endif /* __SCAN_TRANSLATION_H__ */
