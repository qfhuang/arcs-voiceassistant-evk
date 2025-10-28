#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "lisa_log.h"
#include "lisa_thread.h"
#include "shell.h"

#include "battery.h"
#include "flexible_button.h"
#include "lisa_btn.h"
#include "adc_sample.h"
#include "Driver_GPADC.h"
#include "IOMuxManager.h"
#include "lisa_timer.h"
#include "arcs_ap.h"

#define TAG "btn"

#define ENUM_TO_STR(e) (#e)

/* ADC按键配置宏定义 */
#define ADC_BUTTON_CHANNEL                  CSK_GPADC_CHANNEL_SEL_4
#define ADC_BUTTON_VOLTAGE_TOLERANCE        (100)                   /* 电压容差±100mV */
#define ADC_BUTTON_1_VOLTAGE                (0)                     /* 按键1电压值0mV */
#define ADC_BUTTON_2_VOLTAGE                (1125)                  /* 按键2电压值1125mV */
#define ADC_BUTTON_3_VOLTAGE                (1666)                  /* 按键3电压值1666mV */
#define ADC_BUTTON_NONE_VOLTAGE             (3300)                  /* 无按键按下时电压值3300mV */

/* 按键时间配置宏定义 */
#define ADC_BUTTON_SHORT_PRESS_TIME         (800)                   /* 短按时间800ms */
#define ADC_BUTTON_LONG_PRESS_TIME          (2000)                  /* 长按时间2000ms */
#define ADC_BUTTON_LONG_HOLD_TIME           (5000)                  /* 长按保持时间5000ms */

/* ADC采样配置宏定义 */
#define ADC_SAMPLE_PRECISION                (2)                     /* ADC采样精度 */
#define ADC_SAMPLE_ENABLE_FILTER            (true)                  /* 启用ADC滤波 */
#define ADC_SAMPLE_REFERENCE_CHANNEL        CSK_GPADC_CHANNEL_SEL_3 /* ADC参考通道 */

/* ADC按键硬件配置宏定义 */
#define ADC_BUTTON_PIN_NUM                  (6)                     /* PB6引脚 */
#define ADC_BUTTON_IOMUX_FUNC               CSK_AON_IOMUX_FUNC_ALTER3  /* 复用功能 */

/* 调试配置宏定义 */
#define ADC_BUTTON_DEBUG_ENABLE             (0)                     /* 启用调试日志 */

struct lisa_btn_ctx {
    void *user;
    lisa_btn_cb_t cb;
    bool is_init;
    flex_button_t btns[LISA_BTN_ID_MAX];
};

static struct lisa_btn_ctx btn_ctx = {0};

/**
 * @brief ADC按键引脚初始化
 */
static void adc_button_pin_init(void)
{
    // 配置PB6为ADC功能
    AON_IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, ADC_BUTTON_PIN_NUM, ADC_BUTTON_IOMUX_FUNC);
    
    LISA_LOGI(TAG, "ADC button pin PB%d initialized", ADC_BUTTON_PIN_NUM);
}

static uint8_t button_lvl_read(lisa_btn_id_t btn_id)
{
    uint16_t adc_voltage;
    int detected_btn_id;
    static uint32_t debug_counter = 0;
    debug_counter++;
    
    /* 读取ADC电压值 */
    adc_voltage = adc_sample_get_channel_value(ADC_BUTTON_CHANNEL);
    
    /* 调试日志：每1000次输出一次ADC电压值 */
#if ADC_BUTTON_DEBUG_ENABLE
    if ((debug_counter % 1000) == 0) {
        LISA_LOGI(TAG, "ADC voltage: %dmV, btn_id: %d", adc_voltage, btn_id);
    }
#endif
    
    /* 根据电压值判断按键 */
    if ((adc_voltage >= (ADC_BUTTON_2_VOLTAGE - ADC_BUTTON_VOLTAGE_TOLERANCE)) && 
        (adc_voltage <= (ADC_BUTTON_2_VOLTAGE + ADC_BUTTON_VOLTAGE_TOLERANCE))) {
        detected_btn_id = 2;  // 按键2
    } else if ((adc_voltage >= (ADC_BUTTON_3_VOLTAGE - ADC_BUTTON_VOLTAGE_TOLERANCE)) && 
               (adc_voltage <= (ADC_BUTTON_3_VOLTAGE + ADC_BUTTON_VOLTAGE_TOLERANCE))) {
        detected_btn_id = 3;  // 按键3
    } else if (adc_voltage <= (ADC_BUTTON_1_VOLTAGE + ADC_BUTTON_VOLTAGE_TOLERANCE)) {
        detected_btn_id = 1;  // 按键1
    } else {
        detected_btn_id = 0;  // 无按键
    }
    
    /* 如果检测到按键，输出调试信息 */
#if ADC_BUTTON_DEBUG_ENABLE
    if (detected_btn_id != 0) {
        LISA_LOGI(TAG, "Button detected! voltage: %dmV, detected_btn_id: %d, request_btn_id: %d", 
                  adc_voltage, detected_btn_id, btn_id);
    }
#endif
    
    /* 映射ADC按键ID到lisa按键ID并返回按下状态 */
    switch (btn_id) {
        case LISA_BTN_ID_ADC_1:
            return (detected_btn_id == 1) ? 1 : 0;
        case LISA_BTN_ID_ADC_2:
            return (detected_btn_id == 2) ? 1 : 0;
        case LISA_BTN_ID_ADC_3:
            return (detected_btn_id == 3) ? 1 : 0;
        default:
            return 0;
    }
}

static uint8_t common_btn_read(void *arg)
{
    flex_button_t *btn = (flex_button_t *)arg;

    return button_lvl_read(btn->id);
}

const char *lisa_btn_evt_desc_get(lisa_btn_event_t evt)
{
    const char *evt_descs[] = {
        "down",       "click",   "double_click", "triple_click", "quadruple_click", "quintuple_click",
        "repeat_click", "short_start", "short_up", "long_start", "long_up", "long_hold",
        "long_hold_up", "max", "none",
    };

    if (evt >= LISA_BTN_PRESS_NONE) {
        return "unknown";
    }

    return evt_descs[evt];
}

static void common_btn_evt_cb(void *arg)
{
    flex_button_t *btn = (flex_button_t *)arg;
    const char *btn_names[] = {"ADC_1", "ADC_2", "ADC_3"};
    const char *btn_name = (btn->id < LISA_BTN_ID_MAX) ? btn_names[btn->id] : "UNKNOWN";
    
    LISA_LOGI(TAG, "btn %s(id:%d), event:%s", btn_name, btn->id, lisa_btn_evt_desc_get(btn->event));

    if (btn_ctx.cb) {
        btn_ctx.cb((lisa_btn_event_t)(btn->event), (void*)(intptr_t)btn->id);
    }
}

static void lisa_btn_task(void *arg)
{
    LISA_LOGI(TAG, "lisa_btn_task enter");
    lisa_thread_mdelay(2000);

    while (1) {
        flex_button_scan();
        lisa_thread_mdelay(20);
    }
}

void lisa_btn_init(lisa_btn_cb_t cb, void *user)
{
    int i;

    if (btn_ctx.is_init) {
        return;
    }

    /* 初始化ADC按键引脚 */
    adc_button_pin_init();
    
    /* 初始化ADC采样模块 */
    adc_sample_init(ADC_SAMPLE_PRECISION, ADC_SAMPLE_ENABLE_FILTER, ADC_SAMPLE_REFERENCE_CHANNEL);
    
    /* 清空按键数组 */
    memset(&btn_ctx.btns[0], 0x0, sizeof(btn_ctx.btns));
    
    /* 注册三个ADC按键 */
    for (i = 0; i < LISA_BTN_ID_MAX; i++) {
        btn_ctx.btns[i].id = i;
        btn_ctx.btns[i].usr_button_read = common_btn_read;
        btn_ctx.btns[i].cb = common_btn_evt_cb;
        btn_ctx.btns[i].pressed_logic_level = 1;  /* ADC按键按下为高电平逻辑 */
        btn_ctx.btns[i].short_press_start_tick = FLEX_MS_TO_SCAN_CNT(ADC_BUTTON_SHORT_PRESS_TIME);
        btn_ctx.btns[i].long_press_start_tick = FLEX_MS_TO_SCAN_CNT(ADC_BUTTON_LONG_PRESS_TIME);
        btn_ctx.btns[i].long_hold_start_tick = FLEX_MS_TO_SCAN_CNT(ADC_BUTTON_LONG_HOLD_TIME);

        LISA_LOGI(TAG, "ADC btn[%d] init: pressed_logic_level=%d", i, btn_ctx.btns[i].pressed_logic_level);
        flex_button_register(&btn_ctx.btns[i]);
    }

    btn_ctx.user = user;
    btn_ctx.cb = cb;

    /* 初始化ADC按键硬件 */
    LISA_LOGI(TAG, "Initializing ADC buttons");
    
    lisa_thread_attr_t attr = {
        .name = "btn",
        .stack_size = 4096,
        .priority = 6,
    };
    lisa_thread_t *td = lisa_thread_create(&attr, lisa_btn_task, NULL);
    LISA_ASSERT(td, "lisa btn task create failed");

    btn_ctx.is_init = true;

    LISA_LOGI(TAG, "lisa btn init done with %d ADC buttons", LISA_BTN_ID_MAX);
}
