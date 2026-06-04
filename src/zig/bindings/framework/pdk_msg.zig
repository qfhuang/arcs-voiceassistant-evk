//! Zig bindings for src/framework/pdk_msg.h.
//! Contract owner: voiceassistant src/framework.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("string.h");
    @cInclude("pdk_msg.h");
});

pub const c_api = c;

pub const MsgId = u32;
pub const ButtonAction = c.pdk_msg_button_action_t;
pub const ButtonEvent = c.pdk_msg_button_evt_t;
pub const AudioItem = c.struct_pdk_msg_audio_item;
pub const AudioItems = c.struct_pdk_msg_audio_items;
pub const InvokeRsp = c.struct_pdk_invoke_rsp;
pub const Wakeup = c.struct_pdk_msg_wakeup;
pub const CloudMcpContext = c.pdk_msg_cloud_mcp_context_t;
pub const CloudRecognizedCommand = c.pdk_msg_cloud_recognized_command_t;
pub const CloudRecognitionCommandTimer = c.pdk_msg_cloud_recognition_cmd_timer_t;
pub const CloudSpeakerProfile = c.pdk_msg_cloud_speaker_profile_t;
pub const Callback = c.pdk_msg_cb_t;
pub const InvokeWorker = c.pdk_invoke_worker_t;
pub const InvokeSyncWorker = c.pdk_invoke_sync_worker_t;

pub const DOMAIN_APPLICATION: u32 = c.PDK_DOMAIN_APPLICATION;
pub const DOMAIN_SYSTEM: u32 = c.PDK_DOMAIN_SYSTEM;
pub const DOMAIN_INVOKE: u32 = c.PDK_DOMAIN_INVOKE;
pub const DOMAIN_POWER: u32 = c.PDK_DOMAIN_POWER;
pub const DOMAIN_PLATFORM: u32 = c.PDK_DOMAIN_PLATFORM;
pub const DOMAIN_WIFI: u32 = c.PDK_DOMAIN_WIFI;
pub const DOMAIN_BLE: u32 = c.PDK_DOMAIN_BLE;
pub const DOMAIN_BUTTON: u32 = c.PDK_DOMAIN_BUTTON;
pub const DOMAIN_WAKEUP: u32 = c.PDK_DOMAIN_WAKEUP;
pub const DOMAIN_CLOUD: u32 = c.PDK_DOMAIN_CLOUD;
pub const DOMAIN_PLAYER: u32 = c.PDK_DOMAIN_PLAYER;
pub const DOMAIN_RECORD: u32 = c.PDK_DOMAIN_RECORD;
pub const DOMAIN_ALARM: u32 = c.PDK_DOMAIN_ALARM;
pub const DOMAIN_RECOGNIZED: u32 = c.PDK_DOMAIN_RECOGNIZED;
pub const DOMAIN_PLAY_CONTROL: u32 = c.PDK_DOMAIN_PLAY_CONTROL;
pub const DOMAIN_SCAN: u32 = c.PDK_DOMAIN_SCAN;
pub const DOMAIN_FD: u32 = c.PDK_DOMAIN_FD;

pub const MSG_SYSTEM_NETWORK_PROBE_SUCCESS: MsgId = c.PDK_MSG_SYSTEM_NETWORK_PROBE_SUCCESS;
pub const MSG_PLATFORM_READY: MsgId = c.PDK_MSG_PLATFORM_READY;
pub const MSG_WIFI_DISCONNECTED: MsgId = c.PDK_MSG_WIFI_DISCONNECTED;
pub const MSG_WIFI_IP_GOT: MsgId = c.PDK_MSG_WIFI_IP_GOT;
pub const MSG_WAKEUP_KEYWORD: MsgId = c.PDK_MSG_WAKEUP_KEYWORD;
pub const MSG_WAKEUP_BUTTON_START: MsgId = c.PDK_MSG_WAKEUP_BUTTON_START;
pub const MSG_CLOUD_CONNECTED: MsgId = c.PDK_MSG_CLOUD_CONNECTED;
pub const MSG_CLOUD_DISCONNECTED: MsgId = c.PDK_MSG_CLOUD_DISCONNECTED;
pub const MSG_CLOUD_CLOUD_AUTH_FAILED: MsgId = c.PDK_MSG_CLOUD_CLOUD_AUTH_FAILED;
pub const MSG_CLOUD_CLOUD_AUTH_SUCCESS: MsgId = c.PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS;
pub const MSG_CLOUD_SESSION_STARTING: MsgId = c.PDK_MSG_CLOUD_SESSION_STARTING;
pub const MSG_CLOUD_SESSION_FINISHED: MsgId = c.PDK_MSG_CLOUD_SESSION_FINISHED;
pub const MSG_CLOUD_TTS_URL: MsgId = c.PDK_MSG_CLOUD_TTS_URL;
pub const MSG_CLOUD_IAT_START: MsgId = c.PDK_MSG_CLOUD_IAT_START;
pub const MSG_CLOUD_IAT_UPDATE: MsgId = c.PDK_MSG_CLOUD_IAT_UPDATE;
pub const MSG_CLOUD_IAT_END: MsgId = c.PDK_MSG_CLOUD_IAT_END;
pub const MSG_CLOUD_TTS_TEXT_START: MsgId = c.PDK_MSG_CLOUD_TTS_TEXT_START;
pub const MSG_CLOUD_TTS_TEXT_UPDATE: MsgId = c.PDK_MSG_CLOUD_TTS_TEXT_UPDATE;
pub const MSG_CLOUD_TTS_TEXT_END: MsgId = c.PDK_MSG_CLOUD_TTS_TEXT_END;
pub const MSG_CLOUD_AUDIO_ITEM: MsgId = c.PDK_MSG_CLOUD_AUDIO_ITEM;
pub const MSG_CLOUD_EMOJI: MsgId = c.PDK_MSG_CLOUD_EMOJI;
pub const MSG_CLOUD_MCP_EMOJI: MsgId = c.PDK_MSG_CLOUD_MCP_EMOJI;
pub const MSG_CLOUD_MCP_CHAT_EXIT: MsgId = c.PDK_MSG_CLOUD_MCP_CHAT_EXIT;
pub const MSG_CLOUD_MCP_IMAGE_RECOGNITION: MsgId = c.PDK_MSG_CLOUD_MCP_IMAGE_RECOGNITION;
pub const MSG_CLOUD_ROLE_SETTING_QRCODE: MsgId = c.PDK_MSG_CLOUD_ROLE_SETTING_QRCODE;
pub const MSG_CLOUD_STANDBY_TEXTS: MsgId = c.PDK_MSG_CLOUD_STANDBY_TEXTS;
pub const MSG_CLOUD_SHOW_QRCODE: MsgId = c.PDK_MSG_CLOUD_SHOW_QRCODE;
pub const MSG_CLOUD_OPEN_INFO: MsgId = c.PDK_MSG_CLOUD_OPEN_INFO;
pub const MSG_PLAYER_TTS_PLAYING: MsgId = c.PDK_MSG_PLAYER_TTS_PLAYING;
pub const MSG_PLAYER_TTS_PAUSED: MsgId = c.PDK_MSG_PLAYER_TTS_PAUSED;
pub const MSG_PLAYER_TTS_STOPED: MsgId = c.PDK_MSG_PLAYER_TTS_STOPED;
pub const MSG_BUTTON_CHANGE: MsgId = c.PDK_MSG_BUTTON_CHANGE;
pub const MSG_ALARM_TRIGGER: MsgId = c.PDK_MSG_ALARM_TRIGGER;
pub const MSG_ALARM_CREATE: MsgId = c.PDK_MSG_ALARM_CREATE;
pub const MSG_ALARM_DELETE: MsgId = c.PDK_MSG_ALARM_DELETE;
pub const MSG_RECOGNIZED_OFFLINE_COMMAND: MsgId = c.PDK_MSG_RECOGNIZED_OFFLINE_COMMAND;
pub const MSG_PLAY_CONTROL_PLAY: MsgId = c.PDK_MSG_PLAY_CONTROL_PLAY;
pub const MSG_PLAY_CONTROL_PAUSE: MsgId = c.PDK_MSG_PLAY_CONTROL_PAUSE;
pub const MSG_PLAY_CONTROL_NEXT: MsgId = c.PDK_MSG_PLAY_CONTROL_NEXT;
pub const MSG_PLAY_CONTROL_PREVIOUS: MsgId = c.PDK_MSG_PLAY_CONTROL_PREVIOUS;
pub const MSG_PLAY_CONTROL_REPLAY: MsgId = c.PDK_MSG_PLAY_CONTROL_REPLAY;

pub const BUTTON_ACTION_PRESS_DOWN: ButtonAction = c.PDK_MSG_BUTTON_ACTION_PRESS_DOWN;
pub const BUTTON_ACTION_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_CLICK;
pub const BUTTON_ACTION_DOUBLE_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_DOUBLE_CLICK;
pub const BUTTON_ACTION_TRIPLE_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_TRIPLE_CLICK;
pub const BUTTON_ACTION_QUADRUPLE_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_QUADRUPLE_CLICK;
pub const BUTTON_ACTION_QUINTUPLE_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_QUINTUPLE_CLICK;
pub const BUTTON_ACTION_SEXTUPLE_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_SEXTUPLE_CLICK;
pub const BUTTON_ACTION_SEPTUPLE_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_SEPTUPLE_CLICK;
pub const BUTTON_ACTION_REPEAT_CLICK: ButtonAction = c.PDK_MSG_BUTTON_ACTION_REPEAT_CLICK;
pub const BUTTON_ACTION_SHORT_START: ButtonAction = c.PDK_MSG_BUTTON_ACTION_SHORT_START;
pub const BUTTON_ACTION_SHORT_UP: ButtonAction = c.PDK_MSG_BUTTON_ACTION_SHORT_UP;
pub const BUTTON_ACTION_LONG_START: ButtonAction = c.PDK_MSG_BUTTON_ACTION_LONG_START;
pub const BUTTON_ACTION_LONG_UP: ButtonAction = c.PDK_MSG_BUTTON_ACTION_LONG_UP;
pub const BUTTON_ACTION_LONG_HOLD: ButtonAction = c.PDK_MSG_BUTTON_ACTION_LONG_HOLD;
pub const BUTTON_ACTION_LONG_HOLD_UP: ButtonAction = c.PDK_MSG_BUTTON_ACTION_LONG_HOLD_UP;
pub const BUTTON_ACTION_UNKNOWN: ButtonAction = c.PDK_MSG_BUTTON_ACTION_UNKNOWN;

pub inline fn msgId(domain: u32, event: u32) MsgId {
    return (domain << 16) | event;
}

pub inline fn msgDomain(msg_id: MsgId) u32 {
    return msg_id >> 16;
}

pub inline fn msgEvent(msg_id: MsgId) u32 {
    return msg_id & 0xffff;
}

pub inline fn audioItemsSlice(items: *const AudioItems) []const AudioItem {
    const bytes: [*]const u8 = @ptrCast(items);
    const item_ptr: [*]const AudioItem = @ptrCast(bytes + @sizeOf(AudioItems));
    return item_ptr[0..@intCast(items.cnt)];
}

pub const init = c.pdk_msg_init;
pub const publish = c.pdk_msg_pub;
pub const subscribe = c.pdk_msg_sub;
pub const unsubscribe = c.pdk_msg_unsub;
pub const invoke = c.pdk_invoke;
pub const invokeSync = c.pdk_invoke_sync;
