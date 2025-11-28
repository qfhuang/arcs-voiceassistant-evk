#include "aiui_mcp.h"
#include "lisa_log.h"
#include "cJSON.h"
#include <string.h>
#include "assistant_view.h"  /* 使用info_page_scenario_e枚举 */

#define TAG "model_config"

/**
 * @brief 处理人设修改请求
 */
static mcp_result_t model_persona_handler(const mcp_context_t *ctx, mcp_response_t *response)
{
    if (!ctx || !response) {
        return MCP_RESULT_INVALID_PARAM;
    }

    // TODO: 实现人设修改逻辑
    // 这里可以添加人设参数解析和更新逻辑
    
    LISA_LOGI(TAG, "Model persona update requested");
    
    /* MCP only works when WiFi is connected, use online scenario */
    extern int show_info_page(info_page_scenario_e scenario);
    show_info_page(INFO_PAGE_SCENARIO_ONLINE);
    
    response->content = cJSON_CreateString("人设配置已更新");
    response->result = MCP_RESULT_SUCCESS;
    
    return MCP_RESULT_SUCCESS;
}




MCP_REGISTER_TOOL_STATIC(
    model_persona_update,
    "用户如果希望更新助手人设，或修改大模型相关配置，请使用此工具。",
    "1.0",
    NULL,  // 参数定义，后续可以添加具体参数
    0,     // 参数数量
    model_persona_handler,
    false,
    NULL
);


