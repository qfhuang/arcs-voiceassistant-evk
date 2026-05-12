#include "wakeup_pdk_adapter.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "pdk_msg.h"
#include "wakeup_service.h"

#define TAG "wakeup_pdk"
#include "lisa_log.h"

static bool s_registered = false;
static int s_prev_mode = -1;

__attribute__((weak)) bool is_wakeup_keyword(char *keyword)
{
    (void)keyword;
    return false;
}

static bool wakeup_pdk_adapter_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool wakeup_pdk_adapter_is_special(char c)
{
    return c == '\r';
}

static void wakeup_pdk_adapter_normalize_keyword(char *input)
{
    char *dest = input;
    char *src = input;

    if (input == NULL) {
        return;
    }

    while (*src != '\0') {
        if (wakeup_pdk_adapter_is_digit(*src) || wakeup_pdk_adapter_is_special(*src)) {
            src++;
            continue;
        }
        *dest++ = *src++;
    }
    *dest = '\0';
}

static bool is_offline_intent_label(const char *intent)
{
    return strcmp(intent, "xian liao yi tu") == 0 ||
           strcmp(intent, "zheng mian ping jia yi tu") == 0 ||
           strcmp(intent, "ren wu xing yi tu") == 0 ||
           strcmp(intent, "wen da xing yi tu") == 0 ||
           strcmp(intent, "qing gan fan kui yi tu") == 0;
}

static const char *const s_offline_intent_keyword_aliases[] = {
    "pei wo liao liao",
    "xiang shuo shuo hua",
    "sui bian liao liao",
    "pei wo liao tian",
    "zhao ni shuo hua",
    "you dian xiang liao",
    "xian zai liao hui",
    "pei wo shuo shuo hua",
    "liao hui er tian",
    "pei wo shuo ji ju",
    "zao shang hao",
    "zao an wen hou",
    "zhong wu hao",
    "wan shang hao",
    "wo hao wu liao",
    "ni hao wu liao",
    "pei wo wan ba",
    "hao wu liao ya",
    "wo you dian wu liao",
    "tai wu liao le",
    "wan dian sha ba",
    "zhao dian hao wan de",
    "ting wu liao de",
    "pei wo jie jie men",
    "lai pei wo wan",
    "ni hen ke ai",
    "ni zhen hao wan",
    "ni hao you qu",
    "zhen you yi si",
    "zhe ge hao wan",
    "ni hen tie xin",
    "ni hen dong wo",
    "ni zhen li hai",
    "ni hen bu cuo",
    "ni zhen bang ya",
    "ni tai bang le",
    "ni zhen li hai ya",
    "ni bang bang de",
    "ni hen you xiu",
    "biao xian bu cuo",
    "ni zhen niu",
    "gei ni dian zan",
    "te bie kai xin",
    "tai kai xin le",
    "gao xing huai le",
    "wo hao kai xin",
    "wo zhen kai xin",
    "zhen gao xing a",
    "xin qing zhen hao",
    "biao yan yi xia",
    "lai ge jie mu",
    "zai lai yi duan",
    "zhan shi ben ling",
    "re nao yi xia",
    "tiao ge wu ba",
    "zhuan ge quan ba",
    "zuo you yao yao",
    "kai xin dong zuo",
    "jiang ge gu shi",
    "bo er tong gu shi",
    "jiang ge xiao hua",
    "shuo ge xiao hua",
    "jiang dian hao wan de",
    "lai dian you qu de",
    "wan wen da ba",
    "bi sai da ti",
    "tiao zhan you xi",
    "an pai you xi",
    "lai ge hu dong",
    "huan ge wan fa",
    "cai mi yu ba",
    "chang shou ge ba",
    "fang dian yin yue",
    "bo qing song yin yue",
    "zhen hao ting ya",
    "chang yi duan ba",
    "xue wo shuo hua",
    "ni jiao shen me",
    "ni jiao shen me ming zi",
    "ni ming zi jiao sha",
    "ni jiao sha ya",
    "ni jiao sha ming",
    "ni de ming zi",
    "ni shi shui ya",
    "ni shi shui a",
    "jie shao yi xia",
    "xiao ling xiao ling",
    "ni hui shen me",
    "ni hui gan sha",
    "ni neng zuo sha",
    "ni neng gan ma",
    "ni dou hui sha",
    "ni you shen me ben ling",
    "ni you sha ben shi",
    "ni neng pei wo wan ma",
    "ni hui biao yan ma",
    "ni hui chang ge ma",
    "ni hui jiang gu shi ma",
    "jin tian tian qi zen yang",
    "jin tian tian qi zen me yang",
    "jin tian tian qi hao me",
    "jin tian tian qi hao ma",
    "jin tian re bu re",
    "jin tian leng bu leng",
    "jin tian hui xia yu ma",
    "jin tian you yu ma",
    "jin tian shi he chu men ma",
    "wai mian tian qi za yang",
    "tian qi zen me yang",
    "jin tian zhou ji",
    "xian zai ji dian",
    "wai mian ji du",
    "jin tian ji hao",
    "ji dian le ya",
    "xian zai sha shi hou",
    "zhe ci sha yi si",
    "zhe hua za li jie",
    "gui ze za li jie",
    "jiang jian dan dian",
    "huan ge shuo fa",
    "ju ge li zi",
    "xiang xi dian shuo",
    "wo gai za ban",
    "ni hao ben",
    "ni zhen ben",
    "ni shi ben dan",
    "ni zhen chun",
    "ni hao chun",
    "ni tai ben le",
    "zen me zhe me ben",
    "ben ben de ni",
    "wo you dian nan guo",
    "bu tai kai xin",
    "wo hen wei qu",
    "wo xiang ku le",
    "xin qing di luo",
    "wo bu kai xin",
    "wo xian zai bu kai xin",
    "te bie shi luo",
    "an wei wo ba",
    "gu li wo xia",
    "wo hao lei a",
    "ya li hao da",
    "you dian fan zao",
    "wo hen jiao lv",
};

static bool should_publish_keyword_for_offline_intent(const char *keyword)
{
    if (keyword == NULL || keyword[0] == '\0') {
        return false;
    }

    for (size_t i = 0; i < sizeof(s_offline_intent_keyword_aliases) / sizeof(s_offline_intent_keyword_aliases[0]); i++) {
        if (strcmp(s_offline_intent_keyword_aliases[i], keyword) == 0) {
            return true;
        }
    }

    return false;
}

static void wakeup_pdk_adapter_result_cb(const wakeup_service_result_t *result, void *user_data)
{
    char keyword[WAKEUP_SERVICE_RESULT_WORD_MAX_LEN] = {0};
    char intent[WAKEUP_SERVICE_RESULT_WORD_MAX_LEN] = {0};

    (void)user_data;

    if (result == NULL) {
        return;
    }

    switch (result->type) {
    case WAKEUP_SERVICE_EVENT_RESULT:
        // LOGI("wakeup result: %s", result->raw_text);
        if (result->keyword[0] != '\0') {
            strncpy(keyword, result->keyword, sizeof(keyword) - 1U);
            wakeup_pdk_adapter_normalize_keyword(keyword);
        }
        if (result->intent[0] != '\0') {
            strncpy(intent, result->intent, sizeof(intent) - 1U);
            wakeup_pdk_adapter_normalize_keyword(intent);
        }
        if (keyword[0] == '\0' && intent[0] != '\0') {
            strncpy(keyword, intent, sizeof(keyword) - 1U);
        }

        if (keyword[0] == '\0') {
            return;
        }

        if (is_wakeup_keyword(keyword)) {
            pdk_msg_pub(PDK_MSG_WAKEUP_KEYWORD, keyword, strlen(keyword) + 1U);
        } else if (is_offline_intent_label(intent) && !should_publish_keyword_for_offline_intent(keyword)) {
            pdk_msg_pub(PDK_MSG_WAKEUP_COMMAND, intent, strlen(intent) + 1U);
        } else {
            pdk_msg_pub(PDK_MSG_WAKEUP_COMMAND, keyword, strlen(keyword) + 1U);
        }
        return;

    case WAKEUP_SERVICE_EVENT_TIMEOUT:
        pdk_msg_pub(PDK_MSG_WAKEUP_TIMEOUT, keyword, strlen(keyword) + 1U);
        LOGI("wakeup timeout");
        return;

    case WAKEUP_SERVICE_EVENT_ANGLE:
        for (uint32_t i = 0; i < result->angle_count; i++) {
            LOGD("wakeup angle[%u]: %d", i, result->angles[i]);
        }
        return;

    case WAKEUP_SERVICE_EVENT_SWITCH_MODE:
        if (result->algo_mode == s_prev_mode) {
            return;
        }

        if (result->algo_mode == 0) {
            pdk_msg_pub(PDK_MSG_WAKEUP_RECOGNIZED_FINISH, NULL, 0);
        } else {
            pdk_msg_pub(PDK_MSG_WAKEUP_RECOGNIZED_START, NULL, 0);
        }
        LOGI("wakeup switch mode to: %d", result->algo_mode);
        s_prev_mode = result->algo_mode;
        return;

    case WAKEUP_SERVICE_EVENT_STREAM_UPDATE:
    default:
        return;
    }
}

static struct wakeup_service_result_node s_result_node = {
    .cb = wakeup_pdk_adapter_result_cb,
    .user_data = NULL,
};

int wakeup_pdk_adapter_init(void)
{
    int ret;

    if (s_registered) {
        return 0;
    }

    s_prev_mode = -1;
    ret = wakeup_service_result_cb_register(&s_result_node);
    if (ret == 0) {
        s_registered = true;
    }
    return ret;
}

int wakeup_pdk_adapter_deinit(void)
{
    int ret;

    if (!s_registered) {
        return 0;
    }

    ret = wakeup_service_result_cb_unregister(&s_result_node);
    if (ret == 0) {
        s_registered = false;
        s_prev_mode = -1;
    }
    return ret;
}
