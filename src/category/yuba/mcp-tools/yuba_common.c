#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "sys_init.h"
#include "tone.h"
#include "mcp.h"
#include "cJSON.h"
#include "voice_msg.h"
#include "yuba_common.h"

#define TAG "category.yuba.mcp"
#include "lisa_log.h"
struct yuba_online_mcp_tool_param {
    char *name;
    char *description;
    char *type;
    uint8_t required;
};

struct yuba_online_mcp_tool {
    const char *name;
    const char *description;
    struct yuba_online_mcp_tool_param *params;
    uint8_t params_count;
};

const struct yuba_online_mcp_tool yuba_online_mcp_tools[] = {
    {
        .name = "bath_heater_timing",
        .description =
            "浴霸的'定时'功能：支持定时、延时等设置，可以依据当前时间，自动换算成目标时间。如'定时10分钟/定时1小时'",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "target_time",
                    .description =
                        "根据当前时间自动计算目标时刻，并按ISO 8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = true,
                },
            },
        .params_count = 2,
    },
    {
        .name = "bath_heater_power_on/off",
        .description = "浴霸的'开关机'功能：用于打开或是关闭浴霸，如'打开浴霸/关闭浴霸'",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "insType",
                    .description = "powerOn/powerOff",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 3,
    },
    {
        .name = "bath_heater_heating_on/off",
        .description = "浴霸的\"取暖开关\"功能：取暖也可表述为恒温暖、风暖、暖风等相似说法，如\"打开取暖/关闭取暖\"",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "heating",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description =
                        "可选值，取值范围：dualzone(特指双区AI暖、双区取暖)/wetzone（特指湿区取暖、湿区AI暖）/"
                        "dryzone（特指干区取暖、干区AI暖）/cruise（特指巡航取暖），如果没有明确语义指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_blow_wind_on/off",
        .description = "浴霸的\"吹风开关\"功能：吹风也可表述为送风、自然风等相似说法，如\"打开吹风/关闭吹风\"",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "blow_wind",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description =
                        "可选值，取值范围：dry(特指干区吹风)/wet(特指湿区吹风)，如果没有明确语义指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_blow_wind_adjustment",
        .description =
            "浴霸的\"风速调节\"功能：支持以档位、等级或百分比来具体描述调节的风速数值，或者调大调小等模糊说法"
            "，如\"风速1档/风速调大点儿/风速调大1档/风速最小\"",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "set/adjustUp/adjustDown",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "blow_wind",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "可选值，取值范围：实际调整的数值，或是标准参数（max/min/mid）",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "unit",
                    .description = "可选值，取值范围：包含档、级、百分比等用于描述调节单位的关键词汇，如果没有明确语义"
                                   "指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 6,
    },
    {
        .name = "bath_heater_ventilate_on/off",
        .description = "浴霸的“换气开关”功能：换气也可表述为通风、自动换气等相似说法，如“打开换气/关闭通风”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "ventilate",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "可选值，取值范围：quiet(特指低噪换气、安静换气)/fast(特指快速换气)/"
                                   "cruise（特指巡航换气），如果没有明确语义指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_ventilate_adjustment",
        .description = "浴霸的“换气风速调节”功能：换气也可表述为通风等相似说法，支持以档位、等级或百分比来具体描述调节"
                       "的换气风速数值，或者调大调小等模糊说法，如“换气1档/换气调大点儿/通风调大1档/通风最小”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "set/adjustUp/adjustDown",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "ventilate",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "可选值，取值范围：实际调整的数值，或是标准参数（max/min/mid）",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "unit",
                    .description = "可选值，取值范围：包含档、级、百分比等用于描述调节单位的关键词汇，如果没有明确语义"
                                   "指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 6,
    },
    {
        .name = "bath_heater_dry_on/off",
        .description = "浴霸的“干燥开关”功能：干燥也可表述为除湿、去水汽等相似说法，如“打开干燥/关闭除湿”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "dry",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "可选值，取值范围：hot(特指热干燥)/cool(特指凉干燥)/constant(特指恒温干燥)/"
                                   "ordinary(特指普通干燥)，如果没有明确语义指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_swaying_wind_on/off",
        .description = "浴霸的“摆风开关”功能：摆风也可表述为摆叶、风向、左右摆风等相似说法，如“打开摆风/关闭风向”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close/pause",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "swaying_wind",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 4,
    },
    {
        .name = "bath_heater_light_on/off",
        .description = "浴霸的“灯光开关”功能：灯光也可表述为照明、夜灯等相似说法，如“打开照明/关闭灯光”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "light",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description =
                        "可选值，取值范围：night(特指小夜灯)/external(特指外接灯光)，如果没有明确语义指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_light_mode_on/off",
        .description = "浴霸的“灯光模式开关”功能：灯光也可表述为照明等相似说法，如“打开智慧灯光/关闭化妆模式”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "light_mode",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "wisdom(特指智慧模式)/shower(特指淋浴模式)/night(特指夜灯模式)/makeup(特指化妆模式)",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_purification_on/off",
        .description = "浴霸的“除臭和杀菌开关”功能：此功能也可表述为空气管家等相似说法，如“打开除臭/关闭杀菌”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "purification",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "deodorization（特指除臭、除异味功能）/sterilization(特指杀菌、消毒功能)/"
                                   "NBSS(特指NBSS、除臭杀菌、空气管家)/cruiseNBSS(特指巡航NBSS、巡航除臭杀菌)",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 5,
    },
    {
        .name = "bath_heater_temperature_adjustment",
        .description = "浴霸的“温度调节”功能：支持以数值来具体描述调节的目标温度，或者调大调小太热太冷等模糊说法，洗浴"
                       "的适宜温度为35度，如“调到35度/温度高一些/太冷了/热度最高”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "set/adjustUp/adjustDown",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "temperature",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "可选值，取值范围：实际设置或调整的数值，或是标准参数（max/min）",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "unit",
                    .description =
                        "可选值，取值范围：包含摄氏度、度等用于描述单位的关键词汇，如果没有明确语义指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 6,
    },
    {
        .name = "bath_heater_volume_adjustment",
        .description = "浴霸的“音量调节”功能：音量也可表述为声音等相似说法，支持以档位、等级或百分比来具体描述调节的数"
                       "值，或者调大调小等模糊说法，如“音量1档/大点儿声/声音调大1档/声音最小”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "set/adjustUp/adjustDown",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "volume",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "可选值，取值范围：实际要调整的数值，或是标准参数（max/min/mid）",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "unit",
                    .description = "可选值，取值范围：包含档、级、百分比等用于描述调节单位的关键词汇，如果没有明确语义"
                                   "指向，此字段为空",
                    .type = "string",
                    .required = false,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 6,
    },
    {
        .name = "bath_heater_color_on/off",
        .description =
            "浴霸的“颜色开关”功能：也可以表述为嫩肤、亮肤、舒缓、美容、抗衰、舒敏等，如果用户说法不在参数内，"
            "可选择最合适的进行匹配，如“打开嫩肤光/关闭黄光”",
        .params =
            (struct yuba_online_mcp_tool_param[]){
                {
                    .name = "intent",
                    .description = "CONTROL",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "insType",
                    .description = "open/close",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attr",
                    .description = "color",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "attrValue",
                    .description = "beauty（特指美容光）/orange（特指嫩肤光、修护光、橙光）/red（特指亮肤光、红光）/"
                                   "yellow（特指舒缓光、抗衰光、黄光）/green（特指舒敏光、绿光）",
                    .type = "string",
                    .required = true,
                },
                {
                    .name = "target_time",
                    .description = "可选值，用于定时或延时场景。根据当前时间自动计算目标时刻，并按ISO "
                                   "8601标准格式输出完整时间戳（示例：2009-06-15T13:45:30）",
                    .type = "string",
                    .required = false,
                },
            },
        .params_count = 6,
    },
};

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
    {"", "da kai yu ba zhao ming", TONE_ID_31},
    {"", "guan bi yu ba zhao ming", TONE_ID_32},
    {"open_light_mode_wisdom", ""},
    {"open_light_mode_wisdom", ""},
    {"open_light_mode_shower", ""},
    {"open_light_mode_shower", ""},
    {"open_light_mode_night", ""},
    {"open_light_mode_night", ""},
    {"open_light_mode_makeup", ""},
    {"open_light_mode_makeup", ""},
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
    {"", "da kai kang shuai guang", TONE_ID_106},
    {"", "guan bi kang shuai guang", TONE_ID_107},
    {"", "da kai xiu hu guang", TONE_ID_108},
    {"", "guan bi xiu hu guang", TONE_ID_109},
    {"", "da kai shu min guang", TONE_ID_110},
    {"", "guan bi shu min guang", TONE_ID_111},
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

static const struct yuba_online_mcp_tool *yuba_online_mcp_tool_get(const char *name)
{
    for (int i = 0; i < sizeof(yuba_online_mcp_tools) / sizeof(yuba_online_mcp_tools[0]); i++) {
        if (strcmp(yuba_online_mcp_tools[i].name, name) == 0) {
            return &yuba_online_mcp_tools[i];
        }
    }

    return NULL;
}

static cJSON *yuba_online_mcp_tool_list(const char *name)
{
    const struct yuba_online_mcp_tool *tool_info = yuba_online_mcp_tool_get(name);
    if (!tool_info) {
        return NULL;
    }

    cJSON *tool = mcp_tool_list_info_create_default(name, tool_info->description);
    if (!tool) {
        return NULL;
    }

    for (int i = 0; i < tool_info->params_count; i++) {
        mcp_tool_info_add_property(tool, tool_info->params[i].name, tool_info->params[i].description,
                                   tool_info->params[i].type, tool_info->params[i].required);
    }

    return tool;
}

static int yuba_onlie_mcp_tool_recognized_cmd_async(cJSON *args){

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
    if (attrValue && attrValue->valuestring) {
        strcat(online_cmd, "_");
        strcat(online_cmd, attrValue->valuestring);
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

    for (i = 0; i < sizeof(yuba_online_mcp_tools) / sizeof(yuba_online_mcp_tools[0]); i++) {
        struct mcp_tool tool = {
            .name = (char *)yuba_online_mcp_tools[i].name,
            .list = yuba_online_mcp_tool_list,
            .call = yuba_online_mcp_tool_call,
        };
        mcp_tool_add(&tool);
    }

    return 0;
}

SYS_INIT(yuba_common_mcp_tools_init, SYS_INIT_LEVEL_PRE_APPLICATION, 70);
