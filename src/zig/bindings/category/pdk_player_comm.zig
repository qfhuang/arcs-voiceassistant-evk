//! Zig bindings for src/category/comm/pdk_player_comm.h.
//! Contract owner: voiceassistant src/category/comm.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("pdk_player_comm.h");
});

pub const c_api = c;

pub const MAX_PLAYLIST_SIZE: u32 = c.MAX_PLAYLIST_SIZE;
pub const PlayerCommandType = c.player_cmd_type_t;
pub const PlayerCommand = c.player_cmd_t;
pub const PlaylistItem = c.playlist_item_t;

pub const CMD_PLAY_TONE: PlayerCommandType = c.PLAYER_CMD_PLAY_TONE;
pub const CMD_PLAY_TTS: PlayerCommandType = c.PLAYER_CMD_PLAY_TTS;
pub const CMD_PLAY_ARRAY: PlayerCommandType = c.PLAYER_CMD_PLAY_ARRAY;
pub const CMD_MUSIC_RESUME: PlayerCommandType = c.PLAYER_CMD_MUSIC_RESUME;
pub const CMD_MUSIC_PAUSE: PlayerCommandType = c.PLAYER_CMD_MUSIC_PAUSE;
pub const CMD_MUSIC_NEXT: PlayerCommandType = c.PLAYER_CMD_MUSIC_NEXT;
pub const CMD_MUSIC_PREV: PlayerCommandType = c.PLAYER_CMD_MUSIC_PREV;
pub const CMD_MUSIC_REPLAY: PlayerCommandType = c.PLAYER_CMD_MUSIC_REPLAY;
pub const CMD_STOP_TONE: PlayerCommandType = c.PLAYER_CMD_STOP_TONE;
pub const CMD_STOP_TTS: PlayerCommandType = c.PLAYER_CMD_STOP_TTS;
pub const CMD_STOP_MUSIC: PlayerCommandType = c.PLAYER_CMD_STOP_MUSIC;
pub const CMD_SET_VOLUME: PlayerCommandType = c.PLAYER_CMD_SET_VOLUME;

pub const sendCommand = c.pdk_player_send_cmd;
pub const platformInit = c.pdk_player_platform_init;
pub const playArray = c.pdk_player_play_array;
pub const stopAll = c.pdk_player_stop_all;
pub const playNext = c.pdk_player_play_next;
pub const playPrev = c.pdk_player_play_prev;
pub const replayCurrent = c.pdk_player_replay_current;
pub const setSystemVolume = c.pdk_player_set_system_volume;
pub const getSystemVolume = c.pdk_player_get_system_volume;
pub const currentPlayItemGet = c.pdk_player_current_play_item_get;

pub inline fn setToneId(cmd: *PlayerCommand, tone_id: c_int) void {
    cmd.unnamed_0.tone_id = tone_id;
}

pub inline fn ttsUrlBuffer(cmd: *PlayerCommand) []u8 {
    return cmd.unnamed_0.tts_url[0..];
}

pub inline fn setPlaylistRaw(cmd: *PlayerCommand, items: ?*anyopaque, count: c_int) void {
    cmd.unnamed_0.playlist.items = @ptrCast(@alignCast(items));
    cmd.unnamed_0.playlist.count = count;
}
