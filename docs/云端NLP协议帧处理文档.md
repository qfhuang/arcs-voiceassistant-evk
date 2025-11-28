# 云端NLP协议帧处理文档

## 📑 目录

### [一、主要消息类型（action字段）](#一主要消息类型action字段)
- [1. action: "result" - 结果消息](#1-action-result---结果消息)
  - [1.1 表情更新 (nlp_origin: "emoji")](#11-表情更新-nlp_origin-emoji)
  - [1.2 图片生成技能 (nlp_origin: "image_generation")](#12-图片生成技能-nlp_origin-image_generation)
  - [1.3 主题配置 (theme)](#13-主题配置-theme)
  - [1.4 小程序配置 (mp_guide)](#14-小程序配置-mp_guide)
  - [1.5 VAD检测 (sub: "vad")](#15-vad检测-sub-vad)
  - [1.6 TTS播放 (sub: "tts", is_last: true)](#16-tts播放-sub-tts-is_last-true)
  - [1.7 NLP解析 (sub: "nlp")](#17-nlp解析-sub-nlp)
  - [1.8 IAT识别 (sub: "iat")](#18-iat识别-sub-iat)
- [2. action: "finish" - 会话结束](#2-action-finish---会话结束)
- [3. action: "error" - 错误消息](#3-action-error---错误消息)
- [4. action: "vad" - VAD检测](#4-action-vad---vad检测)
- [5. action: "connected" - 连接成功](#5-action-connected---连接成功)
- [6. action: "started" - 会话开始](#6-action-started---会话开始)

### [二、意图处理 (Intent Processing)](#二意图处理-intent-processing)
- [2.1 特定服务类型 (service字段)](#21-特定服务类型-service字段)
  - [天气服务 (service: "weather")](#天气服务-service-weather)
  - [闹钟服务 (service: "scheduleX")](#闹钟服务-service-schedulex)
  - [AIUI控制 (service: "AIUI.control")](#aiui控制-service-aiuicontrol)
    - [退出全双工 (exitFullDuplex)](#1-退出全双工-exitfullduplex)
    - [退出播放 (EXIT)](#2-退出播放-exit)
- [2.2 通用意图 (semantic.intent)](#22-通用意图-semanticintent)
  - [音乐控制类](#音乐控制类)
  - [音量控制类](#音量控制类)
- [2.3 音乐播放 (service: "musicX")](#23-音乐播放-service-musicx)

### [三、MCP集成处理](#三mcp集成处理)
- [3.1 MCP消息处理优先级](#31-mcp消息处理优先级)
- [3.2 已注册的MCP工具列表](#32-已注册的mcp工具列表)

---

## 概述
本文档详细描述了 `proc_mgr.c` 中处理云端下发的NLP协议帧的所有类型和处理逻辑。

---

## 一、主要消息类型（action字段）

### 1. `action: "result"` - 结果消息
这是最主要的消息类型，包含多种子类型的处理。

#### 1.1 表情更新 (nlp_origin: "emoji")
**触发条件**：`data.nlp_origin == "emoji"`

**处理逻辑**：
```c
// 提取表情ID并触发UI更新
cJSON *emo_id = cJSON_GetObjectItem(_data, "emo_id");
assist_controller_trigger_event(CONTROLLER_EVENT_STATE_ROLE_EMOJI_UPDATE, emo_id->valuestring, ...);
```

**消息格式**：
```json
{
  "action": "result",
  "data": {
    "nlp_origin": "emoji",
    "data": {
      "emo_id": "happy"
    }
  }
}
```

---

#### 1.2 图片生成技能 (nlp_origin: "image_generation")
**触发条件**：`data.nlp_origin == "image_generation"`

**处理逻辑**：
- **正常情况**：下载二维码图片到PSRAM，不自动显示
- **额度用完**：下载充值二维码，显示info页面，播放错误提示音

**消息格式**：
```json
// 成功情况
{
  "action": "result",
  "data": {
    "nlp_origin": "image_generation",
    "data": {
      "result": [{
        "url": "https://cdn.iflyos.cn/public/xiaoling/qr/..."
      }]
    }
  }
}

// 额度用完情况
{
  "action": "result",
  "data": {
    "nlp_origin": "image_generation",
    "data": {
      "result": [{
        "url": "https://...",
        "error": {
          "code": "OutOfLimit",
          "message": "今日交互额度已用完"
        }
      }]
    }
  }
}
```

**处理流程**：
1. 检查是否有error字段
2. 如果error.code == "OutOfLimit"：
   - 设置状态为 `QR_STATUS_OUT_OF_LIMIT`
   - 设置错误信息
   - 下载充值二维码
   - 显示info页面（播放TONE_ID_60）
3. 如果没有错误：
   - 设置状态为 `QR_STATUS_NORMAL`
   - 下载配置二维码到PSRAM
   - 不自动显示页面

---

#### 1.3 主题配置 (theme)
**触发条件**：存在 `data.theme` 字段

**处理逻辑**：
```c
// 提取待机文本配置
cJSON *banner = cJSON_GetObjectItem(frontend, "banner");
char *banner_str = cJSON_Print(banner);
assistant_view_update_standby_texts(banner_str);
```

**消息格式**：
```json
{
  "action": "result",
  "data": {
    "theme": {
      "frontend": {
        "banner": {
          "resources": [...]
        }
      }
    }
  }
}
```

---

#### 1.4 小程序配置 (mp_guide)
**触发条件**：存在 `data.mp_guide` 字段

**处理逻辑**：
```c
// 提取二维码URL并下载
cJSON *image_url = cJSON_GetObjectItem(role_config, "image_url");
qrcode_manager_download_image(image_url->valuestring);
```

**消息格式**：
```json
{
  "action": "result",
  "data": {
    "mp_guide": {
      "role_config": {
        "image_url": "https://..."
      }
    }
  }
}
```

---

#### 1.5 VAD检测 (sub: "vad")
**触发条件**：`data.sub == "vad"`

**处理逻辑**：
- 在单次交互模式下停止录音
- 触发VAD结束事件

---

#### 1.6 TTS播放 (sub: "tts", is_last: true)
**触发条件**：`data.sub == "tts" && data.is_last == true`

**处理逻辑**：
1. 保存当前TTS的cid
2. Base64解码TTS URL
3. 播放TTS音频
4. 如果是连续对话模式，停止TTS超时定时器

**消息格式**：
```json
{
  "action": "result",
  "cid": "xxx",
  "data": {
    "sub": "tts",
    "is_last": true,
    "content": "base64_encoded_url"
  }
}
```

---

#### 1.7 NLP解析 (sub: "nlp")
**触发条件**：`data.sub == "nlp"`

**处理逻辑**：
1. 尝试解析音乐播放指令 (`_parser_audios`)
2. 如果不是音乐，解析其他意图 (`_parser_intent`)

**支持的意图类型**：见下方"意图处理"章节

---

#### 1.8 IAT识别 (sub: "iat")
**触发条件**：`data.sub == "iat"`

**处理逻辑**：
```c
// 更新识别文本
assist_controller_trigger_event(CONTROLLER_EVENT_STATE_CLOUD_UPDATE_IAT_TEXT, text->valuestring, ...);

// 如果有result_id，停止TTS播放
if (result_id) {
    s_tts_player->stop(s_tts_player);
}
```

**消息格式**：
```json
{
  "action": "result",
  "data": {
    "sub": "iat",
    "text": "识别的文本",
    "result_id": 1
  }
}
```

---

### 2. `action: "finish"` - 会话结束
**处理逻辑**：
1. 从rid列表获取帧类型
2. 如果是音频帧：
   - 触发 `CONTROLLER_EVENT_STATE_AUDIO_PRE_IDLE` 事件
   - 设置finish帧标志
   - 触发TTS完成事件

**消息格式**：
```json
{
  "action": "finish",
  "rid": "12345",
  "cid": "xxx"
}
```

---

### 3. `action: "error"` - 错误消息
**处理逻辑**：
1. 停止交互（停止录音、识别）
2. 触发IDLE事件
3. 处理特定错误码：
   - `10114`: Token无效，触发token更新，播放认证失败提示音
4. 断开云端连接
5. 播放网络错误提示音

**消息格式**：
```json
{
  "action": "error",
  "code": "10114",
  "message": "Token invalid"
}
```

---

### 4. `action: "vad"` - VAD检测
**处理逻辑**：
- 停止录音
- 触发VAD结束事件

---

### 5. `action: "connected"` - 连接成功
**处理逻辑**：
- 调用 `app_cloud_connect()` 标记连接状态

---

### 6. `action: "started"` - 会话开始
**处理逻辑**：
- 释放started信号量
- 更新fid（用于连续对话模式）

---

## 二、意图处理 (Intent Processing)

### 2.1 特定服务类型 (service字段)

#### 天气服务 (service: "weather")
**处理函数**：`weather_aiui_intent_process()`

**处理逻辑**：
```c
// 提取天气数据并触发UI更新
assist_controller_trigger_event(CONTROLLER_EVENT_STATE_WEATHER_UPDATE, json_str, ...);
```

---

#### 闹钟服务 (service: "scheduleX")
**处理函数**：`alarm_aiui_intent_process()`

**支持的意图类型**：

| 意图 | 功能 | 说明 |
|------|------|------|
| `CREATE` | 创建闹钟 | 添加新闹钟 |
| `CANCEL` | 取消闹钟 | 删除指定闹钟 |

**消息格式**：
```json
{
  "service": "scheduleX",
  "semantic": [
    {
      "intent": "CREATE",  // 或 "CANCEL"
      "slots": [
        {
          "name": "datetime",
          "value": "2023-12-28T07:00:00"
        },
        {
          "name": "content",
          "value": "起床"
        }
      ]
    }
  ]
}
```

---

#### AIUI控制 (service: "AIUI.control")

##### 1. 退出本次会话 (exitFullDuplex)
**触发条件**：用户说"退下"、"退出"等命令，结束当前对话会话

**消息格式**：
```json
{
  "code": "0",
  "data": {
    "sub": "nlp",
    "nlp_origin": "aiui",
    "auth_id": "53e24abcb25255d0798fea91922997cc",
    "result_id": 1,
    "type": "CUSTOM",
    "intent": {
      "semantic": [
        {
          "template": "{exitFullDuplex}",
          "score": 1,
          "slots": [],
          "hazard": false,
          "entrypoint": "ent",
          "intent": "exitFullDuplex"
        }
      ],
      "shouldEndSession": true,
      "data": {},
      "test": "",
      "version": "1.0",
      "rc": 0,
      "intentType": "custom",
      "answer": {
        "text": "那我先退下啦。",
        "type": ""
      },
      "service": "AIUI.control",
      "vendor": "AIUI",
      "semanticType": 0,
      "sessionIsEnd": true,
      "state": {
        "fg::weather::default::default": {
          "state": "default"
        }
      },
      "text": "退出全双工",
      "category": "AIUI.control"
    }
  },
  "action": "result",
  "desc": "success",
  "sid": "52f795645c73455b927f11b2c2891efa",
  "fid": "c468961092ea",
  "cid": "904b493d191f",
  "rid": "4177526784"
}
```

**关键字段说明**：
- `intent.semantic[0].intent`: `"exitFullDuplex"` - 退出本次会话意图
- `intent.shouldEndSession`: `true` - 应该结束会话
- `intent.sessionIsEnd`: `true` - 会话结束标志
- `intent.answer.text`: `"那我先退下啦。"` - 云端返回的回复文本
- `intent.service`: `"AIUI.control"` - AIUI控制服务
- `intent.category`: `"AIUI.control"` - 控制类别
- `intent.text`: `"退出全双工"` - 意图文本描述

**处理逻辑**：
```c
// src/cloud/proc/proc_mgr.c
if (strcmp(intent, "exitFullDuplex") == 0) {
    LISA_LOGI(TAG, "exit full duplex - stop music");
    audio_player_stop_by_user();  // 停止音乐播放
}
```

**完整交互流程**：
1. **用户唤醒**：说"小聆小聆"，开始对话会话
2. **用户说话**：说"退下"
3. **IAT识别**：云端返回多帧IAT结果（"退" → "退下" → "退下。"）
4. **VAD检测**：云端检测到语音结束
5. **NLP解析**：云端返回 `exitFullDuplex` 意图（退出本次会话）
6. **TTS播放**：播放云端返回的TTS："那我先退下啦。"
7. **表情更新**：显示"blin"表情（眨眼）
8. **停止播放**：如果有音乐在播放，停止播放
9. **会话结束**：`shouldEndSession=true`，结束本次会话，返回待机状态

**日志示例**：
```
I/cloud           ws message: {"action":"result","data":{"sub":"nlp","intent":{"intent":"exitFullDuplex","service":"AIUI.control"}}}
I/proc_mgr        exit full duplex - stop music
I/controller      ctrl_event_audio_pre_idle_handler
I/assistant_view  update_event: 1
```

---

##### 2. 退出播放 (EXIT)
**触发条件**：用户说"退出"、"停止"等命令

**处理逻辑**：
```c
if (strcmp(intent, "EXIT") == 0) {
    audio_player_stop_by_user();  // 停止音乐播放
}
```

**说明**：
- 与 `exitFullDuplex` 类似，但不一定结束会话
- 主要用于停止当前播放的音频内容

---

### 2.2 通用意图 (semantic.intent)

#### 音乐控制类

| 意图 | 功能 | 返回值 |
|------|------|--------|
| `PAUSE` | 暂停播放 | 1 |
| `REPLAY` | 重新播放 | 1 |
| `RESUME_PLAY` | 继续播放 | 1 |
| `CHOOSE_NEXT` | 下一首 | 1 |
| `CHOOSE_PREVIOUS` | 上一首 | 1 |
| `INSTRUCTION` (value: "close") | 关闭播放 | 1 |

---

#### 音量控制类

| 意图 | 功能 | 返回值 |
|------|------|--------|
| `VOLUME_MINUS` | 音量减10 | 0 |
| `VOLUME_PLUS` | 音量加10 | 0 |
| `MUTE` | 静音 | 0 |
| `UNMUTE` | 取消静音 | 0 |
| `VOLUME_MAX` | 音量最大(100) | 0 |
| `VOLUME_MIN` | 音量最小(0) | 0 |
| `VOLUME_MID` | 音量中等(50) | 0 |
| `VOLUME_QUERY` | 查询音量 | 0 |
| `VOLUME_SET` | 设置音量值 | 0 |

**音量查询处理**：
```c
char *buffer = sprintf(buffer, "当前音量为百分之%d", listen_get_volume());
app_cloud_tts(buffer);
```

**音量设置处理**：
```c
// 从slots中提取音量值
int vol = atoi(vol_value->valuestring);
listen_set_volume(vol);
```

---

### 2.3 音乐播放 (service: "musicX")

**处理函数**：`_parser_audios()`

**处理逻辑**：
1. 解析音乐列表
2. 提取每首歌的信息：
   - `uni_url`: 播放URL
   - `allRate`: 评分
   - `itemid`: 歌曲ID
   - `name`: 歌曲名称（过滤特殊字符）
3. 触发音频播放开始事件
4. 保存到全局音频列表

**消息格式**：
```json
{
  "service": "musicX",
  "data": {
    "result": [
      {
        "uni_url": "http://...",
        "allRate": "4.5",
        "itemid": "123",
        "name": "歌曲名称"
      }
    ]
  }
}
```

---

## 三、MCP集成处理

### 3.1 MCP消息处理优先级

**处理位置**：在所有其他NLP处理之前（`_proc_msg_continue` 函数开始）

**处理函数**：`mcp_integration_process_message()`

**处理逻辑**：
```c
cJSON *mcp_response = mcp_integration_process_message(root);
if (mcp_response) {
    // 有MCP响应，发送并结束处理
    char *response_str = cJSON_Print(mcp_response);
    if (response_str) {
        app_cloud_txt(response_str);  // 发送响应到云端
        cJSON_free(response_str);
    }
    cJSON_Delete(mcp_response);
    cJSON_Delete(root);
    lisa_mem_free(arg);
    return 0;  // MCP消息已处理完毕，不继续处理其他逻辑
}
```

**关键特点**：
- ✅ **最高优先级** - 在所有NLP处理之前检查
- ✅ **独占处理** - MCP消息处理完成后直接返回，不继续其他处理
- ✅ **自动识别** - 自动识别初始化请求、工具列表请求和工具调用

---

### 3.2 已注册的MCP工具列表

| 工具名称 | 功能描述 | 文件位置 |
|---------|---------|---------|
| `led_switch` | 控制LED开关状态 | `tools/led_control.c` |
| `led_blink` | 控制LED闪烁模式 | `tools/led_control.c` |
| `ls_take_photo` | 拍照并识别图像内容 | `tools/photo_recognition.c` |
| `get_last_recognition` | 获取上次识图结果 | `tools/photo_recognition.c` |
| `display_set_brightness` | 设置显示器亮度 | `tools/brightness_control.c` |
| `display_get_brightness` | 获取显示器亮度 | `tools/brightness_control.c` |
| `device_version_info` | 获取设备版本信息 | `tools/version_info.c` |
| `model_persona_update` | 更新助手人设配置 | `tools/model_config_control.c` |
| `emotion_set` | 设置设备表情 | `tools/emotion_control.c` |
| `audio_speaker_set_volume` | 设置音量 | `tools/volume_control.c` |
| `audio_speaker_get_volume` | 获取音量 | `tools/volume_control.c` |

---

**文档版本**：1.1  
**最后更新**：2025-11-24  
**维护者**：ARCS SDK Team
