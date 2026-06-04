//! Zig bindings for src/middleware/tone/app_tone.h.
//! Contract owner: voiceassistant src/middleware/tone.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("app_tone.h");
});

pub const c_api = c;

pub const Descriptor = c.tone_dsc_t;
pub const Header = c.tone_hdr_t;

pub const MAX_URL_LEN: u32 = c.MAX_URL_LEN;
pub const MAX_COUNT: u32 = c.APP_TONE_MAX_COUNT;
pub const DEFAULT_ADDR: u32 = c.APP_TONE_DEFAULT_ADDR;
pub const DEFAULT_IMAGE_SIZE: u32 = c.APP_TONE_DEFAULT_IMAGE_SIZE;

pub const MAGIC_NONE: u32 = c.TONE_MAGIC_NONE;
pub const MAGIC_DEF: u32 = c.TONE_MAGIC_DEF;
pub const MAGIC_TWO: u32 = c.TONE_MAGIC_TWO;
pub const SKIP_COUNT_NONE: u32 = c.TONE_SKIP_COUNT_NONE;
pub const SKIP_COUNT_TWO: u32 = c.TONE_SKIP_COUNT_TWO;

pub const defaultInit = c.app_tone_default_init;
pub const init = c.app_tone_init;
pub const initEx = c.app_tone_init_ex;
pub const validateImage = c.app_tone_validate_image;
pub const getUrl = c.app_tone_get_url;
pub const reload = c.app_tone_reload;
pub const skipCount = c.app_tone_skip_count;
