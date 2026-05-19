#include <stdbool.h>
#include <ctype.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "lisa_log.h"
#include "lisa_mem.h"

#include "mcp.h"
#include "stdio.h"
#include "sys/time.h"
#include "service_alarm.h"

#define TAG "MCP_ALARM"

/* AIUI闹钟意图枚举 */
enum {
    AIUI_ALARM_INTENT_UNKNOWN = 0,
    AIUI_ALARM_INTENT_CREATE,
    AIUI_ALARM_INTENT_CANCEL,
    AIUI_ALARM_INTENT_VIEW,
    AIUI_ALARM_INTENT_MAX,
};

/* AIUI闹钟槽位类型枚举 */
enum {
    AIUI_ALARM_SLOTS_ITEM_TYPE_ERROR = -1,
    AIUI_ALARM_SLOTS_ITEM_TYPE_UNKNOWN = 0,
    AIUI_ALARM_SLOTS_ITEM_TYPE_DATETIME,
    AIUI_ALARM_SLOTS_ITEM_TYPE_CONTENT,
    AIUI_ALARM_SLOTS_ITEM_TYPE_REPEAT,
    AIUI_ALARM_SLOTS_ITEM_TYPE_ALL,
};

/* 意图字符串映射 */
static const char *aiui_alarm_intent_strings[AIUI_ALARM_INTENT_MAX] = {
    [AIUI_ALARM_INTENT_CREATE] = "CREATE",
    [AIUI_ALARM_INTENT_CANCEL] = "CANCEL",
    [AIUI_ALARM_INTENT_VIEW] = "VIEW",
};

/* 将意图字符串转换为枚举值 */
static int alarm_aiui_intent_convert(const char *intent_string)
{
    if (!intent_string) {
        return AIUI_ALARM_INTENT_UNKNOWN;
    }

    for (int i = 0; i < AIUI_ALARM_INTENT_MAX; i++) {
        if (aiui_alarm_intent_strings[i] != NULL && strcmp(aiui_alarm_intent_strings[i], intent_string) == 0) {
            return i;
        }
    }

    return AIUI_ALARM_INTENT_UNKNOWN;
}

/* 将毫秒级别的时间表达式转换成相对秒数，例如“30秒后”“1分钟后” */
static bool parse_relative_interval(const char *string, int64_t *seconds_out)
{
    if (!string || !seconds_out) {
        return false;
    }

    const char *p = string;
    int64_t total = 0;
    bool found = false;

    while (*p) {
        if (isdigit((unsigned char)*p)) {
            int64_t number = 0;
            while (*p && isdigit((unsigned char)*p)) {
                number = number * 10 + (*p - '0');
                p++;
            }

            int64_t multiplier = 0;
            if (strncmp(p, "秒", sizeof("秒") - 1) == 0) {
                multiplier = 1;
                p += sizeof("秒") - 1;
            } else if (strncmp(p, "分钟", sizeof("分钟") - 1) == 0) {
                multiplier = 60;
                p += sizeof("分钟") - 1;
            } else if (strncmp(p, "分", sizeof("分") - 1) == 0) {
                multiplier = 60;
                p += sizeof("分") - 1;
            } else if (strncmp(p, "小时", sizeof("小时") - 1) == 0) {
                multiplier = 3600;
                p += sizeof("小时") - 1;
            } else if (strncmp(p, "时", sizeof("时") - 1) == 0) {
                multiplier = 3600;
                p += sizeof("时") - 1;
            } else if (strncmp(p, "天", sizeof("天") - 1) == 0) {
                multiplier = 86400;
                p += sizeof("天") - 1;
            }

            if (multiplier > 0) {
                total += number * multiplier;
                found = true;
            }
        } else {
            p++;
        }
    }

    if (found && total > 0) {
        *seconds_out = total;
        return true;
    }

    return false;
}

/* 解析datetime字符串为时间戳 */
static uint64_t parse_datetime_to_timestamp(const char *datetime_string)
{
    if (!datetime_string) {
        return 0;
    }

    struct tm tm = {0};

    extern char *strptime (const char *__restrict __s,
               const char *__restrict __fmt, struct tm *__tp);

    if (strptime(datetime_string, "%Y-%m-%dT%H:%M:%S", &tm)) {
        uint64_t timestamp = mktime(&tm);
        timestamp -= 60 * 60 * 8;
        LISA_LOGI(TAG, "parse precise time string:%s -> %llu", datetime_string, timestamp);
        return timestamp;
    }

    int64_t relative_secs = 0;
    if (parse_relative_interval(datetime_string, &relative_secs)) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        uint64_t timestamp = (uint64_t)tv.tv_sec + relative_secs;
        LISA_LOGI(TAG, "parse relative time string:%s -> +%llds -> %llu", datetime_string, relative_secs, timestamp);
        return timestamp;
    }

    return 0;
}

/* 解析单个slot项 */
static int parse_slot_item(cJSON *slot_item, char **datetime_out, char **content_out)
{
    if (!slot_item) {
        return AIUI_ALARM_SLOTS_ITEM_TYPE_ERROR;
    }

    cJSON *name = cJSON_GetObjectItem(slot_item, "name");
    const char *name_str = name && cJSON_IsString(name) ? name->valuestring : "unknown";
    LISA_LOGI(TAG, "parse slot item: name=%s", name_str);

    /* 检查name字段来判断slot类型 */
    if (strcmp(name_str, "datetime") == 0) {
        /* 优先解析normValue字段（JSON格式） */
        cJSON *norm_value = cJSON_GetObjectItem(slot_item, "normValue");
        if (norm_value && cJSON_IsString(norm_value)) {
            LISA_LOGI(TAG, "  normValue: %s", norm_value->valuestring);
            
            /* 解析normValue中的JSON */
            cJSON *norm_json = cJSON_Parse(norm_value->valuestring);
            if (norm_json) {
                /* 优先使用suggestDatetime，如果没有则使用datetime */
                cJSON *suggest_dt = cJSON_GetObjectItem(norm_json, "suggestDatetime");
                cJSON *dt = cJSON_GetObjectItem(norm_json, "datetime");
                
                const char *datetime_str = NULL;
                if (suggest_dt && cJSON_IsString(suggest_dt)) {
                    datetime_str = suggest_dt->valuestring;
                    LISA_LOGI(TAG, "  using suggestDatetime: %s", datetime_str);
                } else if (dt && cJSON_IsString(dt)) {
                    datetime_str = dt->valuestring;
                    LISA_LOGI(TAG, "  using datetime: %s", datetime_str);
                }
                
                if (datetime_str) {
                    *datetime_out = lisa_mem_alloc(strlen(datetime_str) + 1);
                    if (*datetime_out) {
                        strcpy(*datetime_out, datetime_str);
                    }
                }
                
                cJSON_Delete(norm_json);
                
                if (*datetime_out) {
                    return AIUI_ALARM_SLOTS_ITEM_TYPE_DATETIME;
                }
            }
        }
        
        /* 兼容旧格式：直接的datetime字段 */
        cJSON *datetime = cJSON_GetObjectItem(slot_item, "datetime");
        if (datetime && cJSON_IsString(datetime)) {
            *datetime_out = lisa_mem_alloc(strlen(datetime->valuestring) + 1);
            if (*datetime_out) {
                strcpy(*datetime_out, datetime->valuestring);
            }
            return AIUI_ALARM_SLOTS_ITEM_TYPE_DATETIME;
        }
    } else if (strcmp(name_str, "content") == 0) {
        /* 解析content/name */
        cJSON *value = cJSON_GetObjectItem(slot_item, "value");
        if (value && cJSON_IsString(value)) {
            *content_out = lisa_mem_alloc(strlen(value->valuestring) + 1);
            if (*content_out) {
                strcpy(*content_out, value->valuestring);
            }
            return AIUI_ALARM_SLOTS_ITEM_TYPE_CONTENT;
        }
    }

    /* 兼容旧格式：直接的content字段 */
    cJSON *content = cJSON_GetObjectItem(slot_item, "content");
    if (content && cJSON_IsString(content)) {
        *content_out = lisa_mem_alloc(strlen(content->valuestring) + 1);
        if (*content_out) {
            strcpy(*content_out, content->valuestring);
        }
        return AIUI_ALARM_SLOTS_ITEM_TYPE_CONTENT;
    }

    /* 解析repeat */
    if ((name_str && strcmp(name_str, "repeat") == 0) || (name_str && strstr(name_str, "repeat") != NULL)) {
        return AIUI_ALARM_SLOTS_ITEM_TYPE_REPEAT;
    }

    /* 解析property */
    cJSON *value = cJSON_GetObjectItem(slot_item, "value");
    if (value && cJSON_IsString(value) && strcmp(value->valuestring, "all") == 0) {
        return AIUI_ALARM_SLOTS_ITEM_TYPE_ALL;
    }

    return AIUI_ALARM_SLOTS_ITEM_TYPE_UNKNOWN;
}

/* 闹钟控制工具 - list函数 */
static cJSON *alarm_control_list(const char *name)
{
    cJSON *tool = mcp_tool_list_info_create_default(name, "闹钟提醒相关功能，支持闹钟提醒的创建、查询、删除操作。");
    if (!tool) {
        return NULL;
    }

    cJSON *properties = mcp_tool_info_properties_get(tool);
    if (!properties) {
        cJSON_Delete(tool);
        return NULL;
    }

    /* intent参数 */
    mcp_tool_info_add_property(tool, "intent", "闹钟意图，CREATE：新建提醒；CANCEL：取消提醒；VIEW：查询提醒；",
                               "string", true);

    /* slots参数 - 这是一个数组 */
    cJSON *slots_schema = cJSON_CreateObject();
    if (slots_schema) {
        cJSON_AddStringToObject(slots_schema, "type", "array");
        cJSON_AddStringToObject(slots_schema, "description", "语义槽");

        /* slots数组的items定义 */
        cJSON *items = cJSON_CreateObject();
        if (items) {
            cJSON_AddStringToObject(items, "type", "object");

            /* items的properties */
            cJSON *item_props = cJSON_CreateObject();
            if (item_props) {
                /* id */
                cJSON *id_prop = cJSON_CreateObject();
                cJSON_AddStringToObject(id_prop, "type", "integer");
                cJSON_AddStringToObject(id_prop, "description", "闹钟id");
                cJSON_AddItemToObject(item_props, "id", id_prop);

                /* name */
                cJSON *name_prop = cJSON_CreateObject();
                cJSON_AddStringToObject(name_prop, "type", "string");
                cJSON_AddStringToObject(name_prop, "description", "类别，取值为reminder(日程)/clock(闹钟)");
                cJSON_AddItemToObject(item_props, "name", name_prop);

                /* datetime */
                cJSON *datetime_prop = cJSON_CreateObject();
                cJSON_AddStringToObject(datetime_prop, "type", "string");
                cJSON_AddStringToObject(datetime_prop, "description", "提醒/闹钟的时间，参照通用时间说明");
                cJSON_AddItemToObject(item_props, "datetime", datetime_prop);

                /* content */
                cJSON *content_prop = cJSON_CreateObject();
                cJSON_AddStringToObject(content_prop, "type", "string");
                cJSON_AddStringToObject(content_prop, "description", "提醒内容, 如用户无明确提醒内容, 该值为\"\"");
                cJSON_AddItemToObject(item_props, "content", content_prop);

                /* repeat */
                cJSON *repeat_prop = cJSON_CreateObject();
                cJSON_AddStringToObject(repeat_prop, "type", "string");
                cJSON_AddStringToObject(repeat_prop, "description", "提醒的频率");
                cJSON_AddItemToObject(item_props, "repeat", repeat_prop);

                /* property */
                cJSON *property_prop = cJSON_CreateObject();
                cJSON_AddStringToObject(property_prop, "type", "string");
                cJSON_AddStringToObject(property_prop, "description", "日程属性（all|next|last）");
                cJSON_AddItemToObject(item_props, "property", property_prop);

                cJSON_AddItemToObject(items, "properties", item_props);

                /* required字段 */
                cJSON *required = cJSON_CreateArray();
                cJSON_AddItemToArray(required, cJSON_CreateString("name"));
                cJSON_AddItemToObject(items, "required", required);
            }

            cJSON_AddItemToObject(slots_schema, "items", items);
        }

        cJSON_AddItemToObject(properties, "slots", slots_schema);
    }

    return tool;
}

static cJSON *alarm_control_call(const char *id, const char *name, cJSON *args)
{
    /* 获取intent参数 */
    const cJSON *intent_json = mcp_tool_call_args_get(args, "intent");
    if (!intent_json || !cJSON_IsString(intent_json)) {
        LISA_LOGE(TAG, "intent parameter is required");
        return NULL;
    }

    const char *intent_str = intent_json->valuestring;
    int intent = alarm_aiui_intent_convert(intent_str);

    LISA_LOGI(TAG, "alarm control call: intent=%s(%d)", intent_str, intent);

    /* 获取slots参数 - 直接使用cJSON_GetObjectItem，不依赖mcp_tool_call_args_get */
    const cJSON *slots = cJSON_GetObjectItem(args, "slots");
    if (!slots || !cJSON_IsArray(slots)) {
        LISA_LOGE(TAG, "slots parameter is required and must be array");
        return NULL;
    }

    /* 解析slots数组 */
    char *datetime_string = NULL;
    char *content_string = NULL;
    int slot_type = AIUI_ALARM_SLOTS_ITEM_TYPE_UNKNOWN;
    bool has_repeat = false;
    bool has_all_property = false;

    int slots_size = cJSON_GetArraySize(slots);
    for (int i = 0; i < slots_size; i++) {
        cJSON *slot_item = cJSON_GetArrayItem(slots, i);
        char *temp_datetime = NULL;
        char *temp_content = NULL;

        slot_type = parse_slot_item(slot_item, &temp_datetime, &temp_content);

        if (slot_type == AIUI_ALARM_SLOTS_ITEM_TYPE_DATETIME && temp_datetime) {
            if (datetime_string) {
                lisa_mem_free(datetime_string);
            }
            datetime_string = temp_datetime;
        } else if (slot_type == AIUI_ALARM_SLOTS_ITEM_TYPE_CONTENT && temp_content) {
            if (content_string) {
                lisa_mem_free(content_string);
            }
            content_string = temp_content;
        } else if (slot_type == AIUI_ALARM_SLOTS_ITEM_TYPE_REPEAT) {
            has_repeat = true;
            LISA_LOGI(TAG, "repeat alarm not supported yet");
            break;
        } else if (slot_type == AIUI_ALARM_SLOTS_ITEM_TYPE_ALL) {
            has_all_property = true;
        }
    }

    cJSON *result = mcp_tool_call_result_create(name);
    if (!result) {
        if (datetime_string) {
            lisa_mem_free(datetime_string);
        }
        if (content_string) {
            lisa_mem_free(content_string);
        }
        return NULL;
    }

    /* 处理不同的意图 */
    if (intent == AIUI_ALARM_INTENT_CREATE) {
        /* 创建闹钟 */
        if (!datetime_string) {
            LISA_LOGE(TAG, "CREATE intent requires datetime");
            cJSON_AddStringToObject(result, "content", "创建闹钟失败：缺少时间参数");
            cJSON_AddBoolToObject(result, "isError", true);
        } else if (has_repeat) {
            cJSON_AddStringToObject(result, "content", "暂不支持重复闹钟");
            cJSON_AddBoolToObject(result, "isError", true);
        } else {
            uint64_t timestamp = parse_datetime_to_timestamp(datetime_string);

            /* 检查时间是否有效 */
            struct timeval tm = {0};
            int time_ret = gettimeofday(&tm, NULL);

            if (time_ret == 0 && timestamp < (uint64_t)tm.tv_sec) {
                int64_t time_diff = (int64_t)tm.tv_sec - (int64_t)timestamp;
                LISA_LOGI(TAG, "timestamp in past: %llu < %lld, diff=%lld seconds", timestamp, (long long)tm.tv_sec, time_diff);
                
                if (time_diff < 300) {
                    timestamp = (uint64_t)tm.tv_sec + 60;
                    LISA_LOGI(TAG, "cloud delay detected, adjusted to current_time + 60s: %llu", timestamp);
                } else {
                    LISA_LOGE(TAG, "timestamp too old, rejected");
                    cJSON_AddStringToObject(result, "content", "创建闹钟失败：时间已过期");
                    cJSON_AddBoolToObject(result, "isError", true);
                    goto cleanup;
                }
            }
            
            {
                const uint8_t *content = content_string ? (const uint8_t *)content_string : (const uint8_t *)"";
                int ret = service_alarm_add(timestamp, content);

                if (ret == 0) {
                    cJSON_AddStringToObject(result, "content", "已完成操作");
                    cJSON_AddBoolToObject(result, "isError", false);
                    LISA_LOGI(TAG, "alarm created: timestamp=%llu, content=%s", timestamp, content);
                } else {
                    cJSON_AddStringToObject(result, "content", "创建闹钟失败");
                    cJSON_AddBoolToObject(result, "isError", true);
                    LISA_LOGE(TAG, "failed to create alarm: ret=%d", ret);
                }
            }
        }
    } else if (intent == AIUI_ALARM_INTENT_CANCEL) {
        if (has_all_property) {
            int deleted_count = 0;
            int r = service_alarm_delete_all(&deleted_count);
            if (r == 0) {
                char msg[128];
                snprintf(msg, sizeof(msg), "已删除%d个闹钟", deleted_count);
                cJSON_AddStringToObject(result, "content", msg);
                cJSON_AddBoolToObject(result, "isError", false);
                LISA_LOGI(TAG, "deleted all alarms: count=%d", deleted_count);
            } else {
                LISA_LOGI(TAG, "delete failed");
            }
        } else if (datetime_string) {
            /* 删除指定时间的闹钟 */
            uint64_t timestamp = parse_datetime_to_timestamp(datetime_string);
            int ret = service_alarm_delete(timestamp);

            if (ret == 0) {
                cJSON_AddStringToObject(result, "content", "已完成操作");
                cJSON_AddBoolToObject(result, "isError", false);
                LISA_LOGI(TAG, "alarm deleted: timestamp=%llu", timestamp);
            } else {
                cJSON_AddStringToObject(result, "content", "删除闹钟失败或未找到");
                cJSON_AddBoolToObject(result, "isError", true);
                LISA_LOGE(TAG, "failed to delete alarm: ret=%d", ret);
            }
        } else {
            cJSON_AddStringToObject(result, "content", "取消闹钟失败：缺少时间参数");
            cJSON_AddBoolToObject(result, "isError", true);
        }
    } else if (intent == AIUI_ALARM_INTENT_VIEW) {
        int count = 0;
        count = service_alarm_get_count();
        char msg[128];
        if (count > 0) {
            snprintf(msg, sizeof(msg), "共有%d个闹钟", count);
        } else {
            snprintf(msg, sizeof(msg), "暂无闹钟");
        }

        cJSON_AddStringToObject(result, "content", msg);
        cJSON_AddBoolToObject(result, "isError", false);
        LISA_LOGI(TAG, "query alarms: count=%d", count);
    } else {
        LISA_LOGE(TAG, "unknown intent: %s", intent_str);
        cJSON_AddStringToObject(result, "content", "不支持的操作");
        cJSON_AddBoolToObject(result, "isError", true);
    }

cleanup:
    /* 释放内存 */
    if (datetime_string) {
        lisa_mem_free(datetime_string);
    }
    if (content_string) {
        lisa_mem_free(content_string);
    }

    return result;
}

/* 静态注册MCP工具 */
MCP_TOOL_DEFINE(ls.built_in.aiui_alarm, alarm_control_list, alarm_control_call);

