#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include "cJSON.h"
#include "mcp.h"
#include "sysheap.h"
#include "yuba_common.h"
#include "yuba_device_status.h"
#include "audio_out.h"
#include "player_mgr.h"

#define TAG "mcp_tool_device_status"
#include "lisa_log.h"

static yuba_device_status_t g_yuba_status = {
    .temperature = INT32_MIN,
    .humidity = -1,
};

yuba_device_status_t *yuba_device_status_get(void)
{
    return &g_yuba_status;
}

void yuba_device_status_set_power(bool on)
{
    g_yuba_status.power_on = on;
    if (!on) {
        g_yuba_status.mode_type = YUBA_MODE_NONE;
        memset(&g_yuba_status.mode, 0, sizeof(yuba_feature_t));
        memset(g_yuba_status.lights, 0, sizeof(g_yuba_status.lights));
    }
}

void yuba_device_status_set_mode(yuba_mode_type_t type, const yuba_feature_t *feature)
{
    if (type == YUBA_MODE_NONE || type >= YUBA_MODE_MAX) {
        g_yuba_status.mode_type = YUBA_MODE_NONE;
        memset(&g_yuba_status.mode, 0, sizeof(yuba_feature_t));
        return;
    }
    g_yuba_status.mode_type = type;
    g_yuba_status.mode = *feature;
    g_yuba_status.mode.active = true;
}

void yuba_device_status_set_light(yuba_light_type_t type, const yuba_feature_t *feature)
{
    if (type >= YUBA_LIGHT_MAX) {
        return;
    }
    g_yuba_status.lights[type] = *feature;
}

void yuba_device_status_set_env(int temperature, int humidity)
{
    g_yuba_status.temperature = temperature;
    g_yuba_status.humidity = humidity;
}

static const char *wind_direction_str(int dir)
{
    switch (dir) {
    case 1:  return "开启";
    case 0:  return "关闭";
    case -1: return "暂停";
    default: return "未知";
    }
}

static const char *mode_type_label(yuba_mode_type_t type)
{
    switch (type) {
    case YUBA_MODE_HEATING:    return "取暖";
    case YUBA_MODE_BLOW_WIND:  return "吹风";
    case YUBA_MODE_VENTILATE:  return "换气";
    case YUBA_MODE_DRY:        return "干燥";
    case YUBA_MODE_DEODORIZE:  return "除臭";
    default:                   return NULL;
    }
}

static const char *light_type_label(yuba_light_type_t type)
{
    switch (type) {
    case YUBA_LIGHT_MAIN:  return "照明";
    case YUBA_LIGHT_EXT:   return "外接灯光";
    case YUBA_LIGHT_NIGHT: return "小夜灯";
    default:               return NULL;
    }
}

static int snprint_status(char *buf, int size)
{
    int offset = 0;
    yuba_device_status_t *s = &g_yuba_status;

#define APPEND(fmt, ...) \
    do { \
        int n = snprintf(buf + offset, size - offset, fmt, ##__VA_ARGS__); \
        if (n > 0) offset += n; \
    } while (0)

    APPEND("## 当前浴霸状态\n");

    /* 模式（功能之间互斥） */
    const char *label = mode_type_label(s->mode_type);
    yuba_feature_t *m = &s->mode;

    APPEND("### 模式\n");
    if (s->mode_type == YUBA_MODE_NONE) {
        APPEND("#### %s\n", "待机");
    } else {
        APPEND("#### %s\n", label);
        if (m->wind_direction != INT32_MIN) {
            APPEND("- 风向：%s\n", wind_direction_str(m->wind_direction));
        }
        if (m->wind_speed > 0) {
            APPEND("- 风速：%d档\n", m->wind_speed);
        }
        if (m->temperature > 0) {
            APPEND("- 温度：%d度\n", m->temperature);
        }
    }

    /* 灯光（只上报已打开的，功能之间不互斥） */
    bool has_light = false;
    for (int i = 0; i < YUBA_LIGHT_MAX; i++) {
        if (s->lights[i].active) {
            has_light = true;
            break;
        }
    }
    if (has_light) {
        APPEND("### 灯光\n");
        for (int i = 0; i < YUBA_LIGHT_MAX; i++) {
            yuba_feature_t *l = &s->lights[i];
            if (!l->active) {
                continue;
            }
            APPEND("#### %s\n", light_type_label(i));
            APPEND("- 名称：%s\n", l->name[0] ? l->name : "常规");
            if (l->brightness > 0) {
                APPEND("- 亮度：%d\n", l->brightness);
            }
        }
    }

    /* 环境信息 */
    APPEND("### 环境信息\n");
    if (s->temperature != INT32_MIN) {
        APPEND("- 温度：%d\n", s->temperature);
    } else {
        APPEND("- 温度：未知\n");
    }
    if (s->humidity >= 0 && s->humidity <= 100) {
        APPEND("- 湿度：%d\n", s->humidity);
    } else {
        APPEND("- 湿度：未知\n");
    }

#undef APPEND
    return offset;
}

static cJSON *device_status_list(const char *name)
{
    cJSON *tool = mcp_tool_list_info_create_default(name,
        "设备状态查询工具，不处理设置或调节。");
    if (!tool) {
        return NULL;
    }

    cJSON *query_type_property = cJSON_CreateObject();
    cJSON_AddStringToObject(query_type_property, "type", "string");
    cJSON_AddStringToObject(query_type_property, "description",
        "audio_volume=当前音量；audio_playback=当前播放内容或状态；bath_heater_status=当前浴霸功能、模式或设备状态。");
    cJSON *query_type_enum = cJSON_CreateArray();
    cJSON_AddItemToArray(query_type_enum, cJSON_CreateString("audio_volume"));
    cJSON_AddItemToArray(query_type_enum, cJSON_CreateString("audio_playback"));
    cJSON_AddItemToArray(query_type_enum, cJSON_CreateString("bath_heater_status"));
    cJSON_AddItemToObject(query_type_property, "enum", query_type_enum);
    mcp_tool_info_add_json_property(tool, "query_type", query_type_property, true);

    return tool;
}

static cJSON *make_text_result(const char *name, const char *text)
{
    cJSON *result = mcp_tool_call_result_create(name);
    if (!result) {
        return NULL;
    }

    cJSON *content_array = cJSON_CreateArray();
    cJSON *content_item = cJSON_CreateObject();
    cJSON_AddStringToObject(content_item, "type", "text");
    cJSON_AddStringToObject(content_item, "text", text);
    cJSON_AddItemToArray(content_array, content_item);
    cJSON_AddItemToObject(result, "content", content_array);
    cJSON_AddBoolToObject(result, "isError", false);

    return result;
}

static cJSON *device_status_call(const char *id, const char *name, cJSON *args)
{
    const cJSON *query_type_json = mcp_tool_call_args_get(args, "query_type");
    if (!query_type_json || !cJSON_IsString(query_type_json)) {
        LOGE("query_type parameter not found or invalid");
        return make_text_result(name, "参数错误：缺少 query_type");
    }

    const char *query_type = query_type_json->valuestring;
    LOGI("Device status query: %s", query_type);

    if (strcmp(query_type, "audio_volume") == 0) {
        int volume = player_mgr_get_volume();
        char text[64];
        snprintf(text, sizeof(text), "当前音量为 %d", volume);
        return make_text_result(name, text);
    } else if (strcmp(query_type, "audio_playback") == 0) {
        audio_out_t *item = psram_malloc(sizeof(audio_out_t));
        if (item == NULL) {
            return make_text_result(name, "查询失败");
        }

        if (player_mgr_curr_play_item_get(CONTENT, item) == 0) {
            LOGI("item info, name: %s, id:%s, url:%s", item->m_name, item->mid, item->m_url);
            char *text = psram_malloc(1024);
            if (!text) {
                psram_free(item);
                return make_text_result(name, "查询失败");
            }
            snprintf(text, 1024 - 1, "正在播放：%s", item->m_name);
            psram_free(item);
            return make_text_result(name, text);
        }

        return make_text_result(name, "当前没有正在播放的内容");
    } else if (strcmp(query_type, "bath_heater_status") == 0) {
        char *text = psram_malloc(1024);
        if (!text) {
            return make_text_result(name, "查询失败");
        }
        snprint_status(text, 1024);
        cJSON *result = make_text_result(name, text);
        psram_free(text);
        return result;
    }

    return make_text_result(name, "不支持的查询类型");
}

MCP_TOOL_DEFINE(get_device_status, device_status_list, device_status_call);
