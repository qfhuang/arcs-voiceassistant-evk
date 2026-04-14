#ifndef __SCAN_XTTS_H__
#define __SCAN_XTTS_H__

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the XTTS (text-to-speech) module
 * @return 0 on success, negative on error
 */
int scan_xtts_init(void);

/**
 * @brief Synthesize text to speech and wait for completion
 * @param text Text string to synthesize
 * @param language Language type: 0=Chinese, 1=English
 * @return 0 on success, negative on error
 */
int scan_xtts_synthesize(const char *text, uint8_t language);

/**
 * @brief Abort ongoing TTS playback immediately
 */
void scan_xtts_abort(void);

/**
 * @brief Clean up XTTS module resources
 */
void scan_xtts_cleanup(void);

#ifdef __cplusplus
}
#endif

#endif /* __SCAN_XTTS_H__ */
