//! Zig bindings for src/server/lschat_server/pdk_cloud.h.
//! Contract owner: voiceassistant src/server/lschat_server.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("stddef.h");
    @cInclude("pdk_cloud.h");
});

pub const c_api = c;

pub const Size = usize;
pub const ChatConfig = c.struct_pdk_cloud_chat_config;
pub const ConnectConfig = c.struct_voice_cloud_connect_config;

pub const connect = c.pdk_cloud_connect;
pub const chatStart = c.pdk_cloud_chat_start;
pub const chatStop = c.pdk_cloud_chat_stop;
pub const chatSendAudio = c.pdk_cloud_chat_send_audio;
pub const imageRecognition = c.pdk_cloud_image_recognition;
pub const audioRecognitionStart = c.pdk_cloud_audio_recognition_start;
pub const audioRecognitionStop = c.pdk_cloud_audio_recognition_stop;
pub const tokenGet = c.pdk_token_get;
pub const uploadJpegImage = c.pdk_cloud_upload_jpeg_img;
pub const jpegImageUrlFree = c.pdk_cloud_jpeg_img_url_free;
pub const ttsSynthRaw = c.pdk_cloud_tts_synth;
pub const isConnected = c.pdk_cloud_is_connected;
pub const sendTextFrame = c.pdk_cloud_send_text_frame;

pub fn ttsSynth(text: [:0]const u8) c_int {
    return ttsSynthRaw(text.ptr);
}
