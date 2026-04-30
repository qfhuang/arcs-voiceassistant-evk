/*************************************************
 * Audio analysis module based on AudioCheck
 * Replaces original two-mic-checker FFT analysis
 * with KISS FFT and THD calculation
 *************************************************/
#ifndef _PCM_ANALYSIS_H_
#define _PCM_ANALYSIS_H_

#include <stdbool.h>
#include <stdint.h>
#include "kiss_fft/kiss_fft.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Error bit definitions (backward compatible with original) */
#define FREQ_ERROR_BITS            (1<<0)
#define HARMONIC_ERROR_BITS        (1<<1)
#define PRESSURE_DIFF_ERROR_BITS   (1<<2)
#define PRESSURE_VALUE_ERROR_BITS  (1<<3)
#define PRESSURE_TWO_ERROR_BITS    (1<<4)
#define REF_ERROR_BITS             (1<<5)

/* Audio analysis constants */
#define SAMPLE_RATE     16000
#define FFT_FRAME       1024

/* Thresholds (from AudioCheck) */
#define TARGET_FREQ         1000
#define TARGET_FREQ_TOLERANCE 50
#define THD_THRESHOLD       0.05f
#define DELTA_SINGLE_AMP    2.0f
#define AUDIO_CUR_V         90.0f
#define AUDIO_SILENCE       55.0f
#define DELTA_AVER_AMP      2.0f

/* Buffer sizes */
#define MIN_ANALYSIS_SECONDS    2
#define MIN_PCM_SAMPLES         (SAMPLE_RATE * MIN_ANALYSIS_SECONDS)
#define RESULT_BUF_SIZE         2048

/* Audio check result (from AudioCheck) */
typedef struct {
	float min_level_db;
	float max_level_db;
	float average_level_db;
	float thd;
	int fundamental_freq;
	int valid;
} AudioCheckResult;

/* Internal checker state */
typedef struct obj_checker_t {
	/* Result log buffer (keep as first field for backward compatible access to m_pResult) */
	char m_pResult[RESULT_BUF_SIZE];

	/* Audio analysis result */
	AudioCheckResult audio_result;

	/* FFT working buffers (avoid large stack allocations) */
	kiss_fft_cpx fft_in[FFT_FRAME];
	kiss_fft_cpx fft_out[FFT_FRAME];
	kiss_fft_cfg fft_cfg;

	/* Hamming window coefficients */
	float hamming_win[FFT_FRAME];

	/* Streaming PCM buffer (one FFT frame) */
	int16_t frame_buf[FFT_FRAME];
	int frame_pos;

	/* Accumulated statistics across frames */
	uint64_t total_rms;
	uint64_t max_rms;
	uint64_t min_rms;
	double total_f0;
	double total_thd;
	int frame_count;
	int clipping_cnt;
	int total_samples;

	bool ready;
} obj_checker_t;

/* Internal functions called by MICChecker */
extern int checker_init(obj_checker_t *checker);
extern int checker_write(obj_checker_t *checker, const int16_t *data, int sample_count);
extern int checker_get_result(obj_checker_t *checker);
extern void checker_clean(obj_checker_t *checker);

#ifdef __cplusplus
}
#endif
#endif
