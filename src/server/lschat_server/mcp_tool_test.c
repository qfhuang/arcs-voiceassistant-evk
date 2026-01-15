#include <stdbool.h>

#include "lisa_log.h"

#include "mcp.h"
#include "cJSON.h"

static cJSON *led_switch_list(const char *name)
{
    cJSON *tool = mcp_tool_list_info_create_default(name, "控制LED开关状态，可以是开启或关闭");
    if (!tool) {
        return NULL;
    }

    cJSON *properties = mcp_tool_info_properties_get(tool);
    if (!properties) {
        cJSON_Delete(tool);
        return NULL;
    }

    mcp_tool_info_add_property(tool, "action", "LED开关操作，可以是 'on'、'turn_on'、'off' 或 'turn_off'", "string",
                               true);

    return tool;
}

static cJSON *led_switch_call(const char *id, const char *name, cJSON *args)
{
    const cJSON *action = mcp_tool_call_args_get(args, "action");
    if (!action) {
        LOGE("mcp tool call args get action failed");
        return NULL;
    }

    cJSON *result = mcp_tool_call_result_create(name);
    if (!result) {
        return NULL;
    }

    cJSON_AddStringToObject(result, "content", "LED执行失败");

    mcp_tool_call_result_response(id, result);

    return NULL;
}

MCP_TOOL_DEFINE(builtin_led_ctrl, led_switch_list, led_switch_call);
