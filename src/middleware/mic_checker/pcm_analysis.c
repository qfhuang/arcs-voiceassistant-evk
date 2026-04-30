/*************************************************
 * Audio analysis implementation based on AudioCheck
 * Uses KISS FFT for frequency analysis and THD calculation
 *************************************************/
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "pcm_analysis.h"

/**
 * Calculate fundamental frequency from FFT result
 * (from AudioCheck: calculate_f0)
 */
static double calculate_f0(const kiss_fft_cpx *X, int N, int *index)
{
	double max_magnitude = 0.0;
	int max_index = 0;
	int i;

	for (i = 1; i < N / 2; i++) {
		double magnitude = (double)X[i].r * X[i].r + (double)X[i].i * X[i].i;
		if (magnitude > max_magnitude) {
			max_magnitude = magnitude;
			max_index = i;
		}
	}

	*index = max_index;
	return (double)max_index * SAMPLE_RATE / N;
}

/**
 * Calculate Total Harmonic Distortion
 * (from AudioCheck: calculate_thd)
 *
 * N: FFT frame size
 * fundamental_idx: index of fundamental frequency in FFT result
 */
static double calculate_thd(const kiss_fft_cpx *X, int N, int fundamental_idx)
{
	double fundamental_power;
	double harmonic_power = 0.0;
	int i;

	if (fundamental_idx <= 0) return 0.0;

	fundamental_power = (double)X[fundamental_idx].r * X[fundamental_idx].r +
	                    (double)X[fundamental_idx].i * X[fundamental_idx].i;

	for (i = fundamental_idx * 2; i < N / 2; i += fundamental_idx) {
		harmonic_power += (double)X[i].r * X[i].r + (double)X[i].i * X[i].i;
	}

	if (fundamental_power == 0) return 0.0;
	return sqrt(harmonic_power / fundamental_power);
}

/**
 * Process one FFT frame of audio data
 * (adapted from AudioCheck: audio_proc_mono per-frame logic)
 */
static void process_one_frame(obj_checker_t *checker)
{
	uint64_t rms = 0;
	int j;
	int index = 0;
	double f0, thd;

	/* Calculate RMS from raw samples, apply Hamming window for FFT input */
	for (j = 0; j < FFT_FRAME; j++) {
		int16_t sample = checker->frame_buf[j];
		rms += (int32_t)sample * (int32_t)sample;
		if (sample >= INT16_MAX || sample <= (INT16_MIN + 1)) {
			checker->clipping_cnt++;
		}
		checker->fft_in[j].r = (kiss_fft_scalar)sample * checker->hamming_win[j];
		checker->fft_in[j].i = 0;
	}

	rms = (uint64_t)sqrt((double)rms / FFT_FRAME);
	if (rms > checker->max_rms) checker->max_rms = rms;
	if (rms < checker->min_rms) checker->min_rms = rms;

	/* Execute FFT */
	kiss_fft(checker->fft_cfg, checker->fft_in, checker->fft_out);

	/* Calculate fundamental frequency */
	f0 = calculate_f0(checker->fft_out, FFT_FRAME, &index);

	/* Calculate THD */
	thd = calculate_thd(checker->fft_out, FFT_FRAME, index);

	/* Accumulate statistics */
	checker->total_f0 += f0;
	checker->total_thd += thd;
	checker->total_rms += rms;
	checker->frame_count++;
}

int checker_init(obj_checker_t *checker)
{
	int i;

	memset(checker, 0, sizeof(obj_checker_t));
	checker->min_rms = UINT64_MAX;
	checker->ready = false;

	/* Initialize Hamming window: w(n) = 0.54 - 0.46 * cos(2*PI*n/(N-1)) */
	for (i = 0; i < FFT_FRAME; i++) {
		checker->hamming_win[i] = 0.54f - 0.46f * cosf(2.0f * 3.14159265f * (float)i / (FFT_FRAME - 1));
	}

	/* Allocate KISS FFT configuration */
	checker->fft_cfg = kiss_fft_alloc(FFT_FRAME, 0, NULL, NULL);
	if (!checker->fft_cfg) {
		return -1;
	}

	return 0;
}

int checker_write(obj_checker_t *checker, const int16_t *data, int sample_count)
{
	int i;

	if (!checker || !checker->fft_cfg) return -1;

	for (i = 0; i < sample_count; i++) {
		checker->frame_buf[checker->frame_pos++] = data[i];
		checker->total_samples++;

		if (checker->frame_pos >= FFT_FRAME) {
			process_one_frame(checker);
			checker->frame_pos = 0;
		}
	}

	/* Return 0 when enough samples accumulated for analysis */
	if (checker->total_samples >= MIN_PCM_SAMPLES) {
		checker->ready = true;
		return 0;
	}

	return MIN_PCM_SAMPLES - checker->total_samples;
}

int checker_get_result(obj_checker_t *checker)
{
	int err = 0;
	AudioCheckResult *rst;
	float diff;
	int len;

	if (!checker || checker->frame_count == 0) return -1;

	rst = &checker->audio_result;

	/* Compute averaged results */
	rst->fundamental_freq = (int)(checker->total_f0 / checker->frame_count);
	rst->thd = (float)(checker->total_thd / checker->frame_count);
	rst->max_level_db = 20.0f * log10f((float)checker->max_rms);
	rst->min_level_db = (checker->min_rms > 0 && checker->min_rms != UINT64_MAX) ?
	                    20.0f * log10f((float)checker->min_rms) : 0.0f;
	rst->average_level_db = 20.0f * log10f((float)(checker->total_rms / checker->frame_count));
	rst->valid = 1;

	memset(checker->m_pResult, 0, sizeof(checker->m_pResult));

	/* Check 1: Fundamental frequency */
	if (rst->fundamental_freq < (TARGET_FREQ - TARGET_FREQ_TOLERANCE) ||
	    rst->fundamental_freq > (TARGET_FREQ + TARGET_FREQ_TOLERANCE)) {
		err |= FREQ_ERROR_BITS;
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[1. FAIL] freq=%dHz, expect=%dHz\r\n",
		         rst->fundamental_freq, TARGET_FREQ);
	} else {
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[1. PASS] freq=%dHz\r\n", rst->fundamental_freq);
	}

	/* Check 2: THD (total harmonic distortion) */
	if (rst->thd >= THD_THRESHOLD) {
		err |= HARMONIC_ERROR_BITS;
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[2. FAIL] THD=%.4f, threshold=%.2f\r\n",
		         rst->thd, THD_THRESHOLD);
	} else {
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[2. PASS] THD=%.4f\r\n", rst->thd);
	}

	/* Check 3: Sound pressure level difference (amplitude stability) */
	diff = fabsf(rst->max_level_db - rst->min_level_db);
	if (diff > DELTA_SINGLE_AMP) {
		err |= PRESSURE_DIFF_ERROR_BITS;
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[3. FAIL] amplitude diff=%.2fdB, threshold=%.1fdB\r\n",
		         diff, DELTA_SINGLE_AMP);
	} else {
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[3. PASS] amplitude diff=%.2fdB\r\n", diff);
	}

	/* Check 4: Sound pressure level range */
	if (rst->max_level_db > AUDIO_CUR_V) {
		err |= PRESSURE_VALUE_ERROR_BITS;
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[4. FAIL] max=%.2fdB > %.1fdB\r\n",
		         rst->max_level_db, AUDIO_CUR_V);
	} else if (rst->min_level_db < AUDIO_SILENCE) {
		err |= PRESSURE_VALUE_ERROR_BITS;
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[4. FAIL] min=%.2fdB < %.1fdB\r\n",
		         rst->min_level_db, AUDIO_SILENCE);
	} else {
		len = strlen(checker->m_pResult);
		snprintf(checker->m_pResult + len, sizeof(checker->m_pResult) - len,
		         "[4. PASS] level range=%.2f~%.2fdB\r\n",
		         rst->min_level_db, rst->max_level_db);
	}

	return err;
}

void checker_clean(obj_checker_t *checker)
{
	if (!checker) return;

	/* Free KISS FFT config */
	if (checker->fft_cfg) {
		free(checker->fft_cfg);
	}

	memset(checker, 0, sizeof(obj_checker_t));
	checker->min_rms = UINT64_MAX;
	checker->ready = false;
	checker->fft_cfg = NULL;
}
