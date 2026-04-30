/*************************************************
 * MIC Checker - Factory test tool for microphone validation
 * Public API remains unchanged from original implementation
 *************************************************/
#ifndef _MIC_CHECKER_H_
#define _MIC_CHECKER_H_

#include "pcm_analysis.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct{
	int channels;
	int sample_bits;
	int sample_rate;
}MICChecker_cfg_t;

typedef struct{
	obj_checker_t checker;
	MICChecker_cfg_t cfg;
}MICChecker_handle_t;

/**
 * @brief Create a MICChecker instance
 *
 * Requires externally allocated memory of size sizeof(MICChecker_handle_t).
 * Call this during initialization.
 *
 * @param mem[IN] Memory block for MICChecker_handle_t initialization
 * @param cfg[IN] Audio format of the test audio
 *
 * @return MICChecker_handle_t pointer on success; NULL on failure
 */
extern MICChecker_handle_t* MICChecker_create(void* mem,MICChecker_cfg_t* cfg);

/**
 * @brief Write audio stream data
 *
 * Stream MIC captured audio data. When enough samples are collected,
 * returns 0 to indicate results can be retrieved.
 *
 * @param handle MICChecker_handle_t object pointer
 * @param data Audio data to analyze
 * @param len Length of audio data in bytes
 *
 * @return 0: enough data, can get result; >0: need more data; <0: error
 */
extern int MICChecker_write(MICChecker_handle_t* handle,void* data,int len);

/**
 * @brief Get analysis result
 *
 * @param handle MICChecker_handle_t object pointer
 *
 * @return 0: MIC check passed; other: MIC check failed (error bit flags)
 */
extern int MICChecker_get_result(MICChecker_handle_t* handle);

/**
 * @brief Clean up checker state and free resources
 *
 * @param handle MICChecker_handle_t object pointer
 *
 * @return 0: success; other: failure
 */
extern int MICChecker_clean(MICChecker_handle_t *handle);

/**
 * @brief Cross-check multiple microphones
 *
 * Compare average sound pressure level between microphones.
 * Must be called AFTER MICChecker_get_result() on each handle.
 *
 * @param handles Array of MICChecker_handle_t pointers
 * @param count Number of handles (>= 2)
 *
 * @return 0: cross-check passed; other: error bit flags (REF_ERROR_BITS)
 */
extern int MICChecker_cross_check(MICChecker_handle_t *handles[], int count);

#ifdef __cplusplus
}
#endif
#endif
