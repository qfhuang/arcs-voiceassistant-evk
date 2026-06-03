//! Zig bindings for src/middleware/alarm/alarm.h.
//! Contract owner: voiceassistant src/middleware/alarm.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("alarm.h");
});

pub const c_api = c;

pub const Alarm = c.struct_ls_alarm;
pub const AlarmNvs = c.struct_ls_alarm_nvs;
pub const AlarmTriggerEvent = c.struct_ls_alarm_trigger_event;
pub const AlarmControlEvent = c.struct_ls_alarm_control_event;
pub const Callback = c.ls_alarm_callbacks_t;
pub const UserCallback = c.ls_alarm_user_callback_t;

pub const MAX_COUNT: u32 = c.LS_ALARM_MAX_COUNT;
pub const TEXT_MAX_LEN: u32 = c.LS_ALARM_TEXT_MAX_LEN;

pub const init = c.ls_alarm_init;
pub const insertByTimestamp = c.ls_alarm_insert_by_timestamp;
pub const deleteByTimestamp = c.ls_alarm_delete_by_timestamp;
pub const countGet = c.ls_alarm_count_get;
pub const get = c.ls_alarm_get;
