#include "eq_cdc_protocol.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifndef EQ_CDC_PROTOCOL_UNIT_TEST
#include "app_usb_cdc.h"
#include "tunner_audio_play.h"
#define TAG "eq_cdc"
#include "lisa_log.h"
#else
extern int app_usb_cdc_send_raw(const uint8_t *data, uint32_t len);
extern int tunner_audio_play_set_param(const void *param, uint32_t len);
extern uint32_t tunner_audio_play_get_sample_rate(void);
#define LISA_LOGI(tag, fmt, ...) ((void)0)
#define LISA_LOGW(tag, fmt, ...) ((void)0)
#define LISA_LOGE(tag, fmt, ...) ((void)0)
#endif

#define EQ_PROTO_FTAGL              0x58
#define EQ_PROTO_FTAGH              0x46
#define EQ_PROTO_TYPE_CMD           0xF0
#define EQ_PROTO_TYPE_RESP          0xFF
#define EQ_PROTO_REG_DEFAULT        0x00

#define EQ_PROTO_CMD_LINK           0x01
#define EQ_PROTO_CMD_UNLINK         0x02
#define EQ_PROTO_CMD_SET_PARAM      0x03
#define EQ_PROTO_CMD_GET_PARAM      0x04
#define EQ_PROTO_CMD_SET_CFG_GROUP  0x05
#define EQ_PROTO_CMD_USE_GROUP      0x06

#define EQ_PROTO_RESP_STATE         0xF1
#define EQ_PROTO_RESP_PARAM         0xF2
#define EQ_PROTO_RESP_SAMPLE_RATE   0x01

#ifndef EQ_PARAM_BIN_PATH
#define EQ_PARAM_BIN_PATH           "/SD:/eq/eq_param.bin"
#endif

#define EQ_PARAM_DRC                0x01
#define EQ_PARAM_EQ                 0x02
#define EQ_PARAM_GAIN               0x03
#define EQ_PARAM_BASS               0x04
#define EQ_PARAM_TREBLE             0x05

#define EQ_DEFAULT_SAMPLE_RATE      16000.0f
#define EQ_BANK_NUM                 10
#define EQ_DRC_DOT_NUM              7
#define EQ_FRAME_HEADER_SIZE        6
#define EQ_FRAME_MIN_SIZE           10
#define EQ_FRAME_MAX_SIZE           512
#define EQ_STATUS_OK                0x00
#define EQ_STATUS_ERROR             0x01

typedef struct {
    int enable;
    float fs;
    float at;
    float rt;
    int type;
    float rms;
    int seg;
    struct {
        float x;
        float y;
        float w;
    } __attribute__((packed)) dots[EQ_DRC_DOT_NUM];
} __attribute__((packed)) eq_wire_drc_t;

typedef struct {
    int enable;
    struct {
        int enable;
        int type;
        float sr;
        float q;
        float gain;
        float freq;
    } __attribute__((packed)) filters[EQ_BANK_NUM];
} __attribute__((packed)) eq_wire_peq_t;

typedef struct {
    int enable;
    float sample_rate;
    float volume;
} __attribute__((packed)) eq_wire_gain_t;

typedef struct {
    int enable;
    float fs;
    float gain;
    float freq;
} __attribute__((packed)) eq_wire_bass_t;

typedef struct {
    int enable;
    float fs;
    float gain;
    float freq;
} __attribute__((packed)) eq_wire_treble_t;

typedef struct {
    int enable;
    float fs;
    float gain;
    float freq;
} eq_audio_bass_t;

typedef eq_audio_bass_t eq_audio_treble_t;

typedef struct {
    unsigned char enable;
    unsigned char type;
    float sample_rate;
    float q;
    float gain;
    float freq;
} eq_audio_filter_t;

typedef struct {
    int enable;
    eq_audio_filter_t filters[EQ_BANK_NUM];
} eq_audio_peq_t;

typedef struct {
    float x;
    float y;
    float w;
} eq_audio_drc_dot_t;

typedef struct {
    int enable;
    float fs;
    float at;
    float rt;
    int type;
    float rms_time;
    int seg_num;
    eq_audio_drc_dot_t dots[EQ_DRC_DOT_NUM];
} eq_audio_drc_t;

typedef struct {
    int enable;
    float sample_rate;
    float volume;
} eq_audio_gain_t;

typedef struct {
    eq_audio_bass_t bass;
    eq_audio_treble_t treble;
    eq_audio_peq_t peq;
    eq_audio_drc_t drc;
    eq_audio_gain_t gain;
} eq_audio_param_t;

typedef char eq_audio_param_must_fit_t[
    (sizeof(eq_audio_param_t) <= EQ_FRAME_MAX_SIZE) ? 1 : -1];

typedef enum {
    EQ_RX_IDLE = 0,
    EQ_RX_TAGH,
    EQ_RX_LENL,
    EQ_RX_LENH,
    EQ_RX_UID,
    EQ_RX_LCHK,
    EQ_RX_BODY,
} eq_rx_state_t;

typedef struct {
    eq_rx_state_t state;
    uint8_t frame[EQ_FRAME_MAX_SIZE];
    uint16_t expected_len;
    uint16_t pos;
    uint8_t last_uid;
    bool linked;
    eq_audio_param_t param;
} eq_cdc_ctx_t;

static eq_cdc_ctx_t g_eq;

static uint8_t eq_neg_sum(const uint8_t *data, uint32_t len)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint8_t)(0u - sum);
}

static bool eq_sum_ok(const uint8_t *data, uint32_t len)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return ((uint8_t)sum) == 0;
}

static void eq_default_group(eq_audio_param_t *param)
{
    static const float freqs[EQ_BANK_NUM] = {
        26.0f, 40.0f, 63.0f, 80.0f, 125.0f,
        250.0f, 500.0f, 1000.0f, 2000.0f, 2500.0f,
    };

    memset(param, 0, sizeof(*param));
    param->bass.fs = EQ_DEFAULT_SAMPLE_RATE;
    param->bass.freq = 200.0f;
    param->treble.fs = EQ_DEFAULT_SAMPLE_RATE;
    param->treble.freq = 200.0f;
    param->gain.sample_rate = EQ_DEFAULT_SAMPLE_RATE;
    param->drc.fs = EQ_DEFAULT_SAMPLE_RATE;
    param->drc.at = 0.10f;
    param->drc.rt = 0.50f;
    param->drc.rms_time = 0.10f;
    param->drc.seg_num = 3;
    param->drc.dots[0].x = -100.0f;
    param->drc.dots[0].y = -97.0f;
    param->drc.dots[1].x = -48.0f;
    param->drc.dots[1].y = -45.0f;
    param->drc.dots[2].x = -24.0f;
    param->drc.dots[2].y = -21.0f;

    for (uint32_t i = 0; i < EQ_BANK_NUM; i++) {
        param->peq.filters[i].type = 3;
        param->peq.filters[i].sample_rate = EQ_DEFAULT_SAMPLE_RATE;
        param->peq.filters[i].q = 0.71f;
        param->peq.filters[i].freq = freqs[i];
    }
}

static int eq_load_param_file(eq_audio_param_t *param)
{
    eq_audio_param_t loaded;
    FILE *fp = fopen(EQ_PARAM_BIN_PATH, "rb");
    if (fp == NULL) {
        LISA_LOGI(TAG, "EQ param bin not found: %s", EQ_PARAM_BIN_PATH);
        return -1;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        LISA_LOGW(TAG, "seek EQ param bin end failed: %s", EQ_PARAM_BIN_PATH);
        fclose(fp);
        return -1;
    }

    long file_size = ftell(fp);
    if (file_size != (long)sizeof(*param)) {
        LISA_LOGW(TAG, "ignore EQ param bin %s, size %ld != %u",
                  EQ_PARAM_BIN_PATH, file_size, (unsigned int)sizeof(*param));
        fclose(fp);
        return -1;
    }

    if (fseek(fp, 0, SEEK_SET) != 0) {
        LISA_LOGW(TAG, "seek EQ param bin start failed: %s", EQ_PARAM_BIN_PATH);
        fclose(fp);
        return -1;
    }

    size_t read_len = fread(&loaded, 1, sizeof(loaded), fp);
    fclose(fp);
    if (read_len != sizeof(loaded)) {
        LISA_LOGW(TAG, "read EQ param bin failed: %u/%u",
                  (unsigned int)read_len, (unsigned int)sizeof(loaded));
        return -1;
    }

    memcpy(param, &loaded, sizeof(*param));
    LISA_LOGI(TAG, "loaded EQ param bin: %s, size %u",
              EQ_PARAM_BIN_PATH, (unsigned int)sizeof(*param));
    return 0;
}

static int eq_load_param_resource(eq_audio_param_t *param)
{
#if defined(CONFIG_EQ_PARAM_BIN_ADDRESS) && defined(CONFIG_EQ_PARAM_BIN_LENGTH) && \
    (CONFIG_EQ_PARAM_BIN_LENGTH > 0)
    eq_audio_param_t loaded;

    if (CONFIG_EQ_PARAM_BIN_LENGTH != sizeof(*param)) {
        LISA_LOGW(TAG, "ignore EQ param resource, size %u != %u",
                  (unsigned int)CONFIG_EQ_PARAM_BIN_LENGTH,
                  (unsigned int)sizeof(*param));
        return -1;
    }

    if ((uintptr_t)CONFIG_EQ_PARAM_BIN_ADDRESS == 0U) {
        LISA_LOGW(TAG, "ignore EQ param resource, address is 0");
        return -1;
    }

    memcpy(&loaded, (const void *)(uintptr_t)CONFIG_EQ_PARAM_BIN_ADDRESS,
           sizeof(loaded));
    memcpy(param, &loaded, sizeof(*param));
    LISA_LOGI(TAG, "loaded EQ param resource: addr=%p, size=%u",
              (const void *)(uintptr_t)CONFIG_EQ_PARAM_BIN_ADDRESS,
              (unsigned int)sizeof(*param));
    return 0;
#else
    (void)param;
    return -1;
#endif
}

void eq_cdc_protocol_init(void)
{
    int ret;

    memset(&g_eq, 0, sizeof(g_eq));
    g_eq.state = EQ_RX_IDLE;
    eq_default_group(&g_eq.param);

    ret = eq_load_param_resource(&g_eq.param);
    if (ret != 0) {
        ret = eq_load_param_file(&g_eq.param);
    }

    if (ret == 0) {
        (void)tunner_audio_play_set_param(&g_eq.param, sizeof(g_eq.param));
    }
}

bool eq_cdc_protocol_rx_active(void)
{
    return g_eq.state != EQ_RX_IDLE;
}

static void eq_rx_reset(void)
{
    g_eq.state = EQ_RX_IDLE;
    g_eq.expected_len = 0;
    g_eq.pos = 0;
}

static int eq_send_frame(uint8_t cmd, const uint8_t *payload, uint32_t payload_len)
{
    uint8_t frame[EQ_FRAME_MAX_SIZE];
    char dump[64];
    uint32_t dump_pos = 0;
    uint32_t body_len = 3 + payload_len + 1;
    uint32_t frame_len = EQ_FRAME_HEADER_SIZE + body_len;

    if (frame_len > sizeof(frame)) {
        return -1;
    }

    frame[0] = EQ_PROTO_FTAGL;
    frame[1] = EQ_PROTO_FTAGH;
    frame[2] = (uint8_t)(frame_len & 0xff);
    frame[3] = (uint8_t)((frame_len >> 8) & 0xff);
    frame[4] = g_eq.last_uid;
    frame[5] = eq_neg_sum(frame, 5);
    frame[6] = EQ_PROTO_TYPE_RESP;
    frame[7] = EQ_PROTO_REG_DEFAULT;
    frame[8] = cmd;
    if (payload_len > 0 && payload != NULL) {
        memcpy(&frame[9], payload, payload_len);
    }
    frame[9 + payload_len] = eq_neg_sum(&frame[6], 3 + payload_len);

    for (uint32_t i = 0; i < frame_len && dump_pos + 4 < sizeof(dump); i++) {
        int ret = snprintf(&dump[dump_pos], sizeof(dump) - dump_pos,
                           "%02x%s", frame[i], i + 1 < frame_len ? " " : "");
        if (ret <= 0) {
            break;
        }
        dump_pos += (uint32_t)ret;
    }
    dump[sizeof(dump) - 1] = '\0';
    LISA_LOGI(TAG, "TX EQ cmd 0x%02x len %u: %s",
              cmd, (unsigned int)frame_len, dump);

    int ret = app_usb_cdc_send_raw(frame, frame_len);
    if (ret != 0) {
        LISA_LOGE(TAG, "send EQ response cmd 0x%02x failed: %d", cmd, ret);
    } else {
        LISA_LOGI(TAG, "send EQ response cmd 0x%02x ok", cmd);
    }
    return ret;
}

static int eq_send_state(uint8_t state)
{
    return eq_send_frame(EQ_PROTO_RESP_STATE, &state, sizeof(state));
}

static int eq_send_sample_rate(void)
{
    float sr = (float)tunner_audio_play_get_sample_rate();
    return eq_send_frame(EQ_PROTO_RESP_SAMPLE_RATE, (const uint8_t *)&sr, sizeof(sr));
}

static int eq_send_param(uint8_t param_id);

static int eq_apply_current_param(void)
{
    return tunner_audio_play_set_param(&g_eq.param, sizeof(g_eq.param));
}

static int eq_set_param(uint8_t param_id, const uint8_t *data, uint32_t len)
{
    eq_audio_param_t *param = &g_eq.param;

    switch (param_id) {
    case EQ_PARAM_DRC: {
        if (len != sizeof(eq_wire_drc_t)) return -1;
        const eq_wire_drc_t *wire = (const eq_wire_drc_t *)data;
        param->drc.enable = wire->enable;
        param->drc.fs = wire->fs;
        param->drc.at = wire->at;
        param->drc.rt = wire->rt;
        param->drc.type = wire->type;
        param->drc.rms_time = wire->rms;
        param->drc.seg_num = wire->seg;
        for (uint32_t i = 0; i < EQ_DRC_DOT_NUM; i++) {
            param->drc.dots[i].x = wire->dots[i].x;
            param->drc.dots[i].y = wire->dots[i].y;
            param->drc.dots[i].w = wire->dots[i].w;
        }
        break;
    }
    case EQ_PARAM_EQ: {
        if (len != sizeof(eq_wire_peq_t)) return -1;
        const eq_wire_peq_t *wire = (const eq_wire_peq_t *)data;
        param->peq.enable = wire->enable;
        for (uint32_t i = 0; i < EQ_BANK_NUM; i++) {
            param->peq.filters[i].enable = (unsigned char)wire->filters[i].enable;
            param->peq.filters[i].type = (unsigned char)wire->filters[i].type;
            param->peq.filters[i].sample_rate = wire->filters[i].sr;
            param->peq.filters[i].q = wire->filters[i].q;
            param->peq.filters[i].gain = wire->filters[i].gain;
            param->peq.filters[i].freq = wire->filters[i].freq;
        }
        break;
    }
    case EQ_PARAM_GAIN: {
        if (len != sizeof(eq_wire_gain_t)) return -1;
        const eq_wire_gain_t *wire = (const eq_wire_gain_t *)data;
        param->gain.enable = wire->enable;
        param->gain.sample_rate = wire->sample_rate;
        param->gain.volume = wire->volume;
        break;
    }
    case EQ_PARAM_BASS: {
        if (len != sizeof(eq_wire_bass_t)) return -1;
        const eq_wire_bass_t *wire = (const eq_wire_bass_t *)data;
        param->bass.enable = wire->enable;
        param->bass.fs = wire->fs;
        param->bass.gain = wire->gain;
        param->bass.freq = wire->freq;
        break;
    }
    case EQ_PARAM_TREBLE: {
        if (len != sizeof(eq_wire_treble_t)) return -1;
        const eq_wire_treble_t *wire = (const eq_wire_treble_t *)data;
        param->treble.enable = wire->enable;
        param->treble.fs = wire->fs;
        param->treble.gain = wire->gain;
        param->treble.freq = wire->freq;
        break;
    }
    default:
        return -1;
    }

    return eq_apply_current_param();
}

static int eq_send_param(uint8_t param_id)
{
    uint8_t payload[1 + sizeof(eq_wire_peq_t)];
    eq_audio_param_t *param = &g_eq.param;
    uint32_t len = 1;

    payload[0] = param_id;
    switch (param_id) {
    case EQ_PARAM_DRC: {
        eq_wire_drc_t wire;
        wire.enable = param->drc.enable;
        wire.fs = param->drc.fs;
        wire.at = param->drc.at;
        wire.rt = param->drc.rt;
        wire.type = param->drc.type;
        wire.rms = param->drc.rms_time;
        wire.seg = param->drc.seg_num;
        for (uint32_t i = 0; i < EQ_DRC_DOT_NUM; i++) {
            wire.dots[i].x = param->drc.dots[i].x;
            wire.dots[i].y = param->drc.dots[i].y;
            wire.dots[i].w = param->drc.dots[i].w;
        }
        memcpy(&payload[1], &wire, sizeof(wire));
        len += sizeof(wire);
        break;
    }
    case EQ_PARAM_EQ: {
        eq_wire_peq_t wire;
        wire.enable = param->peq.enable;
        for (uint32_t i = 0; i < EQ_BANK_NUM; i++) {
            wire.filters[i].enable = param->peq.filters[i].enable;
            wire.filters[i].type = param->peq.filters[i].type;
            wire.filters[i].sr = param->peq.filters[i].sample_rate;
            wire.filters[i].q = param->peq.filters[i].q;
            wire.filters[i].gain = param->peq.filters[i].gain;
            wire.filters[i].freq = param->peq.filters[i].freq;
        }
        memcpy(&payload[1], &wire, sizeof(wire));
        len += sizeof(wire);
        break;
    }
    case EQ_PARAM_GAIN: {
        eq_wire_gain_t wire = {
            .enable = param->gain.enable,
            .sample_rate = param->gain.sample_rate,
            .volume = param->gain.volume,
        };
        memcpy(&payload[1], &wire, sizeof(wire));
        len += sizeof(wire);
        break;
    }
    case EQ_PARAM_BASS: {
        eq_wire_bass_t wire = {
            .enable = param->bass.enable,
            .fs = param->bass.fs,
            .gain = param->bass.gain,
            .freq = param->bass.freq,
        };
        memcpy(&payload[1], &wire, sizeof(wire));
        len += sizeof(wire);
        break;
    }
    case EQ_PARAM_TREBLE: {
        eq_wire_treble_t wire = {
            .enable = param->treble.enable,
            .fs = param->treble.fs,
            .gain = param->treble.gain,
            .freq = param->treble.freq,
        };
        memcpy(&payload[1], &wire, sizeof(wire));
        len += sizeof(wire);
        break;
    }
    default:
        return -1;
    }

    return eq_send_frame(EQ_PROTO_RESP_PARAM, payload, len);
}

static void eq_handle_frame(void)
{
    const uint8_t *body = &g_eq.frame[EQ_FRAME_HEADER_SIZE];
    uint32_t body_len = g_eq.expected_len - EQ_FRAME_HEADER_SIZE;
    uint8_t type = body[0];
    uint8_t reg = body[1];
    uint8_t cmd = body[2];
    const uint8_t *payload = &body[3];
    uint32_t payload_len = body_len - 4;
    int ret = -1;

    g_eq.last_uid = g_eq.frame[4];
    LISA_LOGI(TAG, "RX EQ cmd 0x%02x, payload_len %u",
              cmd, (unsigned int)payload_len);

    if (type != EQ_PROTO_TYPE_CMD || reg != EQ_PROTO_REG_DEFAULT) {
        eq_send_state(EQ_STATUS_ERROR);
        return;
    }

    switch (cmd) {
    case EQ_PROTO_CMD_LINK:
        if (payload_len == 0) {
            g_eq.linked = true;
            eq_send_state(EQ_STATUS_OK);
            eq_send_sample_rate();
            return;
        }
        break;
    case EQ_PROTO_CMD_UNLINK:
        if (payload_len == 0) {
            g_eq.linked = false;
            eq_send_state(EQ_STATUS_OK);
            return;
        }
        break;
    case EQ_PROTO_CMD_SET_PARAM:
        if (g_eq.linked && payload_len >= 1) {
            ret = eq_set_param(payload[0], &payload[1], payload_len - 1);
        }
        eq_send_state(ret == 0 ? EQ_STATUS_OK : EQ_STATUS_ERROR);
        return;
    case EQ_PROTO_CMD_GET_PARAM:
        if (g_eq.linked && payload_len == 1) {
            ret = eq_send_param(payload[0]);
            if (ret == 0) {
                eq_send_state(EQ_STATUS_OK);
                return;
            }
        }
        break;
    case EQ_PROTO_CMD_SET_CFG_GROUP:
        if (payload_len == 1 && payload[0] == 1) {
            eq_send_state(EQ_STATUS_OK);
            return;
        }
        break;
    case EQ_PROTO_CMD_USE_GROUP:
        if (payload_len == 1 && payload[0] == 1) {
            ret = eq_apply_current_param();
            eq_send_state(ret == 0 ? EQ_STATUS_OK : EQ_STATUS_ERROR);
            return;
        }
        break;
    default:
        break;
    }

    eq_send_state(EQ_STATUS_ERROR);
}

bool eq_cdc_protocol_try_start(uint8_t byte)
{
    if (g_eq.state != EQ_RX_IDLE || byte != EQ_PROTO_FTAGL) {
        return false;
    }

    g_eq.frame[0] = byte;
    g_eq.pos = 1;
    g_eq.state = EQ_RX_TAGH;
    return true;
}

void eq_cdc_protocol_rx_byte(uint8_t byte)
{
    if (g_eq.state == EQ_RX_IDLE) {
        (void)eq_cdc_protocol_try_start(byte);
        return;
    }

    if (g_eq.pos >= sizeof(g_eq.frame)) {
        eq_rx_reset();
        return;
    }

    g_eq.frame[g_eq.pos++] = byte;

    switch (g_eq.state) {
    case EQ_RX_TAGH:
        if (byte != EQ_PROTO_FTAGH) {
            eq_rx_reset();
        } else {
            g_eq.state = EQ_RX_LENL;
        }
        break;
    case EQ_RX_LENL:
        g_eq.expected_len = byte;
        g_eq.state = EQ_RX_LENH;
        break;
    case EQ_RX_LENH:
        g_eq.expected_len |= ((uint16_t)byte << 8);
        if (g_eq.expected_len < EQ_FRAME_MIN_SIZE ||
            g_eq.expected_len > EQ_FRAME_MAX_SIZE) {
            eq_rx_reset();
        } else {
            g_eq.state = EQ_RX_UID;
        }
        break;
    case EQ_RX_UID:
        g_eq.state = EQ_RX_LCHK;
        break;
    case EQ_RX_LCHK:
        if (!eq_sum_ok(g_eq.frame, EQ_FRAME_HEADER_SIZE)) {
            LISA_LOGW(TAG, "EQ header checksum failed");
            eq_rx_reset();
        } else {
            g_eq.state = EQ_RX_BODY;
        }
        break;
    case EQ_RX_BODY:
        if (g_eq.pos == g_eq.expected_len) {
            const uint8_t *body = &g_eq.frame[EQ_FRAME_HEADER_SIZE];
            uint32_t body_len = g_eq.expected_len - EQ_FRAME_HEADER_SIZE;
            if (body_len < 4 || !eq_sum_ok(body, body_len)) {
                g_eq.last_uid = g_eq.frame[4];
                LISA_LOGW(TAG, "EQ body checksum failed");
                eq_send_state(EQ_STATUS_ERROR);
            } else {
                eq_handle_frame();
            }
            eq_rx_reset();
        }
        break;
    case EQ_RX_IDLE:
    default:
        eq_rx_reset();
        break;
    }
}
