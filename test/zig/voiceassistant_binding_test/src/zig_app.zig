//! Project-level Zig binding contract test for voiceassistant.

const std = @import("std");
const pdk = @import("pdk");
const ebus = @import("ebus");
const registered_module_root = @import("va_contract_root");

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("stddef.h");
    @cInclude("string.h");
    @cInclude("pdk_msg.h");
    @cInclude("app_datas.h");
    @cInclude("pdk_player_comm.h");
    @cInclude("pdk_cloud.h");
    @cInclude("mcp.h");
    @cInclude("kv.h");
    @cInclude("lisa_btn.h");
    @cInclude("alarm.h");
    @cInclude("app_tone.h");
    @cInclude("ebus/ebus.h");
});

const ExpectedPdkMsgCallback = ?*const fn (?*anyopaque, u32, ?*anyopaque, u32, ?*anyopaque) callconv(.C) void;
const ExpectedPdkInvokeWorker = ?*const fn (?*anyopaque, u32) callconv(.C) void;
const ExpectedPdkInvoke = *const fn (pdk.c.msg.InvokeWorker, ?*anyopaque, u32) callconv(.C) c_int;
const ExpectedPdkInvokeSyncWorker = ?*const fn (?*anyopaque, u32, ?*pdk.c.msg.InvokeRsp) callconv(.C) void;
const ExpectedPdkInvokeSync = *const fn (pdk.c.msg.InvokeSyncWorker, ?*anyopaque, u32, ?*pdk.c.msg.InvokeRsp, u32) callconv(.C) c_int;
const ExpectedCloudConnect = *const fn (?*pdk.c.cloud.ConnectConfig) callconv(.C) c_int;
const ExpectedCloudChatStart = *const fn (?*pdk.c.cloud.ChatConfig) callconv(.C) c_int;
const ExpectedCloudNoArgInt = *const fn () callconv(.C) c_int;
const ExpectedCloudChatSendAudio = *const fn ([*c]u8, c_int) callconv(.C) c_int;
const ExpectedCloudImageRecognition = *const fn ([*c]u8, u32) callconv(.C) c_int;
const ExpectedCloudTokenGet = *const fn () callconv(.C) [*c]u8;
const ExpectedCloudUploadJpegImage = *const fn ([*c]const u8, pdk.c.cloud.Size, [*c][*c]u8) callconv(.C) c_int;
const ExpectedCloudJpegImageUrlFree = *const fn (?*anyopaque) callconv(.C) void;
const ExpectedCloudTextFn = *const fn ([*c]const u8) callconv(.C) c_int;
const ExpectedMcpListCallback = ?*const fn ([*c]const u8) callconv(.C) ?*pdk.c.mcp.CJson;
const ExpectedMcpCallCallback = ?*const fn ([*c]const u8, [*c]const u8, ?*pdk.c.mcp.CJson) callconv(.C) ?*pdk.c.mcp.CJson;
const ExpectedMcpRespondCallResult = *const fn ([*c]const u8, ?*pdk.c.mcp.CJson) callconv(.C) c_int;
const ExpectedMcpHelperAddProperty = *const fn (?*pdk.c.mcp.CJson, [:0]const u8, [:0]const u8, [:0]const u8, bool) void;
const ExpectedMcpHelperAddEnumProperty = *const fn (?*pdk.c.mcp.CJson, [:0]const u8, [:0]const u8, []const [:0]const u8, bool) void;
const ExpectedMcpHelperStringArg = *const fn (?*pdk.c.mcp.CJson, [:0]const u8) ?[*c]u8;
const ExpectedMcpHelperAtoi = *const fn ([*c]const u8) c_int;
const ExpectedMcpHelperTextResult = *const fn ([*c]const u8, [*c]const u8) ?*pdk.c.mcp.CJson;
const ExpectedMcpHelperCompletedResult = *const fn ([*c]const u8) ?*pdk.c.mcp.CJson;
const ExpectedMcpHelperImageUrlResult = *const fn ([*c]const u8) ?*pdk.c.mcp.CJson;
const ExpectedToneGetUrl = *const fn (u16) callconv(.C) [*c]u8;

const ebus_contract_bus_name: [:0]const u8 = "zig.ebus.contract";
const ebus_contract_channel_name: [:0]const u8 = "zig.ebus.contract.default";
const ebus_contract_event_code: u32 = 0x1234;
const ebus_contract_ignored_event_code: u32 = 0x1235;
const ebus_contract_magic: u32 = 0x4542_5553;
const ebus_contract_value: u16 = 0x5a47;

const EbusContractPayload = extern struct {
    magic: u32,
    value: u16,
};

var ebus_contract_hits: u32 = 0;
var ebus_contract_failures: u32 = 0;
var ebus_contract_channel: ?*ebus.Channel = null;
var ebus_contract_user_marker: u32 = 0x5641_4555;

fn ebusContractCallback(
    chn: ?*ebus.Channel,
    code: u32,
    message: ?*anyopaque,
    msg_size: u32,
    user_data: ?*anyopaque,
) callconv(.C) c_int {
    ebus_contract_hits += 1;

    if (chn != ebus_contract_channel) {
        ebus_contract_failures += 1;
    }
    if (code != ebus_contract_event_code) {
        ebus_contract_failures += 1;
    }
    if (msg_size != @sizeOf(EbusContractPayload) or message == null) {
        ebus_contract_failures += 1;
        return ebus.OK;
    }

    const expected_user: ?*anyopaque = @ptrCast(&ebus_contract_user_marker);
    if (user_data != expected_user) {
        ebus_contract_failures += 1;
    }

    const payload: *const EbusContractPayload = @ptrCast(@alignCast(message.?));
    if (payload.magic != ebus_contract_magic or payload.value != ebus_contract_value) {
        ebus_contract_failures += 1;
    }

    return ebus.OK;
}

comptime {
    std.debug.assert(pdk.c.msg.DOMAIN_BUTTON == c.PDK_DOMAIN_BUTTON);
    std.debug.assert(pdk.c.msg.DOMAIN_RECOGNIZED == c.PDK_DOMAIN_RECOGNIZED);
    std.debug.assert(pdk.c.msg.DOMAIN_CLOUD == c.PDK_DOMAIN_CLOUD);
    std.debug.assert(pdk.c.msg.DOMAIN_PLAY_CONTROL == c.PDK_DOMAIN_PLAY_CONTROL);
    std.debug.assert(pdk.c.msg.MSG_PLATFORM_READY == c.PDK_MSG_PLATFORM_READY);
    std.debug.assert(pdk.c.msg.MSG_WIFI_DISCONNECTED == c.PDK_MSG_WIFI_DISCONNECTED);
    std.debug.assert(pdk.c.msg.MSG_WAKEUP_KEYWORD == c.PDK_MSG_WAKEUP_KEYWORD);
    std.debug.assert(pdk.c.msg.MSG_WAKEUP_BUTTON_START == c.PDK_MSG_WAKEUP_BUTTON_START);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_CONNECTED == c.PDK_MSG_CLOUD_CONNECTED);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_DISCONNECTED == c.PDK_MSG_CLOUD_DISCONNECTED);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_CLOUD_AUTH_FAILED == c.PDK_MSG_CLOUD_CLOUD_AUTH_FAILED);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_CLOUD_AUTH_SUCCESS == c.PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_SESSION_STARTING == c.PDK_MSG_CLOUD_SESSION_STARTING);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_SESSION_FINISHED == c.PDK_MSG_CLOUD_SESSION_FINISHED);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_TTS_URL == c.PDK_MSG_CLOUD_TTS_URL);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_IAT_START == c.PDK_MSG_CLOUD_IAT_START);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_IAT_UPDATE == c.PDK_MSG_CLOUD_IAT_UPDATE);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_IAT_END == c.PDK_MSG_CLOUD_IAT_END);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_TTS_TEXT_START == c.PDK_MSG_CLOUD_TTS_TEXT_START);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_TTS_TEXT_UPDATE == c.PDK_MSG_CLOUD_TTS_TEXT_UPDATE);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_TTS_TEXT_END == c.PDK_MSG_CLOUD_TTS_TEXT_END);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_AUDIO_ITEM == c.PDK_MSG_CLOUD_AUDIO_ITEM);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_EMOJI == c.PDK_MSG_CLOUD_EMOJI);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_MCP_EMOJI == c.PDK_MSG_CLOUD_MCP_EMOJI);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_MCP_IMAGE_RECOGNITION == c.PDK_MSG_CLOUD_MCP_IMAGE_RECOGNITION);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_STANDBY_TEXTS == c.PDK_MSG_CLOUD_STANDBY_TEXTS);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_SHOW_QRCODE == c.PDK_MSG_CLOUD_SHOW_QRCODE);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_OPEN_INFO == c.PDK_MSG_CLOUD_OPEN_INFO);
    std.debug.assert(pdk.c.msg.MSG_BUTTON_CHANGE == c.PDK_MSG_BUTTON_CHANGE);
    std.debug.assert(pdk.c.msg.MSG_BUTTON_CHANGE == pdk.c.msg.msgId(pdk.c.msg.DOMAIN_BUTTON, 0));
    std.debug.assert(pdk.c.msg.msgDomain(pdk.c.msg.MSG_BUTTON_CHANGE) == pdk.c.msg.DOMAIN_BUTTON);
    std.debug.assert(pdk.c.msg.msgEvent(pdk.c.msg.MSG_BUTTON_CHANGE) == 0);
    std.debug.assert(pdk.c.msg.MSG_CLOUD_MCP_CHAT_EXIT == c.PDK_MSG_CLOUD_MCP_CHAT_EXIT);
    std.debug.assert(pdk.c.msg.MSG_PLAYER_TTS_PLAYING == c.PDK_MSG_PLAYER_TTS_PLAYING);
    std.debug.assert(pdk.c.msg.MSG_PLAYER_TTS_PAUSED == c.PDK_MSG_PLAYER_TTS_PAUSED);
    std.debug.assert(pdk.c.msg.MSG_PLAYER_TTS_STOPED == c.PDK_MSG_PLAYER_TTS_STOPED);
    std.debug.assert(pdk.c.msg.MSG_ALARM_TRIGGER == c.PDK_MSG_ALARM_TRIGGER);
    std.debug.assert(pdk.c.msg.MSG_ALARM_CREATE == c.PDK_MSG_ALARM_CREATE);
    std.debug.assert(pdk.c.msg.MSG_ALARM_DELETE == c.PDK_MSG_ALARM_DELETE);
    std.debug.assert(pdk.c.msg.MSG_RECOGNIZED_OFFLINE_COMMAND == c.PDK_MSG_RECOGNIZED_OFFLINE_COMMAND);
    std.debug.assert(pdk.c.msg.MSG_RECOGNIZED_OFFLINE_COMMAND == pdk.c.msg.msgId(pdk.c.msg.DOMAIN_RECOGNIZED, 1));
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_PLAY == c.PDK_MSG_PLAY_CONTROL_PLAY);
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_PAUSE == c.PDK_MSG_PLAY_CONTROL_PAUSE);
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_NEXT == c.PDK_MSG_PLAY_CONTROL_NEXT);
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_PREVIOUS == c.PDK_MSG_PLAY_CONTROL_PREVIOUS);
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_REPLAY == c.PDK_MSG_PLAY_CONTROL_REPLAY);
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_PLAY == pdk.c.msg.msgId(pdk.c.msg.DOMAIN_PLAY_CONTROL, 1));
    std.debug.assert(pdk.c.msg.MSG_PLAY_CONTROL_REPLAY == pdk.c.msg.msgId(pdk.c.msg.DOMAIN_PLAY_CONTROL, 5));

    std.debug.assert(pdk.c.msg.BUTTON_ACTION_CLICK == c.PDK_MSG_BUTTON_ACTION_CLICK);
    std.debug.assert(pdk.c.msg.BUTTON_ACTION_REPEAT_CLICK == c.PDK_MSG_BUTTON_ACTION_REPEAT_CLICK);
    std.debug.assert(pdk.c.msg.BUTTON_ACTION_UNKNOWN == c.PDK_MSG_BUTTON_ACTION_UNKNOWN);

    std.debug.assert(@sizeOf(pdk.c.msg.ButtonEvent) == @sizeOf(c.pdk_msg_button_evt_t));
    std.debug.assert(@alignOf(pdk.c.msg.ButtonEvent) == @alignOf(c.pdk_msg_button_evt_t));
    std.debug.assert(@offsetOf(pdk.c.msg.ButtonEvent, "button_id") == @offsetOf(c.pdk_msg_button_evt_t, "button_id"));
    std.debug.assert(@offsetOf(pdk.c.msg.ButtonEvent, "action") == @offsetOf(c.pdk_msg_button_evt_t, "action"));

    std.debug.assert(@sizeOf(pdk.c.msg.AudioItem) == @sizeOf(c.struct_pdk_msg_audio_item));
    std.debug.assert(@alignOf(pdk.c.msg.AudioItem) == @alignOf(c.struct_pdk_msg_audio_item));
    std.debug.assert(@offsetOf(pdk.c.msg.AudioItem, "playable") == @offsetOf(c.struct_pdk_msg_audio_item, "playable"));
    std.debug.assert(@offsetOf(pdk.c.msg.AudioItem, "name") == @offsetOf(c.struct_pdk_msg_audio_item, "name"));
    std.debug.assert(@sizeOf(pdk.c.msg.AudioItems) == @sizeOf(c.struct_pdk_msg_audio_items));
    std.debug.assert(@alignOf(pdk.c.msg.AudioItems) == @alignOf(c.struct_pdk_msg_audio_items));
    std.debug.assert(@offsetOf(pdk.c.msg.AudioItems, "cnt") == @offsetOf(c.struct_pdk_msg_audio_items, "cnt"));

    std.debug.assert(@sizeOf(pdk.c.msg.CloudRecognizedCommand) == @sizeOf(c.pdk_msg_cloud_recognized_command_t));
    std.debug.assert(@alignOf(pdk.c.msg.CloudRecognizedCommand) == @alignOf(c.pdk_msg_cloud_recognized_command_t));
    std.debug.assert(@offsetOf(pdk.c.msg.CloudRecognizedCommand, "context") == @offsetOf(c.pdk_msg_cloud_recognized_command_t, "context"));
    std.debug.assert(@offsetOf(pdk.c.msg.CloudRecognizedCommand, "command") == @offsetOf(c.pdk_msg_cloud_recognized_command_t, "command"));

    const callback_null: pdk.c.msg.Callback = null;
    const expected_callback_null: ExpectedPdkMsgCallback = callback_null;
    _ = expected_callback_null;
    const invoke_worker_null: pdk.c.msg.InvokeWorker = null;
    const expected_invoke_worker_null: ExpectedPdkInvokeWorker = invoke_worker_null;
    _ = expected_invoke_worker_null;
    const invoke_fn: ExpectedPdkInvoke = &pdk.c.msg.invoke;
    _ = invoke_fn;
    std.debug.assert(@sizeOf(pdk.c.msg.InvokeRsp) == @sizeOf(c.struct_pdk_invoke_rsp));
    std.debug.assert(@alignOf(pdk.c.msg.InvokeRsp) == @alignOf(c.struct_pdk_invoke_rsp));
    std.debug.assert(@offsetOf(pdk.c.msg.InvokeRsp, "err") == @offsetOf(c.struct_pdk_invoke_rsp, "err"));
    const invoke_sync_worker_null: pdk.c.msg.InvokeSyncWorker = null;
    const expected_invoke_sync_worker_null: ExpectedPdkInvokeSyncWorker = invoke_sync_worker_null;
    _ = expected_invoke_sync_worker_null;
    const invoke_sync_fn: ExpectedPdkInvokeSync = &pdk.c.msg.invokeSync;
    _ = invoke_sync_fn;

    std.debug.assert(@sizeOf(pdk.c.app_datas.AppDatas) == @sizeOf(c.struct_app_datas));
    std.debug.assert(@alignOf(pdk.c.app_datas.AppDatas) == @alignOf(c.struct_app_datas));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "pid") == @offsetOf(c.struct_app_datas, "pid"));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "wifi_connected") == @offsetOf(c.struct_app_datas, "wifi_connected"));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "pdk_cloud_connected") == @offsetOf(c.struct_app_datas, "pdk_cloud_connected"));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "auth_failed") == @offsetOf(c.struct_app_datas, "auth_failed"));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "can_wakeup") == @offsetOf(c.struct_app_datas, "can_wakeup"));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "pdk_work_mode") == @offsetOf(c.struct_app_datas, "pdk_work_mode"));
    std.debug.assert(@offsetOf(pdk.c.app_datas.AppDatas, "scan_language") == @offsetOf(c.struct_app_datas, "scan_language"));
    std.debug.assert(pdk.c.app_datas.WORK_MODE_VOICE_WAKEUP == c.PDK_WORK_MODE_VOICE_WAKEUP);
    std.debug.assert(pdk.c.app_datas.WORK_MODE_BUTTON_WAKEUP == c.PDK_WORK_MODE_BUTTON_WAKEUP);

    std.debug.assert(pdk.c.player.MAX_PLAYLIST_SIZE == c.MAX_PLAYLIST_SIZE);
    std.debug.assert(pdk.c.player.CMD_PLAY_TONE == c.PLAYER_CMD_PLAY_TONE);
    std.debug.assert(pdk.c.player.CMD_PLAY_TTS == c.PLAYER_CMD_PLAY_TTS);
    std.debug.assert(pdk.c.player.CMD_PLAY_ARRAY == c.PLAYER_CMD_PLAY_ARRAY);
    std.debug.assert(pdk.c.player.CMD_MUSIC_RESUME == c.PLAYER_CMD_MUSIC_RESUME);
    std.debug.assert(pdk.c.player.CMD_MUSIC_PAUSE == c.PLAYER_CMD_MUSIC_PAUSE);
    std.debug.assert(pdk.c.player.CMD_MUSIC_NEXT == c.PLAYER_CMD_MUSIC_NEXT);
    std.debug.assert(pdk.c.player.CMD_MUSIC_PREV == c.PLAYER_CMD_MUSIC_PREV);
    std.debug.assert(pdk.c.player.CMD_MUSIC_REPLAY == c.PLAYER_CMD_MUSIC_REPLAY);
    std.debug.assert(pdk.c.player.CMD_STOP_TTS == c.PLAYER_CMD_STOP_TTS);
    std.debug.assert(pdk.c.player.CMD_STOP_MUSIC == c.PLAYER_CMD_STOP_MUSIC);
    std.debug.assert(@sizeOf(pdk.c.player.PlayerCommand) == @sizeOf(c.player_cmd_t));
    std.debug.assert(@alignOf(pdk.c.player.PlayerCommand) == @alignOf(c.player_cmd_t));
    std.debug.assert(@offsetOf(pdk.c.player.PlayerCommand, "cmd") == @offsetOf(c.player_cmd_t, "cmd"));
    std.debug.assert(@offsetOf(pdk.c.player.PlayerCommand, "unnamed_0") == @offsetOf(c.player_cmd_t, "unnamed_0"));
    std.debug.assert(@sizeOf(pdk.c.player.PlaylistItem) == @sizeOf(c.playlist_item_t));
    std.debug.assert(@alignOf(pdk.c.player.PlaylistItem) == @alignOf(c.playlist_item_t));

    std.debug.assert(@sizeOf(pdk.c.cloud.ChatConfig) == @sizeOf(c.struct_pdk_cloud_chat_config));
    std.debug.assert(@alignOf(pdk.c.cloud.ChatConfig) == @alignOf(c.struct_pdk_cloud_chat_config));
    std.debug.assert(@offsetOf(pdk.c.cloud.ChatConfig, "full_duplex") == @offsetOf(c.struct_pdk_cloud_chat_config, "full_duplex"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ChatConfig, "timeout_ms") == @offsetOf(c.struct_pdk_cloud_chat_config, "timeout_ms"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ChatConfig, "oneshot") == @offsetOf(c.struct_pdk_cloud_chat_config, "oneshot"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ChatConfig, "words") == @offsetOf(c.struct_pdk_cloud_chat_config, "words"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ChatConfig, "words_cnt") == @offsetOf(c.struct_pdk_cloud_chat_config, "words_cnt"));

    std.debug.assert(@sizeOf(pdk.c.cloud.ConnectConfig) == @sizeOf(c.struct_voice_cloud_connect_config));
    std.debug.assert(@alignOf(pdk.c.cloud.ConnectConfig) == @alignOf(c.struct_voice_cloud_connect_config));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "pid") == @offsetOf(c.struct_voice_cloud_connect_config, "pid"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "sid") == @offsetOf(c.struct_voice_cloud_connect_config, "sid"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "did") == @offsetOf(c.struct_voice_cloud_connect_config, "did"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "auto_reconn") == @offsetOf(c.struct_voice_cloud_connect_config, "auto_reconn"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "reconn_interval_ms") == @offsetOf(c.struct_voice_cloud_connect_config, "reconn_interval_ms"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "staging_mode") == @offsetOf(c.struct_voice_cloud_connect_config, "staging_mode"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "host") == @offsetOf(c.struct_voice_cloud_connect_config, "host"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "host_staging") == @offsetOf(c.struct_voice_cloud_connect_config, "host_staging"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "token_url") == @offsetOf(c.struct_voice_cloud_connect_config, "token_url"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "token_url_staging") == @offsetOf(c.struct_voice_cloud_connect_config, "token_url_staging"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "music_active_url") == @offsetOf(c.struct_voice_cloud_connect_config, "music_active_url"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "music_tranlink_url") == @offsetOf(c.struct_voice_cloud_connect_config, "music_tranlink_url"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "port") == @offsetOf(c.struct_voice_cloud_connect_config, "port"));
    std.debug.assert(@offsetOf(pdk.c.cloud.ConnectConfig, "scheme") == @offsetOf(c.struct_voice_cloud_connect_config, "scheme"));

    const cloud_connect_fn: ExpectedCloudConnect = &pdk.c.cloud.connect;
    const cloud_chat_start_fn: ExpectedCloudChatStart = &pdk.c.cloud.chatStart;
    const cloud_chat_stop_fn: ExpectedCloudNoArgInt = &pdk.c.cloud.chatStop;
    const cloud_chat_send_audio_fn: ExpectedCloudChatSendAudio = &pdk.c.cloud.chatSendAudio;
    const cloud_image_recognition_fn: ExpectedCloudImageRecognition = &pdk.c.cloud.imageRecognition;
    const cloud_audio_recognition_start_fn: ExpectedCloudNoArgInt = &pdk.c.cloud.audioRecognitionStart;
    const cloud_audio_recognition_stop_fn: ExpectedCloudNoArgInt = &pdk.c.cloud.audioRecognitionStop;
    const cloud_token_get_fn: ExpectedCloudTokenGet = &pdk.c.cloud.tokenGet;
    const cloud_upload_jpeg_image_fn: ExpectedCloudUploadJpegImage = &pdk.c.cloud.uploadJpegImage;
    const cloud_jpeg_image_url_free_fn: ExpectedCloudJpegImageUrlFree = &pdk.c.cloud.jpegImageUrlFree;
    const cloud_tts_synth_raw_fn: ExpectedCloudTextFn = &pdk.c.cloud.ttsSynthRaw;
    const cloud_is_connected_fn: ExpectedCloudNoArgInt = &pdk.c.cloud.isConnected;
    const cloud_send_text_frame_fn: ExpectedCloudTextFn = &pdk.c.cloud.sendTextFrame;
    _ = cloud_connect_fn;
    _ = cloud_chat_start_fn;
    _ = cloud_chat_stop_fn;
    _ = cloud_chat_send_audio_fn;
    _ = cloud_image_recognition_fn;
    _ = cloud_audio_recognition_start_fn;
    _ = cloud_audio_recognition_stop_fn;
    _ = cloud_token_get_fn;
    _ = cloud_upload_jpeg_image_fn;
    _ = cloud_jpeg_image_url_free_fn;
    _ = cloud_tts_synth_raw_fn;
    _ = cloud_is_connected_fn;
    _ = cloud_send_text_frame_fn;
    std.debug.assert(@TypeOf(pdk.c.cloud.ttsSynth) == fn ([:0]const u8) c_int);

    std.debug.assert(@sizeOf(pdk.c.mcp.Tool) == @sizeOf(c.struct_mcp_tool));
    std.debug.assert(@alignOf(pdk.c.mcp.Tool) == @alignOf(c.struct_mcp_tool));
    std.debug.assert(@offsetOf(pdk.c.mcp.Tool, "name") == @offsetOf(c.struct_mcp_tool, "name"));
    std.debug.assert(@offsetOf(pdk.c.mcp.Tool, "list") == @offsetOf(c.struct_mcp_tool, "list"));
    std.debug.assert(@offsetOf(pdk.c.mcp.Tool, "call") == @offsetOf(c.struct_mcp_tool, "call"));
    const mcp_list_null: pdk.c.mcp.ListCallback = null;
    const expected_mcp_list_null: ExpectedMcpListCallback = mcp_list_null;
    _ = expected_mcp_list_null;
    const mcp_call_null: pdk.c.mcp.CallCallback = null;
    const expected_mcp_call_null: ExpectedMcpCallCallback = mcp_call_null;
    _ = expected_mcp_call_null;
    const mcp_respond_call_result_fn: ExpectedMcpRespondCallResult = &pdk.c.mcp.respondCallResult;
    _ = mcp_respond_call_result_fn;
    const mcp_helper_add_property_fn: ExpectedMcpHelperAddProperty = &pdk.mcp.addProperty;
    const mcp_helper_add_enum_property_fn: ExpectedMcpHelperAddEnumProperty = &pdk.mcp.addEnumProperty;
    const mcp_helper_string_arg_fn: ExpectedMcpHelperStringArg = &pdk.mcp.stringArg;
    const mcp_helper_atoi_fn: ExpectedMcpHelperAtoi = &pdk.mcp.atoi;
    const mcp_helper_text_result_fn: ExpectedMcpHelperTextResult = &pdk.mcp.textResult;
    const mcp_helper_completed_result_fn: ExpectedMcpHelperCompletedResult = &pdk.mcp.completedResult;
    const mcp_helper_image_url_result_fn: ExpectedMcpHelperImageUrlResult = &pdk.mcp.imageUrlResult;
    _ = mcp_helper_add_property_fn;
    _ = mcp_helper_add_enum_property_fn;
    _ = mcp_helper_string_arg_fn;
    _ = mcp_helper_atoi_fn;
    _ = mcp_helper_text_result_fn;
    _ = mcp_helper_completed_result_fn;
    _ = mcp_helper_image_url_result_fn;
    std.debug.assert(std.mem.eql(u8, pdk.mcp.type_boolean, "boolean"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.type_integer, "integer"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.type_string, "string"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.type_array, "array"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.type_object, "object"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_content, "content"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_data, "data"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_is_error, "isError"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_items, "items"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_mime_type, "mimeType"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_properties, "properties"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.field_required, "required"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.result_image_type, "image"));
    std.debug.assert(std.mem.eql(u8, pdk.mcp.image_mime_type_url, "url"));

    std.debug.assert(pdk.c.button.PRESS_DOWN == c.LISA_BTN_PRESS_DOWN);
    std.debug.assert(pdk.c.button.PRESS_CLICK == c.LISA_BTN_PRESS_CLICK);
    std.debug.assert(pdk.c.button.PRESS_REPEAT_CLICK == c.LISA_BTN_PRESS_REPEAT_CLICK);
    std.debug.assert(pdk.c.button.PRESS_LONG_HOLD_UP == c.LISA_BTN_PRESS_LONG_HOLD_UP);
    std.debug.assert(pdk.c.button.ADC_MODE_ONE_TO_MANY == c.LISA_BTN_ADC_MODE_ONE_TO_MANY);
    std.debug.assert(@sizeOf(pdk.c.button.AdcRange) == @sizeOf(c.lisa_btn_adc_range_t));
    std.debug.assert(@alignOf(pdk.c.button.AdcRange) == @alignOf(c.lisa_btn_adc_range_t));
    std.debug.assert(@offsetOf(pdk.c.button.AdcRange, "voltage_min") == @offsetOf(c.lisa_btn_adc_range_t, "voltage_min"));
    std.debug.assert(@offsetOf(pdk.c.button.AdcRange, "voltage_max") == @offsetOf(c.lisa_btn_adc_range_t, "voltage_max"));
    std.debug.assert(@sizeOf(pdk.c.button.TimeConfig) == @sizeOf(c.lisa_btn_time_config_t));
    std.debug.assert(@alignOf(pdk.c.button.TimeConfig) == @alignOf(c.lisa_btn_time_config_t));
    std.debug.assert(@sizeOf(pdk.c.button.AdcPin) == @sizeOf(c.lisa_btn_adc_pin_t));
    std.debug.assert(@alignOf(pdk.c.button.AdcPin) == @alignOf(c.lisa_btn_adc_pin_t));
    std.debug.assert(@sizeOf(pdk.c.button.AdcConfig) == @sizeOf(c.lisa_btn_adc_config_t));
    std.debug.assert(@alignOf(pdk.c.button.AdcConfig) == @alignOf(c.lisa_btn_adc_config_t));
    std.debug.assert(@offsetOf(pdk.c.button.AdcConfig, "adc_dev_name") == @offsetOf(c.lisa_btn_adc_config_t, "adc_dev_name"));
    std.debug.assert(@offsetOf(pdk.c.button.AdcConfig, "one_to_many") == @offsetOf(c.lisa_btn_adc_config_t, "one_to_many"));
    std.debug.assert(@offsetOf(pdk.c.button.AdcConfig, "time_config") == @offsetOf(c.lisa_btn_adc_config_t, "time_config"));
    std.debug.assert(@offsetOf(pdk.c.button.AdcConfig, "callback") == @offsetOf(c.lisa_btn_adc_config_t, "callback"));

    std.debug.assert(pdk.c.alarm.MAX_COUNT == c.LS_ALARM_MAX_COUNT);
    std.debug.assert(pdk.c.alarm.TEXT_MAX_LEN == c.LS_ALARM_TEXT_MAX_LEN);
    std.debug.assert(@sizeOf(pdk.c.alarm.Alarm) == @sizeOf(c.struct_ls_alarm));
    std.debug.assert(@alignOf(pdk.c.alarm.Alarm) == @alignOf(c.struct_ls_alarm));
    std.debug.assert(@offsetOf(pdk.c.alarm.Alarm, "timestamp") == @offsetOf(c.struct_ls_alarm, "timestamp"));
    std.debug.assert(@offsetOf(pdk.c.alarm.Alarm, "text") == @offsetOf(c.struct_ls_alarm, "text"));
    std.debug.assert(@sizeOf(pdk.c.alarm.AlarmTriggerEvent) == @sizeOf(c.struct_ls_alarm_trigger_event));
    std.debug.assert(@alignOf(pdk.c.alarm.AlarmTriggerEvent) == @alignOf(c.struct_ls_alarm_trigger_event));
    const alarm_user_callback_null: pdk.c.alarm.UserCallback = null;
    const expected_alarm_user_callback_null: c.ls_alarm_user_callback_t = alarm_user_callback_null;
    _ = expected_alarm_user_callback_null;

    std.debug.assert(pdk.c.tone.MAX_URL_LEN == c.MAX_URL_LEN);
    std.debug.assert(pdk.c.tone.MAX_COUNT == c.APP_TONE_MAX_COUNT);
    std.debug.assert(pdk.c.tone.DEFAULT_ADDR == c.APP_TONE_DEFAULT_ADDR);
    std.debug.assert(pdk.c.tone.DEFAULT_IMAGE_SIZE == c.APP_TONE_DEFAULT_IMAGE_SIZE);
    std.debug.assert(pdk.c.tone.MAGIC_NONE == c.TONE_MAGIC_NONE);
    std.debug.assert(pdk.c.tone.MAGIC_DEF == c.TONE_MAGIC_DEF);
    std.debug.assert(pdk.c.tone.MAGIC_TWO == c.TONE_MAGIC_TWO);
    std.debug.assert(pdk.c.tone.SKIP_COUNT_NONE == c.TONE_SKIP_COUNT_NONE);
    std.debug.assert(pdk.c.tone.SKIP_COUNT_TWO == c.TONE_SKIP_COUNT_TWO);
    std.debug.assert(@sizeOf(pdk.c.tone.Descriptor) == @sizeOf(c.tone_dsc_t));
    std.debug.assert(@alignOf(pdk.c.tone.Descriptor) == @alignOf(c.tone_dsc_t));
    std.debug.assert(@offsetOf(pdk.c.tone.Descriptor, "tone_id") == @offsetOf(c.tone_dsc_t, "tone_id"));
    std.debug.assert(@offsetOf(pdk.c.tone.Descriptor, "url") == @offsetOf(c.tone_dsc_t, "url"));
    std.debug.assert(@sizeOf(pdk.c.tone.Header) == @sizeOf(c.tone_hdr_t));
    std.debug.assert(@alignOf(pdk.c.tone.Header) == @alignOf(c.tone_hdr_t));
    std.debug.assert(@offsetOf(pdk.c.tone.Header, "total_cnt") == @offsetOf(c.tone_hdr_t, "total_cnt"));
    std.debug.assert(@offsetOf(pdk.c.tone.Header, "item") == @offsetOf(c.tone_hdr_t, "item"));
    const tone_get_url: ExpectedToneGetUrl = &pdk.c.tone.getUrl;
    _ = tone_get_url;

    std.debug.assert(ebus.OK == c.EBUS_OK);
    std.debug.assert(ebus.ERROR == c.EBUS_ERROR);
    std.debug.assert(ebus.EVENT_ALL == c.EBUS_EVENT_ALL);
    std.debug.assert(ebus.EVENT_CODE_RESERVED == c.EBUS_EVENT_CODE_RESERVED);
    const ebus_c = ebus.c.c_api;
    std.debug.assert(ebus.subscriber_type_sync == ebus_c.EBUS_SUBSCRIBER_TYPE_SYNC);
    std.debug.assert(ebus.subscriber_type_async == ebus_c.EBUS_SUBSCRIBER_TYPE_ASYNC);
    const ebus_callback_null: ebus.ChannelCallback = null;
    const expected_ebus_callback_null: ebus_c.ebus_chn_cb_t = ebus_callback_null;
    _ = expected_ebus_callback_null;
    const ebus_init_check: @TypeOf(ebus_c.ebus_init) = ebus.init;
    const ebus_create_check: @TypeOf(ebus_c.ebus_create) = ebus.create;
    const ebus_destroy_check: @TypeOf(ebus_c.ebus_destroy) = ebus.destroy;
    const ebus_channel_create_attach_check: @TypeOf(ebus_c.ebus_chn_create_attach) = ebus.channelCreateAttach;
    const ebus_channel_bind_check: @TypeOf(ebus_c.ebus_chn_bind) = ebus.channelBind;
    const ebus_subscribe_check: @TypeOf(ebus_c.ebus_message_subscribe) = ebus.subscribe;
    const ebus_unsubscribe_check: @TypeOf(ebus_c.ebus_message_unsubscribe) = ebus.unsubscribe;
    const ebus_publish_check: @TypeOf(ebus_c.ebus_message_pub) = ebus.publish;
    const ebus_publish_async_check: @TypeOf(ebus_c.ebus_message_pub_async) = ebus.publishAsync;
    const ebus_runtime_callback_check: ebus.ChannelCallback = ebusContractCallback;
    _ = ebus_init_check;
    _ = ebus_create_check;
    _ = ebus_destroy_check;
    _ = ebus_channel_create_attach_check;
    _ = ebus_channel_bind_check;
    _ = ebus_subscribe_check;
    _ = ebus_unsubscribe_check;
    _ = ebus_publish_check;
    _ = ebus_publish_async_check;
    _ = ebus_runtime_callback_check;
}

fn runEbusRuntimeContract() c_int {
    var fails: c_int = 0;
    ebus_contract_hits = 0;
    ebus_contract_failures = 0;
    ebus_contract_channel = null;

    if (ebus.init() != ebus.OK) {
        return 1;
    }

    const bus = ebus.create(pdk.mcp.cString(ebus_contract_bus_name)) orelse return 1;
    defer _ = ebus.destroy(bus);

    const chn = ebus.channelCreateAttach(bus, pdk.mcp.cString(ebus_contract_channel_name)) orelse return 1;
    ebus_contract_channel = chn;

    if (ebus.channelBind(pdk.mcp.cString(ebus_contract_bus_name), pdk.mcp.cString(ebus_contract_channel_name)) != chn) {
        fails += 1;
    }

    const user_data: ?*anyopaque = @ptrCast(&ebus_contract_user_marker);
    if (ebus.subscribe(chn, ebus.subscriber_type_sync, ebus_contract_event_code, ebusContractCallback, user_data) != ebus.OK) {
        fails += 1;
    }

    var payload = EbusContractPayload{
        .magic = ebus_contract_magic,
        .value = ebus_contract_value,
    };
    const payload_len: u32 = @intCast(@sizeOf(EbusContractPayload));

    if (ebus.publish(chn, ebus_contract_ignored_event_code, &payload, payload_len) != ebus.OK) {
        fails += 1;
    }
    if (ebus_contract_hits != 0) {
        fails += 1;
    }

    if (ebus.publish(chn, ebus_contract_event_code, &payload, payload_len) != ebus.OK) {
        fails += 1;
    }
    if (ebus_contract_hits != 1 or ebus_contract_failures != 0) {
        fails += 1;
    }

    if (ebus.unsubscribe(chn, ebusContractCallback) != ebus.OK) {
        fails += 1;
    }
    if (ebus.publish(chn, ebus_contract_event_code, &payload, payload_len) != ebus.OK) {
        fails += 1;
    }
    if (ebus_contract_hits != 1) {
        fails += 1;
    }

    return fails + @as(c_int, @intCast(ebus_contract_failures));
}

export fn zig_voiceassistant_binding_contract_test() callconv(.C) c_int {
    var fails: c_int = 0;

    if (pdk.msg_bus.makeId(pdk.c.msg.DOMAIN_BUTTON, 0) != pdk.c.msg.MSG_BUTTON_CHANGE) {
        fails += 1;
    }
    if (pdk.c.kv.KEY_USER_VOLUME.len == 0 or pdk.c.kv.KEY_USER_BRIGHTNESS.len == 0) {
        fails += 1;
    }
    if (pdk.c.button.PRESS_CLICK != 1 or pdk.c.button.ADC_MODE_ONE_TO_MANY != 1) {
        fails += 1;
    }
    if (pdk.c.alarm.TEXT_MAX_LEN != 128 or pdk.c.alarm.MAX_COUNT != 20) {
        fails += 1;
    }
    if (pdk.mcp.completed_text.len == 0 or pdk.mcp.type_integer.len == 0) {
        fails += 1;
    }
    if (pdk.mcp.atoi(pdk.mcp.cString(" \t-12x")) != -12) {
        fails += 1;
    }
    if (pdk.mcp.atoi(pdk.mcp.cString("2147483648")) != std.math.maxInt(c_int)) {
        fails += 1;
    }
    if (pdk.c.tone.MAX_URL_LEN != 32 or pdk.c.tone.MAX_COUNT != 1024) {
        fails += 1;
    }
    if (ebus.OK != 0 or ebus.ERROR != -1) {
        fails += 1;
    }
    fails += runEbusRuntimeContract();
    if (registered_module_root.contract_value != 0x56415a47) {
        fails += 1;
    }

    return fails;
}
