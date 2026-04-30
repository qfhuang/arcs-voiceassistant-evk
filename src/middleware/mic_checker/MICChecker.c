#include <string.h>
#include <stdio.h>
#include <math.h>
#include "MICChecker.h"

#define TAG		"MICChecker"
#include "lisa_log.h"

MICChecker_handle_t *MICChecker_create(void *mem, MICChecker_cfg_t *cfg)
{
	MICChecker_handle_t *handle = (MICChecker_handle_t *)mem;

	LOGI("mem(%p)", mem);
	if (!((cfg->channels == 1) && (cfg->sample_bits == 16) && (cfg->sample_rate == 16000)))
	{
		LOGI("Unsupport audio format!");
		return NULL;
	}

	memcpy(&handle->cfg, cfg, sizeof(MICChecker_cfg_t));

	if (checker_init(&handle->checker) != 0)
	{
		LOGI("checker_init failed!");
		return NULL;
	}

	return handle;
}

int MICChecker_write(MICChecker_handle_t *handle, void *data, int len)
{
	int sample_count;

	if (handle == NULL)
	{
		return -1;
	}

	sample_count = len / (int)sizeof(int16_t);
	return checker_write(&handle->checker, (const int16_t *)data, sample_count);
}

int MICChecker_get_result(MICChecker_handle_t *handle)
{
	if (handle == NULL)
	{
		return -1;
	}

	return checker_get_result(&handle->checker);
}

int MICChecker_cross_check(MICChecker_handle_t *handles[], int count)
{
	int err = 0;
	int i;

	if (!handles || count < 2) {
		return -1;
	}

	for (i = 0; i < count - 1; i++) {
		if (!handles[i] || !handles[i + 1]) {
			continue;
		}
		if (!handles[i]->checker.audio_result.valid ||
		    !handles[i + 1]->checker.audio_result.valid) {
			continue;
		}

		float diff = fabsf(handles[i]->checker.audio_result.average_level_db -
		                    handles[i + 1]->checker.audio_result.average_level_db);

		if (diff > DELTA_AVER_AMP) {
			err |= REF_ERROR_BITS;
			int len = strlen(handles[i]->checker.m_pResult);
			snprintf(handles[i]->checker.m_pResult + len,
			         sizeof(handles[i]->checker.m_pResult) - len,
			         "[5. FAIL] mic%d-mic%d avg diff=%.2fdB, threshold=%.1fdB\r\n",
			         i, i + 1, diff, DELTA_AVER_AMP);
			len = strlen(handles[i + 1]->checker.m_pResult);
			snprintf(handles[i + 1]->checker.m_pResult + len,
			         sizeof(handles[i + 1]->checker.m_pResult) - len,
			         "[5. FAIL] mic%d-mic%d avg diff=%.2fdB, threshold=%.1fdB\r\n",
			         i, i + 1, diff, DELTA_AVER_AMP);
			break;
		} else {
			int len = strlen(handles[i]->checker.m_pResult);
			snprintf(handles[i]->checker.m_pResult + len,
			         sizeof(handles[i]->checker.m_pResult) - len,
			         "[5. PASS] mic%d-mic%d avg diff=%.2fdB\r\n",
			         i, i + 1, diff);
			if (i + 1 == count - 1) {
				len = strlen(handles[i + 1]->checker.m_pResult);
				snprintf(handles[i + 1]->checker.m_pResult + len,
				         sizeof(handles[i + 1]->checker.m_pResult) - len,
				         "[5. PASS] mic%d-mic%d avg diff=%.2fdB\r\n",
				         i, i + 1, diff);
			}
		}
	}

	return err;
}

int MICChecker_clean(MICChecker_handle_t *handle)
{
	if (NULL == handle)
	{
		return -1;
	}

	checker_clean(&handle->checker);

	return 0;
}
