//! Zig bindings for src/category/comm/app_datas.h.
//! Contract owner: voiceassistant src/category/comm.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("app_datas.h");
});

pub const c_api = c;

pub const AppDatas = c.struct_app_datas;

pub const WORK_MODE_VOICE_WAKEUP: u32 = c.PDK_WORK_MODE_VOICE_WAKEUP;
pub const WORK_MODE_BUTTON_WAKEUP: u32 = c.PDK_WORK_MODE_BUTTON_WAKEUP;

pub const get = c.get_app_datas;
pub const init = c.app_datas_init;
