//! Zig constants for src/middleware/kv/kv.h.
//! Contract owner: voiceassistant src/middleware/kv.

const c = @cImport({
    @cInclude("kv.h");
});

pub const c_api = c;

pub const KEY_USER_PID = c.KV_KEY_USER_PID;
pub const KEY_USER_SID = c.KV_KEY_USER_SID;
pub const KEY_APPID = c.KV_KEY_APPID;
pub const KEY_APPKEY = c.KV_KEY_APPKEY;
pub const KEY_TOKEN = c.KV_KEY_TOKEN;
pub const KEY_STAGING = c.KV_KEY_STAGING;
pub const KEY_INTERACTIVE_MODE = c.KV_KEY_INTERACTIVE_MODE;
pub const KEY_USER_VOLUME = c.KV_KEY_USER_VOLUME;
pub const KEY_USER_BRIGHTNESS = c.KV_KEY_USER_BRIGHTNESS;
pub const KEY_USER_MIC_GAIN = c.KV_KEY_USER_MIC_GAIN;
pub const KEY_WAKEUP_MODE = c.KV_KEY_WAKEUP_MODE;
pub const KEY_FULL_DUPLEX = c.KV_KEY_FULL_DUPLEX;
pub const KEY_FULL_DUPLEX_TIMEOUT_MS = c.KV_KEY_FULL_DUPLEX_TIMEOUT_MS;
pub const KEY_USER_DEVICE_ID = c.KV_KEY_USER_DEVICE_ID;
