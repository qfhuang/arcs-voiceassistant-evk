#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "sys_init.h"
#include "tone.h"
#include "mcp.h"
#include "cJSON.h"
#include "voice_msg.h"
#include "yuba_common.h"
#include "yuba_mcp_tools.h"

#define TAG "category.yuba.mcp"
#include "lisa_log.h"

typedef struct {
    const char *online_cmd;
    const char *offline_cmd;
    uint16_t offline_tone_id;
} recognize_cmd_remap_t;

static const recognize_cmd_remap_t recognize_cmd_mapping_table[] = {
    {"powerOn", "kai yu ba", TONE_ID_8},
    {"powerOff", "guan yu ba", TONE_ID_9},
    {"open_heating", "kai heng wen nuan", TONE_ID_10},
    {"close_heating", "guan heng wen nuan", TONE_ID_11},
    {"open_heating_dualzone", "kai qi shuang qu qu nuan", TONE_ID_86},
    {"close_heating_dualzone", "guan shuang qu qu nuan", TONE_ID_87},
    {"open_heating_dualzone", "kai qi shi qu qu nuan", TONE_ID_88},
    {"close_heating_dualzone", "guan shi qu qu nuan", TONE_ID_89},
    {"open_heating_dryzone", "kai gan qu qu nuan", TONE_ID_90},
    {"close_heating_dryzone", "guan gan qu qu nuan", TONE_ID_91},
    {"open_heating_cruise", "da kai xun hang qu nuan", TONE_ID_82},
    {"close_heating_cruise", "guan bi xun hang qu nuan", TONE_ID_83},
    {"open_blow_wind", "da kai zi ran feng", TONE_ID_12},
    {"close_blow_wind", "guan bi zi ran feng", TONE_ID_13},
    {"open_blow_wind_dry", "da kai gan qu chui feng", TONE_ID_99},
    {"close_blow_wind_dry", "guan bi gan qu chui feng", TONE_ID_100},
    {"open_blow_wind_wet", "da kai shi qu chui feng", TONE_ID_101},
    {"close_blow_wind_wet", "guan bi shi qu chui feng", TONE_ID_102},
    {"set_blow_wind_1", "feng su tiao dao yi dang", TONE_ID_14},
    {"set_blow_wind_2", "feng su tiao dao er dang", TONE_ID_15},
    {"set_blow_wind_3", "feng su tiao dao san dang", TONE_ID_16},
    {"set_blow_wind_4", "feng su tiao dao si dang", TONE_ID_17},
    {"set_blow_wind_5", "feng su tiao dao wu dang", TONE_ID_18},
    {"set_blow_wind_max", "feng su tiao dao wu dang", TONE_ID_18},
    {"set_blow_wind_min", "feng su tiao dao yi dang", TONE_ID_14},
    {"set_blow_wind_mid", "feng su tiao dao san dang", TONE_ID_16},
    {"adjustUp_blow_wind", "tiao da feng su",TONE_ID_114}, 
    {"adjustDown_blow_wind", "tiao xiao feng su",TONE_ID_115}, 
    {"adjustUp_blow_wind_N", ""},
    {"adjustDown_blow_wind_N", ""},
    {"open_ventilate", "da kai zi dong huan qi", TONE_ID_19},
    {"open_ventilate", "da kai zi dong huan", TONE_ID_19},
    {"close_ventilate", "guan bi zi dong huan qi", TONE_ID_20},
    {"open_ventilate_quiet", "da kai di zao huan qi", TONE_ID_19},
    {"close_ventilate_quiet", "guan bi di zao huan qi", TONE_ID_20},
    {"open_ventilate_fast", "da kai kuai su huan qi", TONE_ID_70},
    {"close_ventilate_fast", "guan bi kuai su huan qi", TONE_ID_71},
    {"open_ventilate_cruise", "kai xun hang huan qi", TONE_ID_80},
    {"close_ventilate_cruise", "guan xun hang huan qi", TONE_ID_81},
    {"set_ventilate_1", "huan qi tiao dao yi dang", TONE_ID_21},
    {"set_ventilate_2", "huan qi tiao dao er dang", TONE_ID_22},
    {"set_ventilate_3", "huan qi tiao dao san dang", TONE_ID_23},
    {"set_ventilate_4", "huan qi tiao dao si dang", TONE_ID_24},
    {"set_ventilate_5", "huan qi tiao dao wu dang", TONE_ID_25},
    {"set_ventilate_max", "huan qi tiao dao wu dang", TONE_ID_25},
    {"set_ventilate_min", "huan qi tiao dao yi dang", TONE_ID_21},
    {"set_ventilate_mid", "huan qi tiao dao san dang", TONE_ID_23},
    {"adjustUp_ventilate", "tiao da huan qi",TONE_ID_116},
    {"adjustDown_ventilate", "tiao xiao huan qi",TONE_ID_117},
    {"adjustUp_ventilate_N", ""},
    {"adjustDown_ventilate_N", ""},
    {"open_dry", "kai gan zao", TONE_ID_26},
    {"close_dry", "guan gan zao", TONE_ID_27},
    {"open_dry_hot", "kai qi re gan zao", TONE_ID_76},
    {"close_dry_hot", "guan re gan zao", TONE_ID_77},
    {"open_dry_cool", "kai qi liang gan zao", TONE_ID_78},
    {"close_dry_cool", "guan liang gan zao", TONE_ID_79},
    {"open_dry_constant", "da kai heng wen gan zao", TONE_ID_92},
    {"close_dry_constant", "guan bi heng wen gan zao", TONE_ID_93},
    {"open_dry_ordinary", "da kai pu tong gan zao", TONE_ID_94},
    {"close_dry_ordinary", "guan bi pu tong gan zao", TONE_ID_95},
    {"open_swaying_wind", "da kai bai ye", TONE_ID_28},
    {"pause_swaying_wind", "zan ting bai ye", TONE_ID_29},
    {"close_swaying_wind", "guan bi bai ye", TONE_ID_30},
    {"open_light", "kai deng", TONE_ID_37},
    {"close_light", "guan deng", TONE_ID_38},
    {"open_light_night", "kai qi xiao ye deng", TONE_ID_33},
    {"close_light_night", "guan diao xiao ye deng", TONE_ID_34},
    {"open_light_external", "da kai yu shi deng guang", TONE_ID_35},
    {"close_light_external", "guan bi yu shi deng guang", TONE_ID_36},
    {"open_light", "da kai yu ba zhao ming", TONE_ID_31},
    {"close_light", "guan bi yu ba zhao ming", TONE_ID_32},
    {"open_light_mode_wisdom", "da kai zhi hui deng guang", TONE_ID_136},
    {"close_light_mode_wisdom", "guan bi zhi hui deng guang", TONE_ID_137},
    {"open_light_mode_shower", "da kai lin yu mo shi", TONE_ID_150},
    {"close_light_mode_shower", "guan bi lin yu mo shi", TONE_ID_151},
    {"open_light_mode_night", "kai qi xiao ye deng", TONE_ID_33},
    {"close_light_mode_night", "guan diao xiao ye deng", TONE_ID_34},
    {"open_light_mode_makeup", "da kai hua zhuang mo shi", TONE_ID_152},
    {"close_light_mode_makeup", "guan bi hua zhuang mo shi", TONE_ID_153},
    {"open_purification_deodorization", "da kai chu yi wei", TONE_ID_74},
    {"close_purification_deodorization", "guan bi chu yi wei", TONE_ID_75},
    {"open_purification_sterilization", "da kai chu jun", TONE_ID_72},
    {"close_purification_sterilization", "guan bi chu jun", TONE_ID_73},
    {"open_purification_NBSS", "da kai kong qi guan jia", TONE_ID_39},
    {"close_purification_NBSS", "guan bi kong qi guan jia", TONE_ID_40},
    {"open_purification_cruiseNBSS", "da kai xun hang NBSS", TONE_ID_84},
    {"close_purification_cruiseNBSS", "guan bi xun hang NBSS", TONE_ID_85},
    {"set_temperature_30", "wen du tiao dao san shi du", TONE_ID_41},
    {"set_temperature_31", "wen du tiao dao san shi yi du", TONE_ID_42},
    {"set_temperature_32", "wen du tiao dao san shi er du", TONE_ID_43},
    {"set_temperature_33", "wen du tiao dao san shi san du", TONE_ID_44},
    {"set_temperature_34", "wen du tiao dao san shi si du", TONE_ID_45},
    {"set_temperature_35", "wen du tiao dao san shi wu du", TONE_ID_46},
    {"set_temperature_36", "wen du tiao dao san shi liu du", TONE_ID_47},
    {"set_temperature_37", "wen du tiao dao san shi qi du", TONE_ID_48},
    {"set_temperature_38", "wen du tiao dao san shi ba du", TONE_ID_49},
    {"set_temperature_39", "wen du tiao dao san shi jiu du", TONE_ID_50},
    {"set_temperature_40", "wen du tiao dao si shi du", TONE_ID_51},
    {"set_temperature_41", "wen du tiao dao si shi yi du", TONE_ID_52},
    {"set_temperature_42", "wen du tiao dao si shi er du", TONE_ID_53},
    {"set_temperature_max", "wen du tiao dao si shi er du", TONE_ID_53},
    {"set_temperature_min", "wen du tiao dao san shi du", TONE_ID_41},
    {"adjustUp_temperature", "tiao gao wen du", TONE_ID_54},
    {"adjustDown_temperature", "tiao di wen du", TONE_ID_55},
    {"set_volume_N", ""},
    {"set_volume_max", ""},
    {"set_volume_mid", ""},
    {"set_volume_min", ""},
    {"adjustUp_volume", "tiao gao yin liang", TONE_ID_56},
    {"adjustDown_volume", "jiang di yin liang", TONE_ID_57},
    {"open_color_orange", "da kai cheng guang", TONE_ID_58},
    {"open_color_red", "da kai liang fu guang", TONE_ID_104},
    {"open_color_yellow", "da kai huang guang", TONE_ID_59},
    {"close_color_orange", "guan bi cheng guang", TONE_ID_60},
    {"close_color_red", "guan bi liang fu guang", TONE_ID_105},
    {"close_color_yellow", "guan bi huang guang", TONE_ID_61},
    {"open_color_beauty", "da kai mei rong guang", TONE_ID_62},
    {"close_color_beauty", "guan bi mei rong guang", TONE_ID_63},
    {"", "ding shi shi fen zhong", TONE_ID_64},
    {"", "ding shi er shi fen zhong", TONE_ID_65},
    {"", "ding shi san shi fen zhong", TONE_ID_66},
    {"", "ding shi si shi fen zhong", TONE_ID_67},
    {"", "chong xin dui ma", TONE_ID_98},

    /*2026-1-29 add*/
    {"open_color_green", "da kai lv guang", TONE_ID_110},
    {"open_color_green", "da kai shu min guang", TONE_ID_110},
    {"close_color_green", "guan bi lv guang", TONE_ID_111},
    {"close_color_green", "guan bi shu min guang", TONE_ID_111},
    {"open_color_orange" ,"da kai xiu hu guang",TONE_ID_58},
    {"close_color_orange" ,"guan bi xiu hu guang",TONE_ID_60},
    {"open_color_yellow", "da kai kang shuai guang", TONE_ID_59},
    {"close_color_yellow", "guan bi kang shuai guang", TONE_ID_59},
    {"open_color_red", "da kai hong guang", TONE_ID_104},
    {"close_color_red", "guan bi hong guang", TONE_ID_105},
    
    {"open_bluetooth", "da kai lan ya", TONE_ID_131},
    {"close_bluetooth", "guan bi lan ya", TONE_ID_132},
    {"open_colorful", "da kai lv dong xuan cai", TONE_ID_134},
    {"close_colorful", "guan bi lv dong xuan cai", TONE_ID_135},
    
    {"set_light_1", "liang du tiao dao bai fen zhi shi", TONE_ID_138},
    {"set_light_2", "liang du tiao dao bai fen zhi er shi", TONE_ID_139},
    {"set_light_3", "liang du tiao dao bai fen zhi san shi", TONE_ID_140},
    {"set_light_4", "liang du tiao dao bai fen zhi si shi", TONE_ID_141},
    {"set_light_5", "liang du tiao dao bai fen zhi wu shi", TONE_ID_142},
    {"set_light_6", "liang du tiao dao bai fen zhi liu shi", TONE_ID_143},
    {"set_light_7", "liang du tiao dao bai fen zhi qi shi", TONE_ID_144},
    {"set_light_8", "liang du tiao dao bai fen zhi ba shi", TONE_ID_145},
    {"set_light_9", "liang du tiao dao bai fen zhi jiu shi", TONE_ID_146},
    {"set_light_10", "liang du tiao dao bai fen zhi yi bai", TONE_ID_147},
    {"set_light_min", "liang du tiao dao bai fen zhi shi", TONE_ID_138},
    {"set_light_mid", "liang du tiao dao bai fen zhi wu shi", TONE_ID_142},
    {"set_light_max", "liang du tiao dao bai fen zhi yi bai", TONE_ID_147},
    {"adjustUp_light", "tiao gao liang du", TONE_ID_148},
    {"adjustDown_light", "tiao di liang du", TONE_ID_149},
    {"open_heating_singlezone", "da kai dan qu qu nuan", TONE_ID_154},
    {"close_heating_singlezone", "guan bi dan qu qu nuan", TONE_ID_155},
    
};

int yuba_common_get_offline_tone_id_by_offline_command(char *offline_command, uint16_t *tone_id)
{
    for (int i = 0; i < sizeof(recognize_cmd_mapping_table)/sizeof(recognize_cmd_mapping_table[0]); i++) {
        if (strcmp(recognize_cmd_mapping_table[i].offline_cmd, offline_command) == 0) {
            *tone_id = recognize_cmd_mapping_table[i].offline_tone_id;
            return 0;
        }
    }
    return -1;
}

static const char *command_get(const char *name)
{
    for (int i = 0; i < sizeof(recognize_cmd_mapping_table) / sizeof(recognize_cmd_mapping_table[0]); i++) {
        if (strcmp(recognize_cmd_mapping_table[i].online_cmd, name) == 0) {
            return recognize_cmd_mapping_table[i].offline_cmd;
        }
    }

    return NULL;
}

// 根据工具名称查找对应的JSON字符串
static const char *yuba_online_mcp_tool_get_json(const char *name)
{
    for (int i = 0; i < YUBA_MCP_TOOLS_COUNT; i++) {
        // 直接比较结构体中的name字段
        if (strcmp(yuba_mcp_tools[i].name, name) == 0) {
            return yuba_mcp_tools[i].mcp;
        }
    }
    return NULL;
}

static cJSON *yuba_online_mcp_tool_list(const char *name)
{
    // 查找对应的JSON字符串
    const char *json_str = yuba_online_mcp_tool_get_json(name);
    if (!json_str) {
        LOGE("Tool not found: %s", name);
        return NULL;
    }

    // 解析JSON字符串并返回cJSON对象
    cJSON *func_json = cJSON_Parse(json_str);
    if (!func_json) {
        LOGE("Failed to parse tool JSON for: %s", name);
        return NULL;
    }

    return func_json;
}

static int yuba_onlie_mcp_tool_recognized_cmd_async(cJSON *args){
    // TODO: 实现异步命令识别
    return 0;
}

static cJSON *yuba_online_mcp_tool_call(const char *id, const char *name, cJSON *args)
{
    const cJSON *insType = mcp_tool_call_args_get(args, "insType");
    if (!insType || !insType->valuestring) {
        LOGE("mcp tool call args get insType failed");
        return NULL;
    }

    const cJSON *attr = mcp_tool_call_args_get(args, "attr");
    const cJSON *attrValue = mcp_tool_call_args_get(args, "attrValue");

    char online_cmd[128] = {0};
    strcat(online_cmd, insType->valuestring);
    if (attr && attr->valuestring) {
        strcat(online_cmd, "_");
        strcat(online_cmd, attr->valuestring);
    }
    if(0 == strcmp(online_cmd,"set_light")){
        const cJSON *unit = mcp_tool_call_args_get(args, "unit");
        if(unit && unit->valuestring){
            if(0 == strcmp(unit->valuestring,"%")){
                // 百分比转换为1-10等级（四舍五入）
                if (attrValue && attrValue->valuestring) {
                    int percentage = atoi(attrValue->valuestring);
                    int level = (percentage + 5) / 10;  // 四舍五入
                    if (level < 1) level = 1;  // 最小值为1
                    if (level > 10) level = 10;  // 最大值为10

                    char level_str[8];
                    snprintf(level_str, sizeof(level_str), "%d", level);
                    strcat(online_cmd, "_");
                    strcat(online_cmd, level_str);
                }
            } else {
                // 非百分比单位，直接使用attrValue
                if (attrValue && attrValue->valuestring && strlen(attrValue->valuestring)) {
                    strcat(online_cmd, "_");
                    strcat(online_cmd, attrValue->valuestring);
                }
            }
        }
    }
    else{

        if (attrValue && attrValue->valuestring && strlen(attrValue->valuestring)) {
            strcat(online_cmd, "_");
            strcat(online_cmd, attrValue->valuestring);
        }
    }

    const char *offline_cmd = command_get(online_cmd);
    if (!offline_cmd) {
        LOGE("online cmd: %s not found", online_cmd);
        yuba_common_mcp_response(name,id,"执行失败, 命令词不存在");
    } else {
        yuba_onlie_mcp_tool_recognized_cmd_async(args);
        const cJSON *target_time = mcp_tool_call_args_get(args, "target_time");
        if(target_time && target_time->valuestring){
            LOGI("Forward-acting control:online cmd: %s,  offline cmd: %s, time:%s", online_cmd, offline_cmd,target_time->valuestring);
            voice_msg_cloud_recognition_cmd_timer_t msg_cmd;
            memset(&msg_cmd, 0, sizeof(msg_cmd));
            snprintf(msg_cmd.context.name,sizeof(msg_cmd.context.name),"%s",name);
            snprintf(msg_cmd.context.id, sizeof(msg_cmd.context.id), "%s", id);
            snprintf(msg_cmd.cmd,sizeof(msg_cmd.cmd),"%s",offline_cmd);
            snprintf(msg_cmd.time,sizeof(msg_cmd.time),"%s",target_time->valuestring);
            voice_msg_pub(VOICE_MSG_CLOUD_RECOGNIZED_COMMAND_WITH_TIMER, (void *)&msg_cmd, sizeof(voice_msg_cloud_recognition_cmd_timer_t));

        }
        else{
            LOGI("online cmd: %s,  offline cmd: %s", online_cmd, offline_cmd);
            voice_msg_cloud_recognized_command_t msg_cmd;
            memset(&msg_cmd, 0, sizeof(msg_cmd));
            snprintf(msg_cmd.context.name,sizeof(msg_cmd.context.name),"%s",name);
            snprintf(msg_cmd.context.id, sizeof(msg_cmd.context.id), "%s", id);
            snprintf(msg_cmd.command, sizeof(msg_cmd.command), "%s", offline_cmd);
            voice_msg_pub(VOICE_MSG_CLOUD_RECOGNIZED_COMMAND, (void *)&msg_cmd, sizeof(voice_msg_cloud_recognized_command_t));
        }

    }

    return NULL;
}

int yuba_common_mcp_response(const char *name, const char *id ,const char *content){

    cJSON *result = mcp_tool_call_result_create(name);
    if (!result) {
        return 0;
    }

    cJSON_AddStringToObject(result, "content", content);

    mcp_tool_call_result_response(id, result);
    cJSON_Delete(result);
    return 0;
}

int yuba_common_mcp_tools_init(void)
{
    int i;

    // 直接注册所有工具到MCP框架，使用结构体中的name字段
    for (i = 0; i < YUBA_MCP_TOOLS_COUNT; i++) {
        // 直接使用结构体中的name字段（无需复制，因为它是常量）
        struct mcp_tool tool = {
            .name = (char *)yuba_mcp_tools[i].name,
            .list = yuba_online_mcp_tool_list,
            .call = yuba_online_mcp_tool_call,
        };
        mcp_tool_add(&tool);
        LOGI("Registered MCP tool: %s", yuba_mcp_tools[i].name);
    }

    LOGI("Initialized %d MCP tools", YUBA_MCP_TOOLS_COUNT);
    return 0;
}

SYS_INIT(yuba_common_mcp_tools_init, SYS_INIT_LEVEL_PRE_APPLICATION, 70);
