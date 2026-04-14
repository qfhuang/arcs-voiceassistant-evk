#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 模式类型（功能之间互斥） */
typedef enum {
    YUBA_MODE_NONE = 0,      /* 无模式 */
    YUBA_MODE_HEATING,       /* 取暖 */
    YUBA_MODE_BLOW_WIND,     /* 吹风 */
    YUBA_MODE_VENTILATE,     /* 换气 */
    YUBA_MODE_DRY,           /* 干燥 */
    YUBA_MODE_DEODORIZE,     /* 除臭 */
    YUBA_MODE_MAX,
} yuba_mode_type_t;

/* 灯光类型（功能之间不互斥） */
typedef enum {
    YUBA_LIGHT_MAIN = 0,     /* 照明 */
    YUBA_LIGHT_EXT,          /* 外接灯光 */
    YUBA_LIGHT_NIGHT,        /* 小夜灯 */
    YUBA_LIGHT_MAX,
} yuba_light_type_t;

/* 通用功能属性 */
typedef struct {
    bool active;
    char name[32];           /* 功能名称，空则上报"常规" */
    int wind_direction;      /* 风向：1=开启, 0=关闭, -1=暂停, INT32_MIN=无此属性 */
    int wind_speed;          /* 风速：1-5档, 0=无此属性 */
    int temperature;         /* 温度：30-42度, 0=无此属性 */
    int brightness;          /* 亮度：1-100, 0=无此属性 */
} yuba_feature_t;

/* 浴霸设备状态 */
typedef struct {
    bool power_on;

    yuba_mode_type_t mode_type;              /* 当前激活的模式（互斥） */
    yuba_feature_t mode;                     /* 当前模式属性 */

    yuba_feature_t lights[YUBA_LIGHT_MAX];   /* 灯光（不互斥，各自独立） */

    /* 环境信息 */
    int temperature;         /* INT32_MIN 表示未获取 */
    int humidity;            /* -1 表示未获取，有效范围 0-100 */
} yuba_device_status_t;

/**
 * @brief 获取设备状态指针（只读访问）
 */
yuba_device_status_t *yuba_device_status_get(void);

/**
 * @brief 设置电源状态
 * @param on true=开启, false=关闭（关闭时自动清除模式和灯光）
 */
void yuba_device_status_set_power(bool on);

/**
 * @brief 设置当前模式（互斥，会清除旧模式）
 * @param type 模式类型，YUBA_MODE_NONE 表示关闭所有模式
 * @param feature 模式属性，type 为 YUBA_MODE_NONE 时可传 NULL
 */
void yuba_device_status_set_mode(yuba_mode_type_t type, const yuba_feature_t *feature);

/**
 * @brief 设置灯光状态
 * @param type 灯光类型
 * @param feature 灯光属性，active=false 表示关闭该灯
 */
void yuba_device_status_set_light(yuba_light_type_t type, const yuba_feature_t *feature);

/**
 * @brief 设置环境信息
 * @param temperature 温度值，INT32_MIN 表示未获取
 * @param humidity 湿度值 0-100，-1 表示未获取
 */
void yuba_device_status_set_env(int temperature, int humidity);

#ifdef __cplusplus
}
#endif
