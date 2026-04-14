# ACMF Per-Handle Format Refactor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Refactor ACMF from global bus_format to per-handle format, with unified resampling at handle layer and simplified card adapters.

**Architecture:** Introduce `acmf_handle_t` as a per-open instance with its own format and resampler. Card adapters (`acmf_ops_t`) become pure hardware I/O — `open()` takes no format, new `get_hw_config()` reports hardware format. Handle layer creates resamplers when user format differs from hardware format. Shared capture thread is removed; card driver callbacks dispatch directly through handle resamplers.

**Tech Stack:** C (embedded), lisa_mutex/lisa_thread/lisa_mem APIs, existing `audio_resample.h` resampler

**Spec:** `docs/superpowers/specs/2026-03-27-acmf-refactor-design.md`

---

## File Map

| Action | File | Responsibility |
|--------|------|----------------|
| Rewrite | `src/middleware/acmf/acmf_types.h` | New types: `acmf_hw_config_t`, updated `acmf_ops_t`, `acmf_handle_t` forward decl |
| Rewrite | `src/middleware/acmf/acmf.h` | New API surface: `acmf_card_*` + `acmf_handle_*` |
| Rewrite | `src/middleware/acmf/acmf.c` | Core: handle pool, per-handle resampler, callback dispatch, proxy, loopback |
| Simplify | `src/middleware/acmf/card/card_dac.c` | Remove resampler, add `get_hw_config()`, simplify `open()`/`write()` |
| Simplify | `src/middleware/acmf/card/card_adc.c` | Remove resampler, add `get_hw_config()` + `set_capture_cb()`, keep ring buffer |
| Simplify | `src/middleware/acmf/card/card_i2s.c` | Remove resamplers, add `get_hw_config()` |
| Simplify | `src/middleware/acmf/card/card_bt.c` | Remove resampler/stereo, add `get_hw_config()` |
| Update | `src/middleware/acmf/acmf_bt.c` | Adapt to new API (no format on open, hw_config refresh) |
| Update | `src/middleware/acmf/Kconfig` | Remove bus format configs, add `ACMF_MAX_HANDLES` |
| Update | `src/middleware/acmf/CMakeLists.txt` | Always include `audio_resample.c` (now used by core) |
| Migrate | `src/category/comm/pdk_player_comm.c` | `acmf_card_open` → `acmf_handle_open` with format |
| Migrate | `src/server/lschat_server/wakeup/app_wakeup.c` | Same migration |
| Migrate | `src/shell/cmd/acmf.c` | Full migration of all shell commands |

---

### Task 1: Update Type Definitions (`acmf_types.h`)

**Files:**
- Rewrite: `src/middleware/acmf/acmf_types.h`

- [ ] **Step 1: Rewrite acmf_types.h**

```c
#ifndef ACMF_TYPES_H
#define ACMF_TYPES_H

#include <stdint.h>
#include <stdbool.h>

/* 声卡能力位掩码 */
typedef enum {
    ACMF_CAP_INPUT  = (1 << 0),
    ACMF_CAP_OUTPUT = (1 << 1),
} acmf_cap_t;

/* 用户请求的音频格式（open 时指定） */
typedef struct acmf_config {
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bits_per_sample;
} acmf_config_t;

/* 声卡硬件能力描述 */
typedef struct acmf_hw_config {
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bits_per_sample;
} acmf_hw_config_t;

/* 声卡内部 capture 回调（驱动层 → 框架） */
typedef void (*acmf_card_capture_cb_t)(const int16_t *data, int samples, void *arg);

/* 声卡操作接口 — 只做原始硬件 I/O */
typedef struct acmf_ops {
    int (*open)(void *ctx);
    void (*close)(void *ctx);
    int (*write)(void *ctx, const int16_t *data, int samples);
    int (*read)(void *ctx, int16_t *buf, int samples, int timeout_ms);
    int (*get_hw_config)(void *ctx, acmf_hw_config_t *cfg);
    int (*set_capture_cb)(void *ctx, acmf_card_capture_cb_t cb, void *arg);
} acmf_ops_t;

/* 默认声卡名（按优先级自动选择） */
#define ACMF_DEFAULT "default"

/* 前向声明 */
typedef struct acmf_card acmf_card_t;
typedef struct acmf_handle acmf_handle_t;

/* 应用层 capture 事件 */
typedef struct acmf_capture_event {
    const int16_t *mic_data;
    int mic_samples;
} acmf_capture_event_t;

/* 应用层采集回调 */
typedef void (*acmf_capture_cb_t)(const acmf_capture_event_t *event, void *user_data);

/* 声卡能力变更回调 */
typedef void (*acmf_caps_changed_cb_t)(acmf_card_t *card,
                                      acmf_cap_t old_caps,
                                      acmf_cap_t new_caps);

#endif /* ACMF_TYPES_H */
```

Key changes vs old:
- Added `acmf_hw_config_t`
- Added `acmf_card_capture_cb_t` for driver→framework callback
- `acmf_ops_t`: `open()` takes no format, added `get_hw_config()` and `set_capture_cb()`
- Removed `read_echo` from ops (echo handling is adapter-internal)
- Added `acmf_handle_t` forward declaration
- Simplified `acmf_capture_event_t` (no echo — echo is handled inside ADC adapter)

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/acmf_types.h
git commit -m "refactor(acmf): update type definitions for per-handle format"
```

---

### Task 2: Update Public API Header (`acmf.h`)

**Files:**
- Rewrite: `src/middleware/acmf/acmf.h`

- [ ] **Step 1: Rewrite acmf.h**

```c
#ifndef ACMF_H
#define ACMF_H

#include "acmf_types.h"

/* ================================================================== */
/*  Framework — 初始化 / 全局回调                                      */
/* ================================================================== */

int acmf_init(void);
int acmf_on_caps_changed(acmf_caps_changed_cb_t cb);

/* ================================================================== */
/*  Card — 注册 / 查询 / 能力管理                                     */
/* ================================================================== */

acmf_card_t *acmf_card_register(const char *name, acmf_cap_t caps,
                                int input_priority, int output_priority,
                                const acmf_ops_t *ops, void *ctx);
int acmf_card_unregister(acmf_card_t *card);

acmf_card_t *acmf_card_find(const char *name);
int acmf_card_list(acmf_card_t **cards, int max_count);
const char *acmf_card_get_name(acmf_card_t *card);
acmf_cap_t acmf_card_get_caps(acmf_card_t *card);
int acmf_card_update_caps(acmf_card_t *card, acmf_cap_t new_caps);
int acmf_card_set_priority(const char *names[], int count, bool is_input);

/* ================================================================== */
/*  Handle — 打开 / 关闭 / I/O / 采集                                 */
/* ================================================================== */

acmf_handle_t *acmf_handle_open(const char *name, acmf_cap_t required_caps,
                                const acmf_config_t *fmt);
int acmf_handle_close(acmf_handle_t *handle);

int acmf_handle_write(acmf_handle_t *handle, const int16_t *data, int samples);
int acmf_handle_read(acmf_handle_t *handle, int16_t *buf, int samples,
                     int timeout_ms);

int acmf_handle_capture_register(acmf_handle_t *handle, acmf_capture_cb_t cb,
                                 void *user_data);
int acmf_handle_capture_unregister(acmf_handle_t *handle);

/* ================================================================== */
/*  Loopback                                                           */
/* ================================================================== */

int acmf_loopback_start(acmf_handle_t *input,
                        acmf_handle_t **outputs, int count);
int acmf_loopback_stop(void);
bool acmf_loopback_active(void);

/* ================================================================== */
/*  内置声卡适配器初始化                                               */
/* ================================================================== */

#if defined(CONFIG_ACMF_CARD_DAC)
acmf_card_t *acmf_card_dac_init(void);
#endif
#if defined(CONFIG_ACMF_CARD_ADC)
acmf_card_t *acmf_card_adc_init(void);
#endif
#if defined(CONFIG_ACMF_CARD_I2S)
acmf_card_t *acmf_card_i2s_init(void);
#endif

#endif /* ACMF_H */
```

Key changes:
- Removed `acmf_set_format()`, `acmf_get_format()`
- Removed `acmf_card_open()`, `acmf_card_close()`, `acmf_card_write()`, `acmf_card_is_open()`
- Removed `acmf_card_capture_register()`, `acmf_card_capture_unregister()`
- Added `acmf_handle_open()` with format parameter
- All handle operations use `acmf_handle_*` prefix
- `acmf_set_priority()` renamed to `acmf_card_set_priority()`

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/acmf.h
git commit -m "refactor(acmf): new public API with per-handle format"
```

---

### Task 3: Rewrite Core Implementation (`acmf.c`)

**Files:**
- Rewrite: `src/middleware/acmf/acmf.c`

- [ ] **Step 1: Write the new acmf.c**

The complete implementation. Key sections:

**Internal structures:**

```c
#include "acmf.h"
#include "audio_resample.h"

#include <string.h>
#include <errno.h>

#include <lisa_log.h>
#include <lisa_mutex.h>
#include <lisa_thread.h>
#include <lisa_mem.h>

#define TAG "acmf"

/* ------------------------------------------------------------------ */
/*  Internal structures                                               */
/* ------------------------------------------------------------------ */

struct acmf_card {
    char name[32];
    acmf_cap_t caps;
    int input_priority;
    int output_priority;
    const acmf_ops_t *ops;
    void *ctx;
    int ref_count;
    bool in_use;
    acmf_handle_t *handles;   /* linked list of handles on this card */
};

struct acmf_handle {
    acmf_card_t *card;
    acmf_config_t format;             /* user-requested format */
    acmf_hw_config_t hw_config;       /* card hardware format */
    audio_resampler_t *wr_resampler;  /* write: user fmt → hw fmt */
    audio_resampler_t *rd_resampler;  /* read:  hw fmt → user fmt */
    int16_t *resample_buf;            /* shared resample temp buffer */
    int resample_buf_size;            /* capacity in samples */
    acmf_capture_cb_t capture_cb;
    void *capture_user_data;
    bool is_proxy;
    acmf_cap_t required_caps;
    bool in_use;
    struct acmf_handle *next;         /* next handle on same card */
};
```

**Global state:**

```c
static struct {
    acmf_card_t cards[CONFIG_ACMF_MAX_CARDS];
    acmf_handle_t handles[CONFIG_ACMF_MAX_HANDLES];

    acmf_caps_changed_cb_t caps_changed_cb;

    /* Loopback */
    volatile bool loopback_active;
    volatile bool loopback_exited;
    acmf_handle_t *loopback_input;
    acmf_handle_t *loopback_outputs[CONFIG_ACMF_MAX_OUTPUTS];
    int loopback_output_count;
    lisa_thread_t *loopback_thread;

    lisa_mutex_t *mutex;
    bool initialized;
} s_acmf;

#define ACMF_LOCK()   lisa_mutex_lock(s_acmf.mutex, -1)
#define ACMF_UNLOCK() lisa_mutex_unlock(s_acmf.mutex)
```

**acmf_init — remove bus_format initialization:**

```c
int acmf_init(void)
{
    static bool s_init_done = false;
    if (s_init_done) {
        LISA_LOGW(TAG, "already initialized");
        return 0;
    }

    memset(&s_acmf, 0, sizeof(s_acmf));

    s_acmf.mutex = lisa_mutex_create();
    if (!s_acmf.mutex) {
        LISA_LOGE(TAG, "mutex create failed");
        return -ENOMEM;
    }

    s_acmf.initialized = true;
    s_init_done = true;

    LISA_LOGI(TAG, "init ok");
    return 0;
}
```

**Card registration — unchanged except remove `opened` field:**

Keep `acmf_card_register()`, `acmf_card_unregister()`, `acmf_card_find()`, `acmf_card_list()`, `acmf_card_get_name()`, `acmf_card_get_caps()` essentially the same as current code. `acmf_card_set_priority()` is the same as current `acmf_set_priority()`.

**Handle pool helpers:**

```c
static acmf_handle_t *find_handle_slot(void)
{
    for (int i = 0; i < CONFIG_ACMF_MAX_HANDLES; i++) {
        if (!s_acmf.handles[i].in_use) {
            return &s_acmf.handles[i];
        }
    }
    return NULL;
}
```

**open_card / close_card — simplified, no format:**

```c
static int open_card(acmf_card_t *card)
{
    if (card->ref_count > 0) {
        card->ref_count++;
        LISA_LOGD(TAG, "'%s' ref_count++ -> %d", card->name, card->ref_count);
        return 0;
    }
    if (!card->ops->open) {
        return -ENOTSUP;
    }

    int ret = card->ops->open(card->ctx);
    if (ret == 0) {
        card->ref_count = 1;
        LISA_LOGI(TAG, "'%s' opened (ref_count=1)", card->name);
    } else {
        LISA_LOGE(TAG, "'%s' open failed: %d", card->name, ret);
    }
    return ret;
}

static int close_card(acmf_card_t *card)
{
    if (card->ref_count <= 0) {
        return 0;
    }

    card->ref_count--;
    LISA_LOGD(TAG, "'%s' ref_count-- -> %d", card->name, card->ref_count);

    if (card->ref_count > 0) {
        return 0;
    }

    if (card->ops->close) {
        card->ops->close(card->ctx);
    }
    LISA_LOGI(TAG, "'%s' closed", card->name);
    return 0;
}
```

**Handle resampler setup/teardown:**

```c
static int handle_setup_resampler(acmf_handle_t *h)
{
    acmf_hw_config_t hw;
    if (!h->card->ops->get_hw_config) {
        return -ENOTSUP;
    }
    int ret = h->card->ops->get_hw_config(h->card->ctx, &hw);
    if (ret != 0) {
        return ret;
    }
    h->hw_config = hw;

    /* Write direction: user format → hardware format */
    if (h->format.sample_rate != hw.sample_rate) {
        h->wr_resampler = audio_resample_create(h->format.sample_rate, hw.sample_rate);
        if (!h->wr_resampler) {
            LISA_LOGE(TAG, "wr_resampler create failed %u->%u",
                      h->format.sample_rate, hw.sample_rate);
            return -ENOMEM;
        }
    }

    /* Read direction: hardware format → user format */
    if (h->format.sample_rate != hw.sample_rate) {
        h->rd_resampler = audio_resample_create(hw.sample_rate, h->format.sample_rate);
        if (!h->rd_resampler) {
            LISA_LOGE(TAG, "rd_resampler create failed %u->%u",
                      hw.sample_rate, h->format.sample_rate);
            if (h->wr_resampler) {
                audio_resample_destroy(h->wr_resampler);
                h->wr_resampler = NULL;
            }
            return -ENOMEM;
        }
    }

    /* Pre-allocate resample buffer if any resampler was created */
    if (h->wr_resampler || h->rd_resampler) {
        int cap = 0;
        if (h->wr_resampler) {
            int n = audio_resample_get_out_samples(h->wr_resampler, 512);
            if (n > cap) cap = n;
        }
        if (h->rd_resampler) {
            int n = audio_resample_get_out_samples(h->rd_resampler, 512);
            if (n > cap) cap = n;
        }
        if (cap <= 0) cap = 1024;
        h->resample_buf_size = cap;
        h->resample_buf = lisa_mem_alloc(cap * sizeof(int16_t));
        if (!h->resample_buf) {
            LISA_LOGE(TAG, "resample_buf alloc failed");
            if (h->wr_resampler) { audio_resample_destroy(h->wr_resampler); h->wr_resampler = NULL; }
            if (h->rd_resampler) { audio_resample_destroy(h->rd_resampler); h->rd_resampler = NULL; }
            return -ENOMEM;
        }
        LISA_LOGI(TAG, "handle resampler: user=%uHz hw=%uHz buf=%d",
                  h->format.sample_rate, hw.sample_rate, cap);
    }

    return 0;
}

static void handle_teardown_resampler(acmf_handle_t *h)
{
    if (h->wr_resampler) {
        audio_resample_destroy(h->wr_resampler);
        h->wr_resampler = NULL;
    }
    if (h->rd_resampler) {
        audio_resample_destroy(h->rd_resampler);
        h->rd_resampler = NULL;
    }
    if (h->resample_buf) {
        lisa_mem_free(h->resample_buf);
        h->resample_buf = NULL;
        h->resample_buf_size = 0;
    }
}
```

**Link/unlink handle from card:**

```c
static void link_handle(acmf_card_t *card, acmf_handle_t *h)
{
    h->card = card;
    h->next = card->handles;
    card->handles = h;
}

static void unlink_handle(acmf_card_t *card, acmf_handle_t *h)
{
    acmf_handle_t **pp = &card->handles;
    while (*pp) {
        if (*pp == h) {
            *pp = h->next;
            h->next = NULL;
            h->card = NULL;
            return;
        }
        pp = &(*pp)->next;
    }
}
```

**Driver capture callback — dispatches to all handles on a card:**

```c
static void card_capture_dispatch(const int16_t *data, int samples, void *arg)
{
    acmf_card_t *card = arg;

    /* Snapshot handles under lock */
    ACMF_LOCK();
    acmf_handle_t *snap[CONFIG_ACMF_MAX_HANDLES];
    int snap_count = 0;
    for (acmf_handle_t *h = card->handles; h; h = h->next) {
        if (h->capture_cb && snap_count < CONFIG_ACMF_MAX_HANDLES) {
            snap[snap_count++] = h;
        }
    }
    ACMF_UNLOCK();

    /* Dispatch outside lock — each handle resamples independently */
    for (int i = 0; i < snap_count; i++) {
        acmf_handle_t *h = snap[i];
        const int16_t *out_data = data;
        int out_samples = samples;

        if (h->rd_resampler) {
            int need = audio_resample_get_out_samples(h->rd_resampler, samples);
            if (need > h->resample_buf_size) {
                int16_t *nb = lisa_mem_alloc(need * sizeof(int16_t));
                if (!nb) continue;
                lisa_mem_free(h->resample_buf);
                h->resample_buf = nb;
                h->resample_buf_size = need;
            }
            out_samples = audio_resample_process(h->rd_resampler, data, samples,
                                                  h->resample_buf, h->resample_buf_size);
            if (out_samples <= 0) continue;
            out_data = h->resample_buf;
        }

        acmf_capture_event_t event = {
            .mic_data = out_data,
            .mic_samples = out_samples,
        };
        h->capture_cb(&event, h->capture_user_data);
    }
}
```

**acmf_handle_open:**

```c
acmf_handle_t *acmf_handle_open(const char *name, acmf_cap_t required_caps,
                                const acmf_config_t *fmt)
{
    if (!s_acmf.initialized || !name || !fmt) {
        return NULL;
    }

    ACMF_LOCK();

    acmf_card_t *card = NULL;
    bool is_proxy = false;

    if (strcmp(name, ACMF_DEFAULT) == 0) {
        card = resolve_default_unlocked(required_caps);
        is_proxy = true;
    } else {
        card = find_card_by_name_unlocked(name);
    }

    if (!card) {
        LISA_LOGW(TAG, "card '%s' not found (caps=0x%x)", name, required_caps);
        ACMF_UNLOCK();
        return NULL;
    }

    if (required_caps && (card->caps & required_caps) != required_caps) {
        LISA_LOGW(TAG, "card '%s' caps=0x%x lacks 0x%x", card->name, card->caps, required_caps);
        ACMF_UNLOCK();
        return NULL;
    }

    /* Open hardware (ref counted) */
    if (open_card(card) != 0) {
        ACMF_UNLOCK();
        return NULL;
    }

    /* Allocate handle */
    acmf_handle_t *h = find_handle_slot();
    if (!h) {
        LISA_LOGE(TAG, "no free handle slot");
        close_card(card);
        ACMF_UNLOCK();
        return NULL;
    }

    memset(h, 0, sizeof(*h));
    h->format = *fmt;
    h->is_proxy = is_proxy;
    h->required_caps = required_caps;
    h->in_use = true;
    link_handle(card, h);

    /* Setup resampler (needs card to be open for get_hw_config) */
    int ret = handle_setup_resampler(h);
    if (ret != 0) {
        unlink_handle(card, h);
        close_card(card);
        memset(h, 0, sizeof(*h));
        ACMF_UNLOCK();
        return NULL;
    }

    /* Register driver capture callback if this is first handle with INPUT on this card */
    if ((required_caps & ACMF_CAP_INPUT) && card->ops->set_capture_cb) {
        /* Check if any other handle already registered the driver callback */
        bool already_registered = false;
        for (acmf_handle_t *other = card->handles; other; other = other->next) {
            if (other != h && other->capture_cb) {
                already_registered = true;
                break;
            }
        }
        /* We'll register the driver callback on first capture_register, not here */
    }

    LISA_LOGI(TAG, "handle opened on '%s' (%uHz/%uch) %s",
              card->name, fmt->sample_rate, fmt->channels,
              is_proxy ? "[proxy]" : "");

    ACMF_UNLOCK();
    return h;
}
```

**acmf_handle_close:**

```c
int acmf_handle_close(acmf_handle_t *handle)
{
    if (!s_acmf.initialized || !handle) {
        return -EINVAL;
    }

    ACMF_LOCK();

    if (!handle->in_use || !handle->card) {
        ACMF_UNLOCK();
        return -ENODEV;
    }

    acmf_card_t *card = handle->card;

    /* Unregister driver capture callback if this was the last capture handle */
    if (handle->capture_cb && card->ops->set_capture_cb) {
        bool has_other_capture = false;
        for (acmf_handle_t *h = card->handles; h; h = h->next) {
            if (h != handle && h->capture_cb) {
                has_other_capture = true;
                break;
            }
        }
        if (!has_other_capture) {
            card->ops->set_capture_cb(card->ctx, NULL, NULL);
        }
    }

    handle_teardown_resampler(handle);
    unlink_handle(card, handle);
    close_card(card);

    LISA_LOGI(TAG, "handle closed on '%s'", card->name);
    memset(handle, 0, sizeof(*handle));

    ACMF_UNLOCK();
    return 0;
}
```

**acmf_handle_write:**

```c
int acmf_handle_write(acmf_handle_t *handle, const int16_t *data, int samples)
{
    if (!s_acmf.initialized || !handle || !data || samples <= 0) {
        return -EINVAL;
    }

    ACMF_LOCK();
    if (!handle->in_use || !handle->card || !handle->card->ops->write) {
        ACMF_UNLOCK();
        return -ENODEV;
    }
    int (*write_fn)(void *, const int16_t *, int) = handle->card->ops->write;
    void *ctx = handle->card->ctx;
    ACMF_UNLOCK();

    /* Resample user format → hardware format */
    if (handle->wr_resampler) {
        int need = audio_resample_get_out_samples(handle->wr_resampler, samples);
        if (need > handle->resample_buf_size) {
            int16_t *nb = lisa_mem_alloc(need * sizeof(int16_t));
            if (!nb) return -ENOMEM;
            lisa_mem_free(handle->resample_buf);
            handle->resample_buf = nb;
            handle->resample_buf_size = need;
        }
        int out = audio_resample_process(handle->wr_resampler, data, samples,
                                          handle->resample_buf, handle->resample_buf_size);
        if (out <= 0) return out < 0 ? out : 0;
        return write_fn(ctx, handle->resample_buf, out);
    }

    return write_fn(ctx, data, samples);
}
```

**acmf_handle_read:**

```c
int acmf_handle_read(acmf_handle_t *handle, int16_t *buf, int samples,
                     int timeout_ms)
{
    if (!s_acmf.initialized || !handle || !buf || samples <= 0) {
        return -EINVAL;
    }

    ACMF_LOCK();
    if (!handle->in_use || !handle->card || !handle->card->ops->read) {
        ACMF_UNLOCK();
        return -ENODEV;
    }
    int (*read_fn)(void *, int16_t *, int, int) = handle->card->ops->read;
    void *ctx = handle->card->ctx;
    ACMF_UNLOCK();

    if (!handle->rd_resampler) {
        return read_fn(ctx, buf, samples, timeout_ms);
    }

    /* Read hardware samples into temp buffer, then resample */
    int raw_samples = samples; /* conservative estimate */
    if (raw_samples > handle->resample_buf_size) {
        raw_samples = handle->resample_buf_size;
    }
    int got = read_fn(ctx, handle->resample_buf, raw_samples, timeout_ms);
    if (got <= 0) return got;

    int out = audio_resample_process(handle->rd_resampler, handle->resample_buf, got,
                                      buf, samples);
    return out > 0 ? out : 0;
}
```

**acmf_handle_capture_register/unregister:**

```c
int acmf_handle_capture_register(acmf_handle_t *handle, acmf_capture_cb_t cb,
                                 void *user_data)
{
    if (!s_acmf.initialized || !handle || !cb) {
        return -EINVAL;
    }

    ACMF_LOCK();
    if (!handle->in_use || !handle->card) {
        ACMF_UNLOCK();
        return -ENODEV;
    }

    handle->capture_cb = cb;
    handle->capture_user_data = user_data;

    /* Register driver callback if this is the first capture handle on this card */
    acmf_card_t *card = handle->card;
    if (card->ops->set_capture_cb) {
        bool already_registered = false;
        for (acmf_handle_t *h = card->handles; h; h = h->next) {
            if (h != handle && h->capture_cb) {
                already_registered = true;
                break;
            }
        }
        if (!already_registered) {
            card->ops->set_capture_cb(card->ctx, card_capture_dispatch, card);
            LISA_LOGI(TAG, "driver capture cb registered on '%s'", card->name);
        }
    }

    LISA_LOGI(TAG, "capture registered on '%s'", card->name);
    ACMF_UNLOCK();
    return 0;
}

int acmf_handle_capture_unregister(acmf_handle_t *handle)
{
    if (!s_acmf.initialized || !handle) {
        return -EINVAL;
    }

    ACMF_LOCK();
    if (!handle->in_use || !handle->card) {
        ACMF_UNLOCK();
        return -ENODEV;
    }

    handle->capture_cb = NULL;
    handle->capture_user_data = NULL;

    /* Unregister driver callback if no more capture handles on this card */
    acmf_card_t *card = handle->card;
    if (card->ops->set_capture_cb) {
        bool has_capture = false;
        for (acmf_handle_t *h = card->handles; h; h = h->next) {
            if (h->capture_cb) {
                has_capture = true;
                break;
            }
        }
        if (!has_capture) {
            card->ops->set_capture_cb(card->ctx, NULL, NULL);
            LISA_LOGI(TAG, "driver capture cb unregistered on '%s'", card->name);
        }
    }

    LISA_LOGI(TAG, "capture unregistered on '%s'", card->name);
    ACMF_UNLOCK();
    return 0;
}
```

**acmf_card_update_caps — now refreshes hw_config on handles:**

```c
int acmf_card_update_caps(acmf_card_t *card, acmf_cap_t new_caps)
{
    if (!s_acmf.initialized || !card) {
        return -EINVAL;
    }

    ACMF_LOCK();
    if (!card->in_use) {
        ACMF_UNLOCK();
        return -ENODEV;
    }

    acmf_cap_t old_caps = card->caps;
    card->caps = new_caps;

    LISA_LOGI(TAG, "'%s' caps 0x%x -> 0x%x", card->name, old_caps, new_caps);

    /* Refresh hw_config and rebuild resamplers for all handles on this card */
    for (acmf_handle_t *h = card->handles; h; h = h->next) {
        acmf_hw_config_t new_hw;
        if (card->ops->get_hw_config &&
            card->ops->get_hw_config(card->ctx, &new_hw) == 0) {
            if (new_hw.sample_rate != h->hw_config.sample_rate ||
                new_hw.channels != h->hw_config.channels) {
                handle_teardown_resampler(h);
                handle_setup_resampler(h);
            }
        }
    }

    /* Re-route default proxies */
    refresh_default_proxies_unlocked();

    acmf_caps_changed_cb_t cb = s_acmf.caps_changed_cb;
    ACMF_UNLOCK();

    if (cb) {
        cb(card, old_caps, new_caps);
    }
    return 0;
}
```

**refresh_default_proxies_unlocked — now uses handle format:**

```c
static void refresh_default_proxies_unlocked(void)
{
    for (int i = 0; i < CONFIG_ACMF_MAX_HANDLES; i++) {
        acmf_handle_t *h = &s_acmf.handles[i];
        if (!h->in_use || !h->is_proxy || !h->card) {
            continue;
        }

        acmf_card_t *new_target = resolve_default_unlocked(h->required_caps);
        if (new_target == h->card) {
            continue;
        }

        LISA_LOGI(TAG, "proxy switching: %s -> %s",
                  h->card->name,
                  new_target ? new_target->name : "(none)");

        acmf_card_t *old_card = h->card;

        /* Teardown old */
        handle_teardown_resampler(h);
        unlink_handle(old_card, h);
        close_card(old_card);

        /* Setup new */
        if (new_target && open_card(new_target) == 0) {
            link_handle(new_target, h);
            if (handle_setup_resampler(h) != 0) {
                /* Resampler setup failed, try fallback */
                unlink_handle(new_target, h);
                close_card(new_target);
                if (old_card->in_use && open_card(old_card) == 0) {
                    link_handle(old_card, h);
                    handle_setup_resampler(h);
                    LISA_LOGW(TAG, "proxy fallback -> '%s'", old_card->name);
                }
            }
        } else if (old_card->in_use && open_card(old_card) == 0) {
            link_handle(old_card, h);
            handle_setup_resampler(h);
            LISA_LOGW(TAG, "proxy fallback -> '%s'", old_card->name);
        }
    }
}
```

**Loopback — uses handle read/write (format conversion automatic):**

```c
static void loopback_thread_entry(void *arg)
{
    (void)arg;
    int16_t buf[CONFIG_ACMF_LOOPBACK_BUF_SAMPLES];

    LISA_LOGI(TAG, "loopback thread started");

    while (s_acmf.loopback_active) {
        ACMF_LOCK();
        acmf_handle_t *input = s_acmf.loopback_input;
        int out_count = s_acmf.loopback_output_count;
        acmf_handle_t *outputs[CONFIG_ACMF_MAX_OUTPUTS];
        for (int i = 0; i < out_count; i++) {
            outputs[i] = s_acmf.loopback_outputs[i];
        }
        ACMF_UNLOCK();

        if (!input || !input->in_use) {
            lisa_thread_mdelay(10);
            continue;
        }

        int n = acmf_handle_read(input, buf, CONFIG_ACMF_LOOPBACK_BUF_SAMPLES, 100);
        if (n <= 0) {
            continue;
        }

        for (int i = 0; i < out_count; i++) {
            if (outputs[i] && outputs[i]->in_use) {
                acmf_handle_write(outputs[i], buf, n);
            }
        }
    }

    LISA_LOGI(TAG, "loopback thread stopped");
    s_acmf.loopback_exited = true;
}
```

Keep `acmf_loopback_start()`, `acmf_loopback_stop()`, `acmf_loopback_active()` similar to current but using `acmf_handle_t *` parameters. Validate all handles use same format in `acmf_loopback_start()`.

Keep internal helpers: `find_slot()`, `find_card_by_name_unlocked()`, `resolve_default_unlocked()` unchanged.

Remove: `acmf_set_format()`, `acmf_get_format()`, `capture_thread_entry()`, `capture_thread_start()`, `capture_thread_stop()`, `acmf_card_open()`, `acmf_card_close()`, `acmf_card_write()`, `acmf_card_capture_register()`, `acmf_card_capture_unregister()`, `acmf_card_is_open()`, `resolve_real_card_unlocked()`.

- [ ] **Step 2: Verify compilation**

```bash
./build.sh -S ./apps/arcs-evb -C 2>&1 | tail -20
```

Expected: May have adapter errors (not yet updated), but acmf.c should compile.

- [ ] **Step 3: Commit**

```bash
git add src/middleware/acmf/acmf.c
git commit -m "refactor(acmf): rewrite core with per-handle format and resampling"
```

---

### Task 4: Simplify DAC Adapter (`card_dac.c`)

**Files:**
- Simplify: `src/middleware/acmf/card/card_dac.c`

- [ ] **Step 1: Rewrite card_dac.c**

```c
/**
 * ACMF card adapter — Internal DAC (output only).
 * Wraps lisa_audio play APIs. No resampling — handled by ACMF handle layer.
 */

#include "acmf.h"

#include <string.h>
#include <errno.h>

#include <lisa_device.h>
#include <lisa_audio.h>

#define TAG "acmf_dac"
#include <lisa_log.h>

#define DAC_HW_RATE     16000
#define DAC_HW_CHANNELS 1
#define DAC_HW_BITS     16

struct dac_ctx {
    lisa_device_t *dev;
};

static struct dac_ctx s_dac_ctx;

static int dac_open(void *ctx)
{
    struct dac_ctx *c = ctx;

    c->dev = lisa_device_get("audio0");
    if (!c->dev) {
        LISA_LOGE(TAG, "failed to get audio0 device");
        return -ENODEV;
    }

    LISA_LOGI(TAG, "opened");
    return 0;
}

static void dac_close(void *ctx)
{
    struct dac_ctx *c = ctx;
    c->dev = NULL;
    LISA_LOGI(TAG, "closed");
}

static int dac_write(void *ctx, const int16_t *data, int samples)
{
    struct dac_ctx *c = ctx;
    if (!c->dev) return -EINVAL;
    return lisa_audio_play_write(c->dev, data, (uint32_t)samples);
}

static int dac_get_hw_config(void *ctx, acmf_hw_config_t *cfg)
{
    (void)ctx;
    cfg->sample_rate = DAC_HW_RATE;
    cfg->channels = DAC_HW_CHANNELS;
    cfg->bits_per_sample = DAC_HW_BITS;
    return 0;
}

static const acmf_ops_t s_dac_ops = {
    .open = dac_open,
    .close = dac_close,
    .write = dac_write,
    .get_hw_config = dac_get_hw_config,
};

acmf_card_t *acmf_card_dac_init(void)
{
    memset(&s_dac_ctx, 0, sizeof(s_dac_ctx));
    return acmf_card_register("dac", ACMF_CAP_OUTPUT, 0, 10, &s_dac_ops, &s_dac_ctx);
}
```

Removed: `audio_resample.h` include, `audio_resampler_t`, `rs_buf`, all resampler logic, `dac_read()` stub.

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/card/card_dac.c
git commit -m "refactor(acmf): simplify DAC adapter, remove resampler"
```

---

### Task 5: Simplify ADC Adapter (`card_adc.c`)

**Files:**
- Simplify: `src/middleware/acmf/card/card_adc.c`

- [ ] **Step 1: Rewrite card_adc.c**

Keep the ring buffer + ISR callback structure (hardware constraint). Remove resampler. Add `get_hw_config()` and `set_capture_cb()`. The ISR pushes into ring buffer; a driver thread (or the ISR context itself if it's already in thread context) calls the registered `acmf_card_capture_cb_t` with raw hardware-format data.

Key changes:
- Remove `audio_resample.h` include and all resampler fields/logic
- `adc_open()`: no `cfg` parameter, no resampler creation
- `adc_read()`: return raw hardware-rate samples directly (no resampling)
- Add `adc_get_hw_config()`: returns `{16000, 1, 16}`
- Add `adc_set_capture_cb()`: stores callback pointer, called from `adc_audio_cb` with raw data
- Remove echo ring buffer (echo handling removed from framework level; if needed, it's app-layer responsibility)
- `close()` returns void

```c
/**
 * ACMF card adapter — Internal ADC (input only).
 * No resampling — handled by ACMF handle layer.
 */

#include "acmf.h"

#include <string.h>
#include <errno.h>

#include <lisa_device.h>
#include <lisa_audio.h>
#include <lisa_mem.h>
#include <lisa_mutex.h>

#define TAG "acmf_adc"
#include <lisa_log.h>

#define ADC_HW_RATE     16000
#define ADC_HW_CHANNELS 1
#define ADC_HW_BITS     16

#if defined(CONFIG_LISA_AUDIO_RECORD_MIC0_ENABLE) && defined(CONFIG_LISA_AUDIO_RECORD_MIC1_ENABLE)
#define ADC_RAW_CHANNELS 2
#elif defined(CONFIG_LISA_AUDIO_RECORD_MIC0_ENABLE) || defined(CONFIG_LISA_AUDIO_RECORD_MIC1_ENABLE)
#define ADC_RAW_CHANNELS 1
#else
#define ADC_RAW_CHANNELS 1
#endif

#define ADC_RING_SIZE 4096

struct adc_ctx {
    lisa_device_t *dev;
    int16_t *ring_buf;
    int ring_size;
    volatile int ring_head;
    volatile int ring_tail;
    lisa_mutex_t *lock;
    bool active;
    acmf_card_capture_cb_t capture_cb;
    void *capture_arg;
};

static struct adc_ctx s_adc_ctx;

static void adc_audio_cb(const lisa_audio_event_t *event, void *user_data)
{
    struct adc_ctx *c = user_data;
    if (!c->active || !event->record_buffer || event->record_samples == 0) {
        return;
    }

    const int16_t *src = (const int16_t *)event->record_buffer;
    uint32_t frames = event->record_samples / ADC_RAW_CHANNELS;
    int head = c->ring_head;

    for (uint32_t i = 0; i < frames; i++) {
        int next = (head + 1) % c->ring_size;
        if (next == c->ring_tail) break;
        c->ring_buf[head] = src[i * ADC_RAW_CHANNELS];
        head = next;
    }
    c->ring_head = head;

    /* Invoke driver capture callback with raw data */
    if (c->capture_cb) {
        int avail = head - c->ring_tail;
        if (avail < 0) avail += c->ring_size;
        /* Pass the raw frames directly from the ISR buffer */
        c->capture_cb(src, (int)frames, c->capture_arg);
    }
}

static inline int ring_available(const struct adc_ctx *c)
{
    int avail = c->ring_head - c->ring_tail;
    if (avail < 0) avail += c->ring_size;
    return avail;
}

static int ring_read(struct adc_ctx *c, int16_t *dst, int count)
{
    int avail = ring_available(c);
    if (count > avail) count = avail;
    int tail = c->ring_tail;
    for (int i = 0; i < count; i++) {
        dst[i] = c->ring_buf[tail];
        tail = (tail + 1) % c->ring_size;
    }
    c->ring_tail = tail;
    return count;
}

static int adc_open(void *ctx)
{
    struct adc_ctx *c = ctx;

    if (!c->dev) {
        c->dev = lisa_device_get("audio0");
        if (!c->dev) {
            LISA_LOGE(TAG, "failed to get audio0 device");
            return -ENODEV;
        }
    }

    c->ring_size = ADC_RING_SIZE;
    c->ring_buf = lisa_mem_alloc(c->ring_size * sizeof(int16_t));
    if (!c->ring_buf) {
        LISA_LOGE(TAG, "failed to alloc ring buffer");
        return -ENOMEM;
    }
    c->ring_head = 0;
    c->ring_tail = 0;

    c->lock = lisa_mutex_create();
    if (!c->lock) {
        LISA_LOGE(TAG, "failed to create mutex");
        lisa_mem_free(c->ring_buf);
        c->ring_buf = NULL;
        return -ENOMEM;
    }

    c->active = true;
    int ret = lisa_audio_register_callback(c->dev, adc_audio_cb, c);
    if (ret != 0) {
        LISA_LOGE(TAG, "register callback failed: %d", ret);
        c->active = false;
        lisa_mutex_delete(c->lock);
        c->lock = NULL;
        lisa_mem_free(c->ring_buf);
        c->ring_buf = NULL;
        return ret;
    }

    LISA_LOGI(TAG, "opened");
    return 0;
}

static void adc_close(void *ctx)
{
    struct adc_ctx *c = ctx;
    c->active = false;

    if (c->dev) {
        lisa_audio_unregister_callback(c->dev, adc_audio_cb);
    }
    if (c->lock) {
        lisa_mutex_delete(c->lock);
        c->lock = NULL;
    }
    if (c->ring_buf) {
        lisa_mem_free(c->ring_buf);
        c->ring_buf = NULL;
    }
    LISA_LOGI(TAG, "closed");
}

static int adc_read(void *ctx, int16_t *buf, int samples, int timeout_ms)
{
    struct adc_ctx *c = ctx;
    if (!c->active || !c->ring_buf) return -EINVAL;
    lisa_mutex_lock(c->lock, timeout_ms);
    int got = ring_read(c, buf, samples);
    lisa_mutex_unlock(c->lock);
    return got;
}

static int adc_get_hw_config(void *ctx, acmf_hw_config_t *cfg)
{
    (void)ctx;
    cfg->sample_rate = ADC_HW_RATE;
    cfg->channels = ADC_HW_CHANNELS;
    cfg->bits_per_sample = ADC_HW_BITS;
    return 0;
}

static int adc_set_capture_cb(void *ctx, acmf_card_capture_cb_t cb, void *arg)
{
    struct adc_ctx *c = ctx;
    c->capture_cb = cb;
    c->capture_arg = arg;
    return 0;
}

static const acmf_ops_t s_adc_ops = {
    .open = adc_open,
    .close = adc_close,
    .read = adc_read,
    .get_hw_config = adc_get_hw_config,
    .set_capture_cb = adc_set_capture_cb,
};

acmf_card_t *acmf_card_adc_init(void)
{
    memset(&s_adc_ctx, 0, sizeof(s_adc_ctx));
    return acmf_card_register("adc", ACMF_CAP_INPUT, 10, 0, &s_adc_ops, &s_adc_ctx);
}
```

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/card/card_adc.c
git commit -m "refactor(acmf): simplify ADC adapter, remove resampler"
```

---

### Task 6: Simplify I2S Adapter (`card_i2s.c`)

**Files:**
- Simplify: `src/middleware/acmf/card/card_i2s.c`

- [ ] **Step 1: Rewrite card_i2s.c**

Remove all resampler logic. Keep raw I2S read/write. Add `get_hw_config()`.

```c
/**
 * ACMF card adapter — I2S Slave RX/TX (input + output).
 * No resampling — handled by ACMF handle layer.
 */

#include "acmf.h"

#include <string.h>
#include <errno.h>

#include <lisa_device.h>
#include <lisa_i2s.h>

#define TAG "acmf_i2s"
#include <lisa_log.h>

#define I2S_HW_RATE          16000
#define I2S_HW_CHANNELS      1
#define I2S_HW_BITS          16
#define I2S_WRITE_TIMEOUT_MS 100

extern lisa_device_t *i2s_slave_get_device(void);

struct i2s_ctx {
    lisa_device_t *dev;
};

static struct i2s_ctx s_i2s_ctx;

static int i2s_open(void *ctx)
{
    struct i2s_ctx *c = ctx;
    c->dev = i2s_slave_get_device();
    if (!c->dev) {
        LISA_LOGE(TAG, "failed to get I2S slave device");
        return -ENODEV;
    }
    LISA_LOGI(TAG, "opened");
    return 0;
}

static void i2s_close(void *ctx)
{
    struct i2s_ctx *c = ctx;
    c->dev = NULL;
    LISA_LOGI(TAG, "closed");
}

static int i2s_write(void *ctx, const int16_t *data, int samples)
{
    struct i2s_ctx *c = ctx;
    if (!c->dev) return -EINVAL;

    uint32_t bytes = (uint32_t)samples * sizeof(int16_t);
    uint32_t cnt = (bytes + sizeof(uint32_t) - 1) / sizeof(uint32_t);
    int ret = lisa_i2s_write(c->dev, (uint32_t *)data, cnt, I2S_WRITE_TIMEOUT_MS);
    return (ret == 0) ? samples : ret;
}

static int i2s_read(void *ctx, int16_t *buf, int samples, int timeout_ms)
{
    struct i2s_ctx *c = ctx;
    if (!c->dev) return -EINVAL;

    uint8_t *dma_buf = NULL;
    uint32_t dma_len = 0;
    int ret = lisa_i2s_read(c->dev, &dma_buf, &dma_len, (uint32_t)timeout_ms);
    if (ret != 0 || dma_buf == NULL || dma_len == 0) {
        return (ret != 0) ? ret : 0;
    }

    int raw_samples = (int)(dma_len / sizeof(int16_t));
    int to_copy = (raw_samples < samples) ? raw_samples : samples;
    memcpy(buf, dma_buf, to_copy * sizeof(int16_t));
    return to_copy;
}

static int i2s_get_hw_config(void *ctx, acmf_hw_config_t *cfg)
{
    (void)ctx;
    cfg->sample_rate = I2S_HW_RATE;
    cfg->channels = I2S_HW_CHANNELS;
    cfg->bits_per_sample = I2S_HW_BITS;
    return 0;
}

static const acmf_ops_t s_i2s_ops = {
    .open = i2s_open,
    .close = i2s_close,
    .write = i2s_write,
    .read = i2s_read,
    .get_hw_config = i2s_get_hw_config,
};

acmf_card_t *acmf_card_i2s_init(void)
{
    memset(&s_i2s_ctx, 0, sizeof(s_i2s_ctx));
    return acmf_card_register("i2s", ACMF_CAP_INPUT | ACMF_CAP_OUTPUT, 5, 5,
                              &s_i2s_ops, &s_i2s_ctx);
}
```

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/card/card_i2s.c
git commit -m "refactor(acmf): simplify I2S adapter, remove resamplers"
```

---

### Task 7: Simplify BT Adapter (`card_bt.c`)

**Files:**
- Simplify: `src/middleware/acmf/card/card_bt.c`

- [ ] **Step 1: Rewrite card_bt.c**

Remove resampler, remove mono→stereo conversion (handle layer manages this). Add `get_hw_config()` that returns current BT rate/channels based on profile. Keep vintf lifecycle and HFP ring buffer.

Key changes:
- `bt_open()`: no `cfg` parameter, no resampler creation, no stereo buffer
- `bt_write()`: write raw data directly to vintf
- `bt_get_hw_config()`: A2DP → `{48000, 2, 16}`, HFP → `{16000, 1, 16}`
- `close()` returns void
- Remove all `audio_resample.h` usage

```c
/**
 * ACMF card adapter — Bluetooth unified card.
 * No resampling or channel conversion — handled by ACMF handle layer.
 */

#include "acmf.h"
#include "acmf_bt.h"
#include "bt_audio_interface_virtual.h"

#include <string.h>
#include <errno.h>

#include <lisa_mem.h>
#include <lisa_semaphore.h>

#define TAG "acmf_bt"
#include <lisa_log.h>

#define BT_A2DP_RATE 48000
#define BT_HFP_RATE  16000

#define HFP_RING_SIZE        3200
#define VINTF_OPEN_TIMEOUT_MS 5000

extern bt_audio_error_t bt_vintf_set_encode_mode(bool encode_pcm);

struct bt_ctx {
    int profile;
    bool vintf_opened;
    int bt_channels;
    int bt_sample_rate;
    lisa_semaphore_t *open_sem;

    /* HFP capture ring buffer */
    int16_t *hfp_ring;
    volatile int hfp_head;
    volatile int hfp_tail;
    int hfp_ring_size;
    lisa_semaphore_t *hfp_sem;
};

static struct bt_ctx s_bt_ctx;

/* Ring buffer helpers */
static inline int ring_avail(const struct bt_ctx *c)
{
    int avail = c->hfp_head - c->hfp_tail;
    if (avail < 0) avail += c->hfp_ring_size;
    return avail;
}

static inline int ring_free(const struct bt_ctx *c)
{
    return c->hfp_ring_size - 1 - ring_avail(c);
}

static void hfp_capture_cb(const void *buffer, size_t size, void *user_data)
{
    struct bt_ctx *c = user_data;
    if (!c->hfp_ring) return;

    int samples = (int)(size / sizeof(int16_t));
    const int16_t *src = buffer;
    int free_cnt = ring_free(c);
    if (samples > free_cnt) samples = free_cnt;

    int head = c->hfp_head;
    for (int i = 0; i < samples; i++) {
        c->hfp_ring[head] = src[i];
        if (++head >= c->hfp_ring_size) head = 0;
    }
    c->hfp_head = head;

    if (c->hfp_sem) lisa_semaphore_give(c->hfp_sem);
}

static void on_vintf_open_complete(bt_audio_format_t format)
{
    LISA_LOGI(TAG, "vintf opened: rate=%u ch=%u", format.sample_rate, format.channels);
    s_bt_ctx.bt_channels = format.channels;
    s_bt_ctx.bt_sample_rate = format.sample_rate;
    s_bt_ctx.vintf_opened = true;
    if (s_bt_ctx.open_sem) lisa_semaphore_give(s_bt_ctx.open_sem);
}

static int bt_open(void *ctx)
{
    struct bt_ctx *c = ctx;
    int ret;

#if defined(CONFIG_ACMF_BT_PROFILE)
    c->profile = acmf_bt_get_profile();
#else
    c->profile = 0;
#endif

    /* HFP: allocate capture ring buffer */
    if (c->profile == 1) {
        c->hfp_ring_size = HFP_RING_SIZE;
        c->hfp_ring = lisa_mem_alloc(c->hfp_ring_size * sizeof(int16_t));
        if (!c->hfp_ring) { ret = -ENOMEM; goto fail; }
        c->hfp_head = 0;
        c->hfp_tail = 0;
        c->hfp_sem = lisa_semaphore_create(1);
        if (!c->hfp_sem) {
            lisa_mem_free(c->hfp_ring);
            c->hfp_ring = NULL;
            ret = -ENOMEM;
            goto fail;
        }
    }

    /* Open vintf profile */
    c->open_sem = lisa_semaphore_create(1);
    if (!c->open_sem) { ret = -ENOMEM; goto fail_hfp; }

    c->vintf_opened = false;

    if (c->profile == 1) {
        vintf_open_info_t info = {
            .type = VINTF_PROFILE_CAPTURE,
            .open_complete_callback = on_vintf_open_complete,
            .audio_data_callback = hfp_capture_cb,
            .user_data = c,
        };
        bt_audio_error_t err = vintf_profile_open(&info);
        if (err != BT_AUDIO_OK) { ret = -EIO; goto fail_sem; }
    } else {
        bt_vintf_set_encode_mode(true);
        vintf_open_info_t info = {
            .type = VINTF_PROFILE_PLAYBACK,
            .open_complete_callback = on_vintf_open_complete,
        };
        bt_audio_error_t err = vintf_profile_open(&info);
        if (err != BT_AUDIO_OK) { ret = -EIO; goto fail_sem; }
    }

    lisa_err_t sem_ret = lisa_semaphore_take(c->open_sem, VINTF_OPEN_TIMEOUT_MS);
    lisa_semaphore_delete(c->open_sem);
    c->open_sem = NULL;

    if (sem_ret != 0 || !c->vintf_opened) {
        LISA_LOGE(TAG, "vintf open timeout");
        vintf_profile_close();
        ret = -ETIMEDOUT;
        goto fail_hfp;
    }

    LISA_LOGI(TAG, "opened (rate=%d, ch=%d, profile=%s)",
              c->bt_sample_rate, c->bt_channels,
              c->profile == 1 ? "HFP" : "A2DP");
    return 0;

fail_sem:
    lisa_semaphore_delete(c->open_sem);
    c->open_sem = NULL;
fail_hfp:
    if (c->hfp_sem) { lisa_semaphore_delete(c->hfp_sem); c->hfp_sem = NULL; }
    if (c->hfp_ring) { lisa_mem_free(c->hfp_ring); c->hfp_ring = NULL; }
fail:
    return ret;
}

static void bt_close(void *ctx)
{
    struct bt_ctx *c = ctx;

    if (c->vintf_opened) {
        vintf_profile_close();
        c->vintf_opened = false;
    }
    c->bt_channels = 0;
    c->bt_sample_rate = 0;

    if (c->hfp_sem) { lisa_semaphore_delete(c->hfp_sem); c->hfp_sem = NULL; }
    if (c->hfp_ring) {
        lisa_mem_free(c->hfp_ring);
        c->hfp_ring = NULL;
        c->hfp_ring_size = 0;
        c->hfp_head = 0;
        c->hfp_tail = 0;
    }

    LISA_LOGI(TAG, "closed");
}

static int bt_write(void *ctx, const int16_t *data, int samples)
{
    struct bt_ctx *c = ctx;
    if (!c->vintf_opened) return -EIO;

    int ret = vintf_playback_write(data, (size_t)samples * sizeof(int16_t));
    return (ret < 0) ? ret : samples;
}

static int bt_read(void *ctx, int16_t *buf, int samples, int timeout_ms)
{
    struct bt_ctx *c = ctx;
    if (c->profile != 1 || !c->hfp_ring) return -ENOTSUP;

    int avail = ring_avail(c);
    if (avail == 0) {
        lisa_semaphore_take(c->hfp_sem, timeout_ms);
        avail = ring_avail(c);
        if (avail == 0) return 0;
    }

    int to_read = (samples < avail) ? samples : avail;
    int tail = c->hfp_tail;
    for (int i = 0; i < to_read; i++) {
        buf[i] = c->hfp_ring[tail];
        if (++tail >= c->hfp_ring_size) tail = 0;
    }
    c->hfp_tail = tail;
    return to_read;
}

static int bt_get_hw_config(void *ctx, acmf_hw_config_t *cfg)
{
    struct bt_ctx *c = ctx;
    if (c->bt_sample_rate > 0) {
        cfg->sample_rate = c->bt_sample_rate;
        cfg->channels = c->bt_channels;
    } else {
        /* Fallback before vintf negotiation */
        cfg->sample_rate = (c->profile == 1) ? BT_HFP_RATE : BT_A2DP_RATE;
        cfg->channels = (c->profile == 1) ? 1 : 2;
    }
    cfg->bits_per_sample = 16;
    return 0;
}

static const acmf_ops_t s_bt_ops = {
    .open = bt_open,
    .close = bt_close,
    .write = bt_write,
    .read = bt_read,
    .get_hw_config = bt_get_hw_config,
};

void acmf_card_bt_init(void)
{
    memset(&s_bt_ctx, 0, sizeof(s_bt_ctx));
}

acmf_card_t *acmf_card_bt_register(acmf_cap_t caps)
{
    return acmf_card_register("bluetooth", caps, 20, 20, &s_bt_ops, &s_bt_ctx);
}
```

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/card/card_bt.c
git commit -m "refactor(acmf): simplify BT adapter, remove resampler and stereo conversion"
```

---

### Task 8: Update BT Coordination Layer (`acmf_bt.c`)

**Files:**
- Update: `src/middleware/acmf/acmf_bt.c`

- [ ] **Step 1: Update acmf_bt.c**

No API changes needed — `acmf_bt_set_profile()` already calls `acmf_card_update_caps()` which now handles hw_config refresh and resampler rebuild internally. The file is already compatible.

Verify no compilation issues.

- [ ] **Step 2: Commit (if changes needed)**

```bash
git add src/middleware/acmf/acmf_bt.c
git commit -m "refactor(acmf): verify acmf_bt.c compatibility with new API"
```

---

### Task 9: Update Kconfig

**Files:**
- Update: `src/middleware/acmf/Kconfig`

- [ ] **Step 1: Update Kconfig**

Remove:
- `ACMF_DEFAULT_SAMPLE_RATE`
- `ACMF_DEFAULT_CHANNELS`
- `ACMF_DEFAULT_BITS`
- `ACMF_CAPTURE_MAX_CBS`
- `ACMF_CAPTURE_STACK_SIZE`

Add:
- `ACMF_MAX_HANDLES` (default 16)

Keep everything else.

```
menu "Audio Card Management Framework"

config ACMF
    bool "Enable Audio Card Management Framework"
    default n

if ACMF

config ACMF_MAX_CARDS
    int "Maximum registered audio cards"
    default 8

config ACMF_MAX_HANDLES
    int "Maximum open handles"
    default 16

config ACMF_MAX_OUTPUTS
    int "Maximum simultaneous loopback output handles"
    default 4

config ACMF_LOOPBACK_STACK_SIZE
    int "Loopback thread stack size"
    default 2048

config ACMF_LOOPBACK_BUF_SAMPLES
    int "Loopback buffer size in samples"
    default 512

config ACMF_CAPTURE_BUF_SAMPLES
    int "Capture callback buffer size in samples"
    default 512

config ACMF_CARD_ADC
    bool "Enable built-in ADC card adapter"
    default y

config ACMF_CARD_DAC
    bool "Enable built-in DAC card adapter"
    default y

config ACMF_CARD_I2S
    bool "Enable built-in I2S card adapter"
    default y

config ACMF_CARD_BT
    bool "Enable built-in Bluetooth card adapter"
    default y

config ACMF_BT_PROFILE
    bool "Enable Bluetooth profile switching (A2DP/HFP)"
    default y
    depends on ACMF_CARD_BT

endif

endmenu
```

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/Kconfig
git commit -m "refactor(acmf): update Kconfig, remove bus format configs, add MAX_HANDLES"
```

---

### Task 10: Update CMakeLists.txt

**Files:**
- Update: `src/middleware/acmf/CMakeLists.txt`

- [ ] **Step 1: Update CMakeLists.txt**

Always include `audio_resample.c` since it's now used by the core `acmf.c` (handle-layer resampling).

```cmake
if(CONFIG_ACMF)

listenai_library_named(audio_manager)

listenai_library_sources(
    acmf.c
    utils/audio_resample.c
)

if(CONFIG_ACMF_CARD_ADC)
    listenai_library_sources(card/card_adc.c)
endif()

if(CONFIG_ACMF_CARD_DAC)
    listenai_library_sources(card/card_dac.c)
endif()

if(CONFIG_ACMF_CARD_I2S)
    listenai_library_sources(card/card_i2s.c)
endif()

if(CONFIG_ACMF_CARD_BT)
    listenai_library_sources(card/card_bt.c)
endif()

if(CONFIG_ACMF_BT_PROFILE)
    listenai_library_sources(acmf_bt.c)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/utils
)

endif()
```

- [ ] **Step 2: Commit**

```bash
git add src/middleware/acmf/CMakeLists.txt
git commit -m "refactor(acmf): always include audio_resample.c in core build"
```

---

### Task 11: Migrate Callers

**Files:**
- Migrate: `src/category/comm/pdk_player_comm.c`
- Migrate: `src/server/lschat_server/wakeup/app_wakeup.c`

- [ ] **Step 1: Migrate pdk_player_comm.c**

Change (lines 24-39):
```c
#if CONFIG_ACMF
#include "acmf.h"

static void audio_play_acmf_output(char *data, int size)
{
    static acmf_handle_t *handle = NULL;
    if (handle == NULL) {
        acmf_config_t fmt = {.sample_rate = 16000, .channels = 1, .bits_per_sample = 16};
        handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &fmt);
        if (!handle) {
            LOGE("failed to open default output handle");
            return;
        }
    }
    acmf_handle_write(handle, (int16_t *)data, size / 2);
}
#endif
```

- [ ] **Step 2: Migrate app_wakeup.c**

Change (lines 440-463):
```c
#if CONFIG_ACMF
    acmf_init();
#if CONFIG_ACMF_CARD_ADC
    acmf_card_adc_init();
#endif
#if CONFIG_ACMF_CARD_DAC
    acmf_card_dac_init();
#endif

    acmf_config_t fmt = {.sample_rate = 16000, .channels = 1, .bits_per_sample = 16};
    acmf_handle_t *adc = acmf_handle_open("adc", ACMF_CAP_INPUT, &fmt);
    if (!adc) {
        LISA_LOGE(TAG, "Failed to open ACMF adc handle");
        return -1;
    }

    ret = acmf_handle_capture_register(adc, acmf_capture_cb, NULL);
    if (ret != 0) {
        LISA_LOGE(TAG, "Failed to register ACMF capture cb: %d", ret);
        return ret;
    }
    LISA_LOGI(TAG, "ACMF capture callback registered");
```

- [ ] **Step 3: Commit**

```bash
git add src/category/comm/pdk_player_comm.c src/server/lschat_server/wakeup/app_wakeup.c
git commit -m "refactor(acmf): migrate callers to new handle-based API"
```

---

### Task 12: Migrate Shell Commands (`src/shell/cmd/acmf.c`)

**Files:**
- Migrate: `src/shell/cmd/acmf.c`

- [ ] **Step 1: Rewrite shell acmf.c**

All commands need migration:
- Replace `acmf_card_t *` with `acmf_handle_t *`
- Replace `acmf_card_open()` with `acmf_handle_open()` + format
- Replace `acmf_card_write()` with `acmf_handle_write()`
- Replace `acmf_card_close()` with `acmf_handle_close()`
- Replace `acmf_card_capture_register/unregister()` with `acmf_handle_capture_register/unregister()`
- Replace `acmf_get_format()` with hardcoded 16kHz format (default for shell testing)
- Remove bus format display from `acmf_cards` command

Key pattern for each command:

```c
acmf_config_t fmt = {.sample_rate = 16000, .channels = 1, .bits_per_sample = 16};
acmf_handle_t *handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &fmt);
// ... use acmf_handle_write / acmf_handle_read ...
acmf_handle_close(handle);
```

For capture:
```c
acmf_handle_t *handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_INPUT, &fmt);
acmf_handle_capture_register(handle, rec_capture_cb, NULL);
// ... wait ...
acmf_handle_capture_unregister(handle);
acmf_handle_close(handle);
```

For `acmf_cards` command — remove bus format line, keep card listing.

- [ ] **Step 2: Commit**

```bash
git add src/shell/cmd/acmf.c
git commit -m "refactor(acmf): migrate shell commands to handle-based API"
```

---

### Task 13: Build Verification

- [ ] **Step 1: Clean build**

```bash
./build.sh -S ./apps/arcs-evb -C 2>&1 | tail -30
```

Expected: Build succeeds with no errors.

- [ ] **Step 2: Fix any compilation errors**

Address compiler errors, missing includes, type mismatches.

- [ ] **Step 3: Final commit**

```bash
git add -u
git commit -m "refactor(acmf): fix compilation issues from per-handle format refactor"
```
