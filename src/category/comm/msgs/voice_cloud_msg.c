#include "stdint.h"
#include "stddef.h"
#include "string.h"

#include "lisa_log.h"
#include "voice_msg.h"
#include "app_datas.h"
#include "sys_init.h"

#if CONFIG_TONE_RUNTIME_UPDATE
#include "tone_update.h"
#endif

#define TAG "voice.app.cloud"

static void voice_cloud_connected(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("voice_cloud_connected");

    struct app_datas *app_datas = get_app_datas();
    assert(app_datas != NULL);

    app_datas->voice_cloud_connected = 1;

    lsc_music_active();
}

static void voice_cloud_disconnected(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("voice_cloud_disconnected");

    struct app_datas *app_datas = get_app_datas();
    assert(app_datas != NULL);

    app_datas->voice_cloud_connected = 0;
}

static void voice_cloud_tts_txt(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    if (msg_id == VOICE_MSG_CLOUD_TTS_TEXT_START) {
        LOGI("voice_cloud_tts_txt, start");
    } else if (msg_id == VOICE_MSG_CLOUD_TTS_TEXT_UPDATE) {
        LOGI("voice_cloud_tts_txt, update: %s", (char *)data);
    } else if (msg_id == VOICE_MSG_CLOUD_TTS_TEXT_END) {
        LOGI("voice_cloud_tts_txt, end");
    }
}

static void voice_cloud_iat_txt(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    if (msg_id == VOICE_MSG_CLOUD_IAT_START) {
        LOGI("voice_cloud_iat_txt, start");
    } else if (msg_id == VOICE_MSG_CLOUD_IAT_UPDATE) {
        LOGI("voice_cloud_iat_txt, update: %s", (char *)data);
    } else if (msg_id == VOICE_MSG_CLOUD_IAT_END) {
        LOGI("voice_cloud_iat_txt, end");
    }
}

static void voice_cloud_session_finished(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("voice_cloud_session_finished");

    // player_mgr_focus_release(AIP);
}

static void voice_cloud_mcp_chat_exit(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("voice_cloud_mcp_chat_exit");

    voice_cloud_chat_stop();
    voice_msg_pub(VOICE_MSG_CLOUD_SESSION_FINISHED, NULL, 0);
}

#if CONFIG_TONE_RUNTIME_UPDATE
static void voice_cloud_speaker_profile(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    const voice_msg_cloud_speaker_profile_t *profile = (const voice_msg_cloud_speaker_profile_t *)data;
    tone_cloud_desc_t cloud_desc;
    bool need_update = false;

    if (data == NULL || len < sizeof(*profile)) {
        return;
    }

    if (profile->speaker_id[0] == '\0') {
        LOGW("voice_cloud_speaker_profile missing speaker_id");
        return;
    }

    memset(&cloud_desc, 0, sizeof(cloud_desc));
    strncpy(cloud_desc.speaker_id, profile->speaker_id, sizeof(cloud_desc.speaker_id) - 1U);
    strncpy(cloud_desc.speaker_name, profile->speaker_name, sizeof(cloud_desc.speaker_name) - 1U);

    if (tone_update_should_start_by_cloud(&cloud_desc, &need_update) == 0) {
        LOGI("tone speaker sync, speaker_id=%s, need_update=%d", cloud_desc.speaker_id, need_update);
        if (need_update && tone_update_start_async(&cloud_desc) != 0) {
            LOGW("start tone update failed");
        }
    } else {
        LOGW("tone speaker sync decision failed");
    }
}
#endif

int voice_cloud_evt_init(void)
{
    voice_msg_sub(VOICE_MSG_CLOUD_CONNECTED, voice_cloud_connected, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_DISCONNECTED, voice_cloud_disconnected, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_SESSION_FINISHED, voice_cloud_session_finished, NULL);

    voice_msg_sub(VOICE_MSG_CLOUD_TTS_TEXT_START, voice_cloud_tts_txt, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_TTS_TEXT_UPDATE, voice_cloud_tts_txt, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_TTS_TEXT_END, voice_cloud_tts_txt, NULL);

    voice_msg_sub(VOICE_MSG_CLOUD_IAT_START, voice_cloud_iat_txt, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_IAT_UPDATE, voice_cloud_iat_txt, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_IAT_END, voice_cloud_iat_txt, NULL);

    voice_msg_sub(VOICE_MSG_CLOUD_MCP_CHAT_EXIT, voice_cloud_mcp_chat_exit, NULL);
#if CONFIG_TONE_RUNTIME_UPDATE
    voice_msg_sub(VOICE_MSG_CLOUD_SPEAKER_PROFILE, voice_cloud_speaker_profile, NULL);
#endif

    return 0;
}

SYS_INIT(voice_cloud_evt_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
