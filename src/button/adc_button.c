#include <stdint.h>
#include <stdbool.h>

#include "IOMuxManager.h"
#include "arcs_ap.h"
#include "Driver_GPADC.h"
#include "Driver_GPIO.h"
#include "lisa_log.h"
#include "lisa_mutex.h"
#include "wifi_manager/wifi_manager.h"
#include "adc_sample.h"
#include "adc_button.h"
#include "lisa_timer.h"
#include "assistant_controller.h"
// #include "assistant_controller.h"
// #include "assistant_view.h"

#define TAG "adc_button"

/* ADC按键硬件配置宏定义 */
#define ADC_BUTTON_PIN_NUM                      (6)                     /* PB6引脚 */
#define ADC_BUTTON_IOMUX_FUNC                   CSK_AON_IOMUX_FUNC_ALTER3  /* 复用功能 */
#define ADC_BUTTON_CHANNEL                      CSK_GPADC_CHANNEL_SEL_4    /* ADC通道4 */

/* ADC按键检测配置 */
#define ADC_BUTTON_SAMPLE_PERIOD                (50)                    /* 按键扫描周期50ms */
#define ADC_BUTTON_DEBOUNCE_COUNT               (3)                     /* 消抖次数 */
#define ADC_BUTTON_LONG_PRESS_TIME              (2000)                  /* 长按时间2秒 */

/* ADC按键电压阈值定义 (根据实际硬件调整) */
#define ADC_BUTTON_VOLTAGE_TOLERANCE            (100)                   /* 电压容差±100mV */
#define ADC_BUTTON_1_VOLTAGE                    (0)                     /* 按键1电压值0mV */
#define ADC_BUTTON_2_VOLTAGE                    (1125)                  /* 按键2电压值1000mV */
#define ADC_BUTTON_3_VOLTAGE                    (1666)                  /* 按键3电压值1666mV */
#define ADC_BUTTON_NONE_VOLTAGE                 (3300)                  /* 无按键按下时电压值3300mV */

/* 按键状态管理 */
static lisa_timer_t *adc_button_timer = NULL;
static adc_button_id_t current_button_state = ADC_BUTTON_NONE;
static adc_button_id_t last_button_state = ADC_BUTTON_NONE;
static uint8_t debounce_counter = 0;
static uint32_t button_press_start_time = 0;
static bool long_press_triggered = false;

/* 函数声明 */
static void adc_button_send_event(adc_button_id_t button_id, adc_button_event_t event);

/**
 * @brief ADC按键引脚初始化
 */
static void adc_button_pin_init(void)
{
    // 配置PB6为ADC功能
    AON_IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, ADC_BUTTON_PIN_NUM, ADC_BUTTON_IOMUX_FUNC);
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_06.bit.PAD_AON_GPIOB_06_ANA_SEL = CSK_ANA_IOMUX_FUNC_DEFAULT;
    
    LISA_LOGI(TAG, "ADC button pin PB%d initialized", ADC_BUTTON_PIN_NUM);
}

/**
 * @brief 根据ADC电压值判断按键ID
 * @param voltage ADC电压值(mV)
 * @return adc_button_id_t 按键ID
 */
static adc_button_id_t adc_voltage_to_button_id(uint16_t voltage)
{
    // 按键2: 1000mV ± 100mV (先检查按键2和3，避免被按键1覆盖)
    if ((voltage >= (ADC_BUTTON_2_VOLTAGE - ADC_BUTTON_VOLTAGE_TOLERANCE)) && 
        (voltage <= (ADC_BUTTON_2_VOLTAGE + ADC_BUTTON_VOLTAGE_TOLERANCE))) {
        return ADC_BUTTON_2;
    }
    
    // 按键3: 1666mV ± 100mV
    if ((voltage >= (ADC_BUTTON_3_VOLTAGE - ADC_BUTTON_VOLTAGE_TOLERANCE)) && 
        (voltage <= (ADC_BUTTON_3_VOLTAGE + ADC_BUTTON_VOLTAGE_TOLERANCE))) {
        return ADC_BUTTON_3;
    }
    
    // 按键1: 0mV ± 100mV (最后检查，避免覆盖其他按键)
    if (voltage <= (ADC_BUTTON_1_VOLTAGE + ADC_BUTTON_VOLTAGE_TOLERANCE)) {
        return ADC_BUTTON_1;
    }
    
    // 无按键按下
    return ADC_BUTTON_NONE;
}


/**
 * @brief 发送按键事件
 * @param button_id 按键ID
 * @param event 事件类型
 */
static void adc_button_send_event(adc_button_id_t button_id, adc_button_event_t event)
{
    adc_button_info_t button_info;
    button_info.button_id = button_id;
    button_info.event = event;
    
    const char *event_str[] = {"PRESS", "RELEASE", "LONG_PRESS", "SINGLE_CLICK"};
    LISA_LOGI(TAG, "Button %d %s", button_id, event_str[event]);
    
    // 这里可以添加具体的按键处理逻辑
    // 例如：
    switch (button_id) {
        case ADC_BUTTON_1:
            if (event == ADC_BUTTON_EVENT_PRESS) {
                LISA_LOGI(TAG, "Button 1 pressed - execute action 1");
            } else if (event == ADC_BUTTON_EVENT_SINGLE_CLICK) {
                LISA_LOGI(TAG, "Button 1 single clicked - execute action 1 click");
                extern void app_btn_wakeup(void);
                app_btn_wakeup();
            }
            break;
        case ADC_BUTTON_2:
            if (event == ADC_BUTTON_EVENT_PRESS) {
                LISA_LOGI(TAG, "Button 2 pressed - execute action 2");
            } else if (event == ADC_BUTTON_EVENT_SINGLE_CLICK) {
                LISA_LOGI(TAG, "Button 2 single clicked - execute action 2 click");
                LISA_LOGI(TAG, " toggle info page\n");
                assist_controller_trigger_event(CONTROLLER_EVENT_OPT_TOGGLE_INFO_PAGE, NULL, 0);
            
            }
            break;
        case ADC_BUTTON_3:
            if (event == ADC_BUTTON_EVENT_PRESS) {
                LISA_LOGI(TAG, "Button 3 pressed - execute action 3");
            } else if (event == ADC_BUTTON_EVENT_SINGLE_CLICK) {
                LISA_LOGI(TAG, "Button 3 single clicked - execute action 3 click");
            }else if (event == ADC_BUTTON_EVENT_LONG_PRESS) {
                LISA_LOGI(TAG, "Button 3 long pressed - execute action 3 long press");
                {
                    LISA_LOGI(TAG, "factory reset \n");
                    extern void factory_reset(void);
                    factory_reset();
                    extern int play_factory_reset_audio(void);
                    wifi_mgr_sta_disconnect(false);
                    play_factory_reset_audio();
                }
            }
            break;
        default:
            break;
    }
}

/**
 * @brief ADC按键扫描定时器回调函数
 * @param arg 参数(未使用)
 */
static void adc_button_scan_cb(void *arg)
{
    (void)arg;  // 避免未使用参数警告
    
    uint16_t adc_voltage;
    adc_button_id_t detected_button;
    uint32_t current_time = lv_tick_get();
    
    // 读取ADC电压值
    adc_voltage = adc_sample_get_channel_value(ADC_BUTTON_CHANNEL);
    
    // 根据电压值判断按键
    detected_button = adc_voltage_to_button_id(adc_voltage);
    
    // 消抖处理
    if (detected_button == current_button_state) {
        debounce_counter++;
        if (debounce_counter >= ADC_BUTTON_DEBOUNCE_COUNT) {
            // 状态稳定，检查是否有状态变化
            if (current_button_state != last_button_state) {
                
                // 按键按下事件
                if (current_button_state != ADC_BUTTON_NONE && last_button_state == ADC_BUTTON_NONE) {
                    button_press_start_time = current_time;
                    long_press_triggered = false;
                    adc_button_send_event(current_button_state, ADC_BUTTON_EVENT_PRESS);
                }
                
                // 按键释放事件
                if (current_button_state == ADC_BUTTON_NONE && last_button_state != ADC_BUTTON_NONE) {
                    adc_button_send_event(last_button_state, ADC_BUTTON_EVENT_RELEASE);
                    
                    // 单击检测逻辑
                    if (!long_press_triggered) {  // 只有非长按才触发单击事件
                        adc_button_send_event(last_button_state, ADC_BUTTON_EVENT_SINGLE_CLICK);
                    }
                }
                
                last_button_state = current_button_state;
            }
            
            // 检查长按事件
            if (current_button_state != ADC_BUTTON_NONE && !long_press_triggered) {
                if ((current_time - button_press_start_time) >= ADC_BUTTON_LONG_PRESS_TIME) {
                    long_press_triggered = true;
                    adc_button_send_event(current_button_state, ADC_BUTTON_EVENT_LONG_PRESS);
                }
            }
        }
    } else {
        // 状态发生变化，重置消抖计数器
        current_button_state = detected_button;
        debounce_counter = 0;
    }
    
    // 重启定时器
    lisa_timer_start(adc_button_timer);
}

void adc_button_init(void)
{
    static bool init_flag = false;
    
    if (init_flag) {
        LISA_LOGW(TAG, "ADC button already initialized");
        return;
    }
    
    // 初始化引脚
    adc_button_pin_init();
    
    // 初始化ADC采样 (参考电池代码的初始化方式)
    adc_sample_init(2, true, CSK_GPADC_CHANNEL_SEL_3);
    
    // 创建按键扫描定时器
    adc_button_timer = lisa_timer_create(ADC_BUTTON_SAMPLE_PERIOD, adc_button_scan_cb, NULL);
    if (adc_button_timer) {
        lisa_timer_start(adc_button_timer);
        LISA_LOGI(TAG, "ADC button timer started, scan period: %dms", ADC_BUTTON_SAMPLE_PERIOD);
    } else {
        LISA_LOGE(TAG, "Failed to create ADC button scan timer");
        return;
    }
    
    // 初始化状态变量
    current_button_state = ADC_BUTTON_NONE;
    last_button_state = ADC_BUTTON_NONE;
    debounce_counter = 0;
    button_press_start_time = 0;
    long_press_triggered = false;
    
    init_flag = true;
    LISA_LOGI(TAG, "ADC button initialized successfully");
}

adc_button_id_t adc_button_get_pressed_key(void)
{
    return current_button_state;
}
