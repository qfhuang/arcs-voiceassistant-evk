//! Zig bindings for src/middleware/button/lisa_btn.h.
//! Contract owner: voiceassistant src/middleware/button.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("stdbool.h");
    @cInclude("lisa_btn.h");
});

pub const c_api = c;

pub const Event = c.lisa_btn_event_t;
pub const Type = c.lisa_btn_type_t;
pub const Callback = c.lisa_btn_cb_t;
pub const AdcMode = c.lisa_btn_adc_mode_t;
pub const AdcRange = c.lisa_btn_adc_range_t;
pub const TimeConfig = c.lisa_btn_time_config_t;
pub const AdcPin = c.lisa_btn_adc_pin_t;
pub const AdcButton = c.lisa_btn_adc_button_t;
pub const AdcConfig = c.lisa_btn_adc_config_t;
pub const GpioItem = c.lisa_btn_gpio_item_t;
pub const GpioConfig = c.lisa_btn_gpio_config_t;

pub const PRESS_DOWN: Event = c.LISA_BTN_PRESS_DOWN;
pub const PRESS_CLICK: Event = c.LISA_BTN_PRESS_CLICK;
pub const PRESS_DOUBLE_CLICK: Event = c.LISA_BTN_PRESS_DOUBLE_CLICK;
pub const PRESS_TRIPLE_CLICK: Event = c.LISA_BTN_PRESS_TRIPLE_CLICK;
pub const PRESS_QUADRUPLE_CLICK: Event = c.LISA_BTN_PRESS_QUADRUPLE_CLICK;
pub const PRESS_QUINTUPLE_CLICK: Event = c.LISA_BTN_PRESS_QUINTUPLE_CLICK;
pub const PRESS_SEXTUPLE_CLICK: Event = c.LISA_BTN_PRESS_SEXTUPLE_CLICK;
pub const PRESS_SEPTUPLE_CLICK: Event = c.LISA_BTN_PRESS_SEPTUPLE_CLICK;
pub const PRESS_REPEAT_CLICK: Event = c.LISA_BTN_PRESS_REPEAT_CLICK;
pub const PRESS_SHORT_START: Event = c.LISA_BTN_PRESS_SHORT_START;
pub const PRESS_SHORT_UP: Event = c.LISA_BTN_PRESS_SHORT_UP;
pub const PRESS_LONG_START: Event = c.LISA_BTN_PRESS_LONG_START;
pub const PRESS_LONG_UP: Event = c.LISA_BTN_PRESS_LONG_UP;
pub const PRESS_LONG_HOLD: Event = c.LISA_BTN_PRESS_LONG_HOLD;
pub const PRESS_LONG_HOLD_UP: Event = c.LISA_BTN_PRESS_LONG_HOLD_UP;
pub const PRESS_MAX: Event = c.LISA_BTN_PRESS_MAX;
pub const PRESS_NONE: Event = c.LISA_BTN_PRESS_NONE;

pub const TYPE_ADC: Type = c.LISA_BTN_TYPE_ADC;
pub const TYPE_GPIO: Type = c.LISA_BTN_TYPE_GPIO;

pub const ADC_MODE_ONE_TO_ONE: AdcMode = c.LISA_BTN_ADC_MODE_ONE_TO_ONE;
pub const ADC_MODE_ONE_TO_MANY: AdcMode = c.LISA_BTN_ADC_MODE_ONE_TO_MANY;

pub const adcInit = c.lisa_btn_adc_init;
pub const gpioInit = c.lisa_btn_gpio_init;
pub const deinit = c.lisa_btn_deinit;
