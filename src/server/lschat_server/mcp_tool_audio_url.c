#include <stdbool.h>
#include <string.h>

#include "cJSON.h"
#include "lisa_log.h"
#include "lisa_mem.h"

#include "mcp.h"
#include "pdk_msg.h"

#define LS_AUDIO_URL_MIN(a, b) ((a) < (b) ? (a) : (b))

static cJSON *ls_play_audio_url_item_schema_create(void)
{
    cJSON *items = cJSON_CreateObject();
    cJSON *properties = cJSON_CreateObject();
    cJSON *url = cJSON_CreateObject();
    cJSON *name = cJSON_CreateObject();
    cJSON *required = cJSON_CreateArray();

    if (items == NULL || properties == NULL || url == NULL || name == NULL || required == NULL) {
        cJSON_Delete(items);
        cJSON_Delete(properties);
        cJSON_Delete(url);
        cJSON_Delete(name);
        cJSON_Delete(required);
        return NULL;
    }

    cJSON_AddStringToObject(items, "type", "object");

    cJSON_AddStringToObject(url, "type", "string");
    cJSON_AddStringToObject(url, "description", "音频资源地址");
    cJSON_AddItemToObject(properties, "url", url);

    cJSON_AddStringToObject(name, "type", "string");
    cJSON_AddStringToObject(name, "description", "音频资源名称");
    cJSON_AddItemToObject(properties, "name", name);

    cJSON_AddItemToObject(items, "properties", properties);

    cJSON_AddItemToArray(required, cJSON_CreateString("url"));
    cJSON_AddItemToObject(items, "required", required);

    return items;
}

static cJSON *ls_play_audio_url_result_schema_create(void)
{
    cJSON *result = cJSON_CreateObject();
    cJSON *items = NULL;

    if (result == NULL) {
        return NULL;
    }

    cJSON_AddStringToObject(result, "type", "array");
    cJSON_AddStringToObject(result, "description", "音频资源列表");

    items = ls_play_audio_url_item_schema_create();
    if (items == NULL) {
        cJSON_Delete(result);
        return NULL;
    }

    cJSON_AddItemToObject(result, "items", items);
    return result;
}

static cJSON *ls_play_audio_url_list(const char *name)
{
    cJSON *tool = mcp_tool_list_info_create_default(name, "播放音频资源地址");
    cJSON *result = NULL;

    if (tool == NULL) {
        return NULL;
    }

    result = ls_play_audio_url_result_schema_create();
    if (result == NULL) {
        cJSON_Delete(tool);
        return NULL;
    }

    mcp_tool_info_add_json_property(tool, "result", result, true);

    return tool;
}

static cJSON *ls_play_audio_url_result_get(cJSON *args)
{
    cJSON *result = NULL;
    cJSON *items = NULL;

    if (args == NULL) {
        return NULL;
    }

    if (cJSON_IsArray(args)) {
        return args;
    }

    result = mcp_tool_call_args_get(args, "result");
    if (cJSON_IsArray(result)) {
        return result;
    }

    if (cJSON_IsObject(result)) {
        items = cJSON_GetObjectItem(result, "items");
        if (cJSON_IsArray(items)) {
            return items;
        }
    }

    return NULL;
}

static void ls_play_audio_url_normalize_url(char *url)
{
    static const char https_prefix[] = "https://";

    if (url == NULL) {
        return;
    }

    if (strncmp(url, https_prefix, sizeof(https_prefix) - 1U) == 0) {
        memmove(url + 4, url + 5, strlen(url + 5) + 1U);
    }
}

static const char *ls_play_audio_url_name_get(const cJSON *item_name, cJSON **parsed_name)
{
    const cJSON *first = NULL;

    if (parsed_name != NULL) {
        *parsed_name = NULL;
    }

    if (cJSON_IsArray(item_name)) {
        first = cJSON_GetArrayItem((cJSON *)item_name, 0);
        if (cJSON_IsString(first) && cJSON_GetStringValue(first) != NULL) {
            return cJSON_GetStringValue(first);
        }
        return NULL;
    }

    if (!cJSON_IsString(item_name) || cJSON_GetStringValue(item_name) == NULL) {
        return NULL;
    }

    if (cJSON_GetStringValue(item_name)[0] != '[' || parsed_name == NULL) {
        return cJSON_GetStringValue(item_name);
    }

    *parsed_name = cJSON_Parse(cJSON_GetStringValue(item_name));
    if (!cJSON_IsArray(*parsed_name)) {
        cJSON_Delete(*parsed_name);
        *parsed_name = NULL;
        return cJSON_GetStringValue(item_name);
    }

    first = cJSON_GetArrayItem(*parsed_name, 0);
    if (cJSON_IsString(first) && cJSON_GetStringValue(first) != NULL) {
        return cJSON_GetStringValue(first);
    }

    cJSON_Delete(*parsed_name);
    *parsed_name = NULL;
    return cJSON_GetStringValue(item_name);
}

static cJSON *ls_play_audio_url_single_call(const cJSON *url, const char *name)
{
    cJSON *result = NULL;

    if (!cJSON_IsString(url) || cJSON_GetStringValue(url) == NULL || cJSON_GetStringValue(url)[0] == '\0') {
        LOGE("mcp tool call args get url failed");
        return NULL;
    }

    pdk_msg_pub(PDK_MSG_CLOUD_AUDIO_URL, cJSON_GetStringValue(url), strlen(cJSON_GetStringValue(url)) + 1U);

    result = mcp_tool_call_result_create(name);
    if (result == NULL) {
        return NULL;
    }

    cJSON_AddStringToObject(result, "content", "播放成功");
    return result;
}

static cJSON *ls_play_audio_url_playlist_call(const char *name, cJSON *args)
{
    cJSON *result_array = NULL;
    struct pdk_msg_audio_items *audio_items = NULL;
    uint32_t audio_items_len;
    int cnt;
    int i;
    cJSON *result = NULL;

    result_array = ls_play_audio_url_result_get(args);
    if (!cJSON_IsArray(result_array)) {
        LOGE("mcp tool call args result is invalid");
        return NULL;
    }

    cnt = cJSON_GetArraySize(result_array);
    if (cnt <= 0) {
        LOGE("mcp tool call args result is empty");
        return NULL;
    }

    audio_items_len = sizeof(struct pdk_msg_audio_items) + (uint32_t)cnt * sizeof(struct pdk_msg_audio_item);
    audio_items = lisa_mem_alloc(audio_items_len);
    if (audio_items == NULL) {
        LOGE("mcp tool call alloc audio items failed");
        return NULL;
    }
    memset(audio_items, 0, audio_items_len);
    audio_items->cnt = (uint32_t)cnt;

    for (i = 0; i < cnt; ++i) {
        const cJSON *item = cJSON_GetArrayItem(result_array, i);
        const cJSON *url = NULL;
        const cJSON *item_name = NULL;
        cJSON *parsed_name = NULL;
        const char *name_value = NULL;

        if (!cJSON_IsObject(item)) {
            LOGE("mcp tool call result item[%d] is invalid", i);
            goto err;
        }

        url = cJSON_GetObjectItem(item, "url");
        if (!cJSON_IsString(url) || cJSON_GetStringValue(url) == NULL || cJSON_GetStringValue(url)[0] == '\0') {
            LOGE("mcp tool call args get url failed, idx=%d", i);
            goto err;
        }

        item_name = cJSON_GetObjectItem(item, "name");
        name_value = ls_play_audio_url_name_get(item_name, &parsed_name);

        audio_items->items[i].playable = 1;
        memcpy(audio_items->items[i].url, cJSON_GetStringValue(url),
               LS_AUDIO_URL_MIN(strlen(cJSON_GetStringValue(url)) + 1U, sizeof(audio_items->items[i].url)));
        ls_play_audio_url_normalize_url(audio_items->items[i].url);

        if (name_value != NULL) {
            memcpy(audio_items->items[i].name, name_value,
                   LS_AUDIO_URL_MIN(strlen(name_value) + 1U, sizeof(audio_items->items[i].name)));
        }

        cJSON_Delete(parsed_name);
    }

    pdk_msg_pub(PDK_MSG_CLOUD_AUDIO_ITEM, audio_items, audio_items_len);

    result = mcp_tool_call_result_create(name);
    if (result == NULL) {
        goto err;
    }

    cJSON_AddStringToObject(result, "content", "播放成功");
    lisa_mem_free(audio_items);

    return result;

err:
    lisa_mem_free(audio_items);
    return NULL;
}

static cJSON *ls_play_audio_url_call(const char *id, const char *name, cJSON *args)
{
    const cJSON *url = NULL;

    (void)id;

    if (args != NULL && !cJSON_IsArray(args)) {
        url = mcp_tool_call_args_get(args, "url");
        if (cJSON_IsString(url)) {
            return ls_play_audio_url_single_call(url, name);
        }
    }

    return ls_play_audio_url_playlist_call(name, args);
}

MCP_TOOL_DEFINE(ls.built_in.play_audio_link, ls_play_audio_url_list, ls_play_audio_url_call);
