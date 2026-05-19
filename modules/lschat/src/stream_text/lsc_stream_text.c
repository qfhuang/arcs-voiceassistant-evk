
#define TAG "stream_text"

#include "lsc_stream_text.h"

#include "lisa_log.h"
#include "lisa_mem.h"
#include "lisa_http.h"
#include "lisa_thread.h"
#include "lisa_queue.h"
#include "lisa_semaphore.h"
#include "lisa_mutex.h"

#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define SSE_PENDING_MAX_SIZE 8192U

static inline uint8_t iscrlf(char c)
{
	return (c == '\r') || (c == '\n');
}

static inline int strip_crlf_end(char *str, uint32_t len)
{
	while (len > 0 && iscrlf(str[len - 1])) {
		len--;
	}
	str[len] = '\0';

	return len;
}

static char *sse_find_event_end(char *text, uint32_t len, uint32_t *delimiter_len)
{
	char *lf;
	char *crlf;
	char *end;

	if (text == NULL || delimiter_len == NULL) {
		return NULL;
	}

	text[len] = '\0';
	lf = strstr(text, "\n\n");
	crlf = strstr(text, "\r\n\r\n");
	if (lf == NULL && crlf == NULL) {
		return NULL;
	}

	if (lf != NULL && crlf != NULL) {
		end = (lf < crlf) ? lf : crlf;
		*delimiter_len = (end == crlf) ? 4U : 2U;
		return end;
	}

	if (crlf != NULL) {
		*delimiter_len = 4U;
		return crlf;
	}

	*delimiter_len = 2U;
	return lf;
}

static int sse_dispatch_event(char *event, sse_evt_cb_t cb, void *user)
{
	char *line;
	char *next;
	char *data = NULL;
	uint32_t data_len = 0;
	bool is_data = false;
	bool is_done = false;

	if (event == NULL || cb == NULL) {
		return 0;
	}

	line = event;
	while (line != NULL && *line != '\0') {
		next = strchr(line, '\n');
		if (next != NULL) {
			*next = '\0';
			next++;
		}
		strip_crlf_end(line, strlen(line));

		if (strncmp(line, "event:", 6) == 0) {
			char *value = line + 6;
			while (*value == ' ') {
				value++;
			}
			if (strcmp(value, "data") == 0) {
				is_data = true;
			} else if (strcmp(value, "done") == 0) {
				is_done = true;
			}
		} else if (strncmp(line, "data:", 5) == 0) {
			data = line + 5;
			if (*data == ' ') {
				data++;
			}
			data_len = strlen(data);
		}

		line = next;
	}

	if (is_done) {
		LISA_NLOGI("sse event done");
		cb(SSE_EVT_DONE, NULL, user);
		return 0;
	}

	if (is_data) {
		if (data == NULL) {
			data = "";
			data_len = 0;
		}
		LISA_NLOGI("sse event data, len:%u, text:%.*s", data_len, (int)data_len, data);
		cb(SSE_EVT_DATA, data, user);
		return 0;
	}

	LISA_NLOGW("ignore unknown sse event: %s", event);
	return 0;
}

static int sse_pending_reserve(struct lsc_stream_text_request_ctx *ctx, uint32_t need_size)
{
	char *new_pending;
	uint32_t new_size;

	if (ctx->pending_size >= need_size) {
		return 0;
	}

	new_size = (ctx->pending_size == 0U) ? 512U : ctx->pending_size;
	while (new_size < need_size) {
		new_size <<= 1;
	}
	if (new_size > SSE_PENDING_MAX_SIZE) {
		LISA_NLOGE("sse pending overflow, need:%u max:%u", need_size, SSE_PENDING_MAX_SIZE);
		return -1;
	}

	new_pending = lisa_mem_realloc(ctx->pending, new_size);
	if (new_pending == NULL) {
		LISA_NLOGE("sse pending realloc failed, size:%u", new_size);
		return -1;
	}

	ctx->pending = new_pending;
	ctx->pending_size = new_size;
	return 0;
}

static int sse_evt_parse_chunk(struct lsc_stream_text_request_ctx *ctx, const char *text,
			       uint32_t text_len, bool flush)
{
	char *event_end;
	uint32_t delimiter_len;

	if (ctx == NULL || ctx->cb == NULL || (text == NULL && text_len > 0U)) {
		return 0;
	}

	if (text_len > 0U) {
		if (sse_pending_reserve(ctx, ctx->pending_len + text_len + 1U) != 0) {
			ctx->pending_len = 0;
			if (ctx->pending != NULL) {
				ctx->pending[0] = '\0';
			}
			return -1;
		}

		memcpy(ctx->pending + ctx->pending_len, text, text_len);
		ctx->pending_len += text_len;
		ctx->pending[ctx->pending_len] = '\0';
	}

	while (ctx->pending_len > 0U) {
		event_end = sse_find_event_end(ctx->pending, ctx->pending_len, &delimiter_len);
		if (event_end == NULL) {
			break;
		}

		uint32_t event_len = (uint32_t)(event_end - ctx->pending);
		uint32_t consumed = event_len + delimiter_len;
		*event_end = '\0';
		if (event_len > 0U) {
			sse_dispatch_event(ctx->pending, ctx->cb, ctx->user);
		}

		memmove(ctx->pending, ctx->pending + consumed, ctx->pending_len - consumed);
		ctx->pending_len -= consumed;
		ctx->pending[ctx->pending_len] = '\0';
	}

	if (flush && ctx->pending_len > 0U) {
		LISA_NLOGW("flush incomplete sse event, len:%u, text:%.*s",
			   ctx->pending_len, (int)ctx->pending_len, ctx->pending);
		sse_dispatch_event(ctx->pending, ctx->cb, ctx->user);
		ctx->pending_len = 0;
		ctx->pending[0] = '\0';
	}

	return 0;
}

static void lisa_http_on_data(lisa_http_data_t *data)
{
}

static int http_on_chunk_handle(lisa_http_data_t *http_data)
{
	struct lsc_stream_text_request_ctx *ctx = http_data->user;

	if (ctx == NULL || ctx->cb == NULL) {
		LISA_NLOGI("invalid stream request context");
		return 0;
	}

	if (http_data->buf == NULL || http_data->len <= 0) {
		LISA_NLOGW("empty sse chunk, len:%d", http_data->len);
		return 0;
	}

	LISA_NLOGI("sse chunk received, len:%d", http_data->len);
	sse_evt_parse_chunk(ctx, http_data->buf, (uint32_t)http_data->len, false);

	if (ctx->exit_sem && (lisa_semaphore_take(ctx->exit_sem, 0) == 0)) {
		LISA_NLOGI("lsc stream request take exit sem, abort current request");
		ctx->cb(SSE_EVT_ABORT, NULL, ctx->user);
		return -1;
	}

	return 0;
}

static int lsc_stream_text_request_abort_by_sem(lisa_semaphore_t *sem)
{
	if (sem == NULL) {
		return -1;
	}

	return lisa_semaphore_give(sem);
}

int lsc_stream_text_request_abort(struct lsc_stream_text_request_ctx *ctx)
{
	if (ctx == NULL || ctx->exit_sem == NULL) {
		return -1;
	}

	return lsc_stream_text_request_abort_by_sem(ctx->exit_sem);
}

struct lsc_stream_text_request_ctx *lsc_stream_text_request_new(const char *url, sse_evt_cb_t cb, void *user)
{
	if (url == NULL || cb == NULL) {
		return NULL;
	}

	struct lsc_stream_text_request_ctx *ctx = lisa_mem_alloc(sizeof(struct lsc_stream_text_request_ctx));
	if (ctx == NULL) {
		return NULL;
	}
	memset(ctx, 0, sizeof(*ctx));

	ctx->url = lisa_mem_alloc(strlen(url) + 1);
	if (ctx->url == NULL) {
		lisa_mem_free(ctx);
		return NULL;
	}

	strcpy(ctx->url, url);

	ctx->cb = cb;
	ctx->user = user;

	ctx->exit_sem = lisa_semaphore_create(1);
	if (ctx->exit_sem == NULL) {
		lisa_mem_free(ctx->url);
		lisa_mem_free(ctx);
		return NULL;
	}

	return ctx;
}

int lsc_stream_text_request_start(struct lsc_stream_text_request_ctx *ctx, uint32_t timeout)
{
	lisa_http_request_t req;

	if (ctx == NULL) {
		return -1;
	}

	memset(&req, 0, sizeof(lisa_http_request_t));
	req.method = LISA_HTTP_GET;
	req.url = ctx->url;
	req.timeout = timeout;
	req.on_data = lisa_http_on_data;
	req.body = NULL;
	req.body_len = 0;
	req.headers = NULL;
	req.user = ctx;

	lisa_http_t *http = lisa_http_init(&req);
	if (http == NULL) {
		return -1;
	}

	int err = lisa_http_perform_chunked_with_cb(http, http_on_chunk_handle);
	sse_evt_parse_chunk(ctx, NULL, 0, true);
	lisa_http_cleanup(http);

	return err;
}

void lsc_stream_text_request_delete(struct lsc_stream_text_request_ctx *ctx)
{
	if (ctx == NULL) {
		return;
	}

	if (ctx->exit_sem) {
		lisa_semaphore_delete(ctx->exit_sem);
	}

	if (ctx->url) {
		lisa_mem_free(ctx->url);
	}

	if (ctx->pending) {
		lisa_mem_free(ctx->pending);
	}

	lisa_mem_free(ctx);
}
