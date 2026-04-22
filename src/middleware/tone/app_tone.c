#include <stdio.h>
#include <string.h>
#include "app_tone.h"
#include "tone_image.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "config_parser.h"
#define TAG "tone"

static tone_hdr_t *s_tone_hdr = NULL;
// 如果是多套音频打包成一个的情况
// 第二套音频需要跳过的数量
static uint32_t s_skip_count = 0;

static void app_tone_hdr_free(tone_hdr_t *tone_hdr)
{
	if (!tone_hdr) {
		return;
	}

	if (tone_hdr->item) {
		for (int i = 0; i < tone_hdr->total_cnt; i++) {
			if (tone_hdr->item[i].url) {
				lisa_mem_free(tone_hdr->item[i].url);
			}
		}
		lisa_mem_free(tone_hdr->item);
	}

	lisa_mem_free(tone_hdr);
}

int app_tone_default_init()
{
	int ret = app_tone_init_ex(APP_TONE_DEFAULT_ADDR, APP_TONE_DEFAULT_IMAGE_SIZE);
	if (ret != 0)
	{
		LISA_LOGE(TAG, "tone default init fail");
		return -1;
	}

	return 0;
}

static void _app_tone_uninit()
{
	if (s_tone_hdr)
	{
		app_tone_hdr_free(s_tone_hdr);
		s_tone_hdr = NULL;
	}
}

int app_tone_validate_image(uint32_t flash_addr, uint32_t image_size, uint16_t *out_count)
{
	return tone_image_validate_layout((const uint8_t *)(uintptr_t)flash_addr,
					  image_size,
					  APP_TONE_MAX_COUNT,
					  out_count);
}

int app_tone_init_ex(uint32_t flash_addr, uint32_t image_size)
{
	uint32_t total_mem_size = 0;
	uint32_t buf_len;
	uint32_t *p_buf_len = NULL;
	uint32_t tone_offset = flash_addr;
	uint32_t tone_len = 0;
	uint16_t tone_count = 0;
	tone_hdr_t *new_tone_hdr = NULL;
	char tmp_buf[MAX_URL_LEN];
	uint32_t tmp_size = 0;
	uint32_t table_offset = sizeof(uint16_t);

	if (app_tone_validate_image(flash_addr, image_size, &tone_count) != 0) {
		LISA_LOGE(TAG, "tone image invalid, addr: %p, size: %u", (void *)(uintptr_t)flash_addr, image_size);
		return -1;
	}

	new_tone_hdr = lisa_mem_calloc(1, sizeof(tone_hdr_t));
	if (!new_tone_hdr)
	{
		return -1;
	}
	total_mem_size += sizeof(tone_hdr_t);
	new_tone_hdr->total_cnt = tone_count;

	LISA_LOGI(TAG, "tone init addr: %p, size: %u, count: %u",
		  (void *)(uintptr_t)flash_addr,
		  image_size,
		  tone_count);

	total_mem_size += (new_tone_hdr->total_cnt * sizeof(tone_dsc_t));
	new_tone_hdr->item = lisa_mem_calloc(new_tone_hdr->total_cnt, sizeof(tone_dsc_t));
	if (!new_tone_hdr->item)
	{
		LISA_LOGE(TAG, "tone item no mem...");
		goto TONE_INIT_FAIL;
	}

	buf_len = tone_count * sizeof(uint32_t);
	p_buf_len = (uint32_t *)lisa_mem_alloc(buf_len);
	if (!p_buf_len)
	{
		LISA_LOGE(TAG, "tone buf no mem...");
		goto TONE_INIT_FAIL;
	}

	memcpy((void *)p_buf_len, (void *)(uintptr_t)(flash_addr + table_offset), buf_len);
	tone_offset += table_offset + buf_len;

	for (int i = 0; i < new_tone_hdr->total_cnt; i++)
	{
		new_tone_hdr->item[i].tone_id = i;
		tone_len = p_buf_len[i];

		if (tone_len > 0) {
			memset(tmp_buf, 0, MAX_URL_LEN);
			if (snprintf(tmp_buf, sizeof(tmp_buf), "mem://addr=%ldsize=%u", (long)tone_offset, tone_len) >= MAX_URL_LEN) {
				LISA_LOGE(TAG, "tone url too long, addr: 0x%08x, len: %u", tone_offset, tone_len);
				goto TONE_INIT_FAIL;
			}
			tmp_size = strlen(tmp_buf) + 1;
			new_tone_hdr->item[i].url = lisa_mem_alloc(tmp_size);
			LISA_ASSERT(new_tone_hdr->item[i].url, "alloc tone url fail");
			strcpy(new_tone_hdr->item[i].url, tmp_buf);

			total_mem_size += tmp_size;
		} else {
			new_tone_hdr->item[i].url = NULL;
		}

		tone_offset += tone_len;
	}

	if (p_buf_len)
	{
		lisa_mem_free(p_buf_len);
	}

	_app_tone_uninit();
	s_tone_hdr = new_tone_hdr;

	LISA_LOGD(TAG, "tone init use mem: %d", total_mem_size);

	return 0;

TONE_INIT_FAIL:
	if (p_buf_len)
	{
		lisa_mem_free(p_buf_len);
	}
	app_tone_hdr_free(new_tone_hdr);
	return -1;
}

int app_tone_init(uint32_t flash_addr)
{
	return app_tone_init_ex(flash_addr, APP_TONE_DEFAULT_IMAGE_SIZE);
}

static tone_dsc_t *__get_tone_by_id(uint16_t tone_id)
{
	tone_dsc_t *item = NULL;
	if (s_tone_hdr && s_tone_hdr->item)
	{
		if (tone_id >= s_tone_hdr->total_cnt)
		{
			return NULL;
		}

		item = &s_tone_hdr->item[tone_id];
		if (item->url == NULL)
		{
			return NULL;
		}
	}
	return item;
}

char * app_tone_get_url(uint16_t tone_id)
{
// 如果是第三种配置方案
#if (VOICEID_TYPE == 3)
	tone_dsc_t *dsc_t = NULL;
	if (s_skip_count > 0) {
		uint16_t next_id = tone_id + s_skip_count;
		LISA_LOGV(TAG, "tone_id: %d, next_id: %d", tone_id, next_id);
		dsc_t = __get_tone_by_id(next_id);
		if (dsc_t) {
			return dsc_t->url;
		} else {
			LISA_LOGV(TAG, "get next_id: %d fail, use tone_id: %d", next_id, tone_id);
			// 如果第二套音频获取失败情况下
			// 从第一套音频获取, 比如公共的音频
			dsc_t = __get_tone_by_id(tone_id);
			if (dsc_t) {
				return dsc_t->url;
			}
		}
	} else {
		// 不需要跳过时, 直接从第一套音频获取
		dsc_t = __get_tone_by_id(tone_id);
		if (dsc_t) {
			return dsc_t->url;
		}
	}

	return NULL;
#else
	tone_dsc_t *dsc_t = __get_tone_by_id(tone_id);
	if (dsc_t) {
		LISA_LOGI(TAG, "app_tone_get_url failed, tone-id: %d, url: %s", tone_id, dsc_t->url);
		return dsc_t->url;
	}
	LISA_LOGI(TAG, "app_tone_get_url failed, tone-id: %d", tone_id);
	return NULL;
#endif
}

int app_tone_reload(uint32_t custom_addr)
{
	LISA_LOGD(TAG, "app tone reload by 0x%X", custom_addr);
	int ret = app_tone_init_ex(custom_addr, APP_TONE_DEFAULT_IMAGE_SIZE);
	if (ret == -1)
	{
		app_tone_default_init();
		return -1;
	}
	return 0;
}

void app_tone_skip_count(int skip_count)
{
	s_skip_count = skip_count;
}
