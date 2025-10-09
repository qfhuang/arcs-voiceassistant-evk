#ifndef __ADC_BUTTON_H__
#define __ADC_BUTTON_H__

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief ADC按键状态枚举
 */
typedef enum {
    ADC_BUTTON_NONE = 0,        /**< 无按键按下 */
    ADC_BUTTON_1,               /**< 按键1按下 */
    ADC_BUTTON_2,               /**< 按键2按下 */
    ADC_BUTTON_3,               /**< 按键3按下 */
} adc_button_id_t;

/**
 * @brief ADC按键事件类型
 */
typedef enum {
    ADC_BUTTON_EVENT_PRESS = 0,     /**< 按键按下事件 */
    ADC_BUTTON_EVENT_RELEASE,       /**< 按键释放事件 */
    ADC_BUTTON_EVENT_LONG_PRESS,    /**< 长按事件 */
    ADC_BUTTON_EVENT_SINGLE_CLICK,  /**< 单击事件 */
} adc_button_event_t;

/**
 * @brief ADC按键信息结构体
 */
typedef struct {
    adc_button_id_t button_id;      /**< 按键ID */
    adc_button_event_t event;       /**< 按键事件类型 */
} adc_button_info_t;

/**
 * @brief 初始化ADC按键功能
 */
void adc_button_init(void);

/**
 * @brief 获取当前按下的按键ID
 * @return adc_button_id_t 按键ID
 */
adc_button_id_t adc_button_get_pressed_key(void);

#ifdef __cplusplus
}
#endif

#endif /* __ADC_BUTTON_H__ */
