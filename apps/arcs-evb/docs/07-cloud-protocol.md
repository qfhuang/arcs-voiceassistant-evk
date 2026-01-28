# 云端通信协议

## 连接架构

云端通信基于 WebSocket，核心模块：
- `modules/lschat/` - LSChat 云端通信库
- `src/server/lschat_server/` - 云端服务集成

## 认证流程

```
1. 时间同步
   └─ 从 NTP 服务器获取 UTC 时间

2. 计算签名
   └─ checksum = MD5(secret_id + device_id + timestamp)

3. 获取 Token
   └─ POST /v1/auth/tokens
      请求体: {
        "productId": "xxx",
        "deviceId": "xxx",
        "curtime": 1234567890,
        "checksum": "md5_hex"
      }

4. WebSocket 连接
   └─ ws://host/v1/interaction?param=base64(...)
      Header: Authorization: Bearer <token>
```

## 消息格式

### 会话启动
```json
{
  "action": "start",
  "rid": 1,
  "params": {
    "fullduplex": "1",
    "fullduplex_timeout": 40,
    "data_type": "voice",
    "aue": "ico",
    "features": ["nlu", "tts"]
  }
}
```

### 云端响应
```json
// 会话已启动
{"action": "started", "rid": 1}

// 语音识别结果
{"action": "result", "rid": 1, "data": {"sub": "iat", "text": "你好"}}

// TTS URL (Base64 编码)
{"action": "result", "rid": 1, "data": {"sub": "tts", "content": "aHR0cHM6..."}}

// 会话结束
{"action": "finish", "rid": 1}
```

### 消息类型 (sub 字段)
| sub | 说明 |
|-----|------|
| iat | 语音识别结果 |
| tts | TTS 音频 URL |
| vad | 语音活动检测 |
| nlp | 自然语言理解结果 |
| vpr_info | 声纹信息 |

## 音频传输

**上行音频**：
- 采样率：16kHz
- 位深：16-bit
- 声道：单声道
- 编码：ICO（640B PCM → 40B ICO）
- 帧时长：20ms

```c
// 音频发送流程
ico_encode_init();
while (recording) {
    // 从流缓冲读取 PCM
    xStreamBufferReceive(buffer, pcm, 640, timeout);
    // ICO 编码
    ico_codec_encode(pcm, ico, &len);
    // 发送
    session_voice_send_audio(ico, len);
}
```

**下行音频**：
- 云端返回 TTS URL
- 播放器下载并播放

## 事件映射

| 云端事件 | 消息 ID | 说明 |
|---------|---------|------|
| connected | VOICE_MSG_CLOUD_CONNECTED | 连接成功 |
| auth_failed | VOICE_MSG_CLOUD_CLOUD_AUTH_FAILED | 认证失败 |
| started | VOICE_MSG_CLOUD_SESSION_STARTED | 会话开始 |
| finish | VOICE_MSG_CLOUD_SESSION_FINISHED | 会话结束 |
| iat | VOICE_MSG_CLOUD_IAT_UPDATE | 识别结果 |
| tts | VOICE_MSG_CLOUD_TTS_URL | TTS URL |
