#include "model_offline_intent_words.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const char *word;
    model_voice_offline_intent_t intent;
    int tone_id;
    uint8_t tone_count;
} offline_intent_word_t;

static uint32_t s_tone_select_seq;

static bool is_ascii_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static char to_ascii_lower(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return (char)(c - 'A' + 'a');
    }

    return c;
}

static void normalize_command(const char *command, char *normalized, size_t normalized_size)
{
    size_t out = 0;
    bool pending_space = false;

    if (normalized == NULL || normalized_size == 0) {
        return;
    }

    normalized[0] = '\0';
    if (command == NULL) {
        return;
    }

    while (is_ascii_space(*command)) {
        command++;
    }

    while (*command != '\0' && out + 1 < normalized_size) {
        char c = *command++;
        if (is_ascii_space(c)) {
            pending_space = out > 0;
            continue;
        }

        if (pending_space && out + 1 < normalized_size) {
            normalized[out++] = ' ';
            pending_space = false;
        }

        normalized[out++] = to_ascii_lower(c);
    }

    normalized[out] = '\0';
}

static uint32_t command_hash(const char *command)
{
    uint32_t hash = 2166136261U;

    while (*command != '\0') {
        hash ^= (uint8_t)*command++;
        hash *= 16777619U;
    }

    return hash;
}

static int select_tone_id(int tone_id, uint8_t tone_count, const char *command)
{
    if (tone_count <= 1U) {
        return tone_id;
    }

    uint32_t seq = s_tone_select_seq++;
    uint32_t seq_mix = (seq * (seq + 1U)) / 2U;
    uint32_t seed = command_hash(command) + seq_mix;
    return tone_id + (int)(seed % tone_count);
}

static const offline_intent_word_t s_offline_intent_words[] = {
    {"陪我聊聊", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"想说说话", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"随便聊聊", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"陪我聊天", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"找你说话", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"有点想聊", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"现在聊会", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"陪我说说话", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"聊会儿天", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"陪我说几句", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"早上好", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"早安问候", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"中午好", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"下午好", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"早上好呀", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"中午好呀", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"下午好呀", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"晚上好", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"晚上好呀", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"我好无聊", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"你好无聊", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"陪我玩吧", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"好无聊呀", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"我有点无聊", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"太无聊了", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"玩点啥吧", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"找点好玩的", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"挺无聊的", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"陪我解解闷", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"来陪我玩", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"你很可爱", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"你真好玩", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"你好有趣", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"真有意思", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"这个好玩", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"你很贴心", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"你很懂我", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"你真厉害", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你很不错", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你真棒呀", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你太棒了", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你真厉害呀", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你棒棒的", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你很优秀", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"表现不错", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"你真牛", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"给你点赞", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"特别开心", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"太开心了", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"高兴坏了", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"我好开心", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"我真开心", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"真高兴啊", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"心情真好", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"表演一下", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"来个节目", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"再来一段", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"展示本领", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"热闹一下", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"跳个舞吧", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"转个圈吧", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"左右摇摇", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"开心动作", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"讲个故事", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"播儿童故事", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"讲个笑话", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"说个笑话", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"讲点好玩的", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"来点有趣的", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"玩问答吧", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"比赛答题", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"挑战游戏", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"安排游戏", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"来个互动", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"换个玩法", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"猜谜语吧", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"唱首歌吧", MODEL_VOICE_OFFLINE_INTENT_TASK, 15},
    {"放点音乐", MODEL_VOICE_OFFLINE_INTENT_TASK, 15},
    {"播轻松音乐", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"真好听呀", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"唱一段吧", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"学我说话", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"你叫什么", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你叫什么名字", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你名字叫啥", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你叫啥呀", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你叫啥名", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你的名字", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你是谁呀", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你是谁啊", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"介绍一下", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"你会什么", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你会干啥", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你能做啥", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你能干嘛", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你都会啥", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你有什么本领", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你有啥本事", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你能陪我玩吗", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你会表演吗", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你会唱歌吗", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"你会讲故事吗", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"今天天气怎样", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天天气怎么样", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天天气好么", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天天气好吗", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天热不热", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天冷不冷", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天会下雨吗", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天有雨吗", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天适合出门吗", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"外面天气咋样", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"天气怎么样", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"今天周几", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"现在几点", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"外面几度", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"今天几号", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"几点了呀", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"现在啥时候", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"这词啥意思", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"这话咋理解", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"规则咋理解", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"讲简单点", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"换个说法", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"举个例子", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"详细点说", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"我该咋办", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"你好笨", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"你真笨", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"你是笨蛋", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"你真蠢", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"你好蠢", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"你太笨了", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"怎么这么笨", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"笨笨的你", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"有点难过", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"不太开心", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"我很委屈", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"我想哭了", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"心情低落", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"我不开心", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"我现在不开心", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"我好难过", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"非常难过", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"特别失落", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"安慰我吧", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"鼓励我下", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"我好累啊", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"压力好大", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"有点烦躁", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"我很焦虑", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
};

static const offline_intent_word_t s_offline_intent_pinyin_words[] = {
    {"pei wo liao liao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"xiang shuo shuo hua", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"sui bian liao liao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"pei wo liao tian", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"zhao ni shuo hua", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"you dian xiang liao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"xian zai liao hui", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"pei wo shuo shuo hua", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"liao hui er tian", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"pei wo shuo ji ju", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"zao shang hao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"zao an wen hou", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"zhong wu hao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"xia wu hao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"zao shang hao ya", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"zhong wu hao ya", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"xia wu hao ya", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"wan shang hao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"wan shang hao ya", MODEL_VOICE_OFFLINE_INTENT_CHAT, 4},
    {"wo hao wu liao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"ni hao wu liao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"pei wo wan ba", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"hao wu liao ya", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"wo you dian wu liao", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"tai wu liao le", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"wan dian sha ba", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"zhao dian hao wan de", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"ting wu liao de", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"pei wo jie jie men", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"lai pei wo wan", MODEL_VOICE_OFFLINE_INTENT_CHAT, 5, 3},
    {"ni hen ke ai", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"ni zhen hao wan", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"ni hao you qu", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"zhen you yi si", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"zhe ge hao wan", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"ni hen tie xin", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"ni hen dong wo", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 11},
    {"ni zhen li hai", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni hen bu cuo", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni zhen bang ya", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni tai bang le", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni zhen li hai ya", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni bang bang de", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni hen you xiu", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"biao xian bu cuo", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"ni zhen niu", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"gei ni dian zan", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"te bie kai xin", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"tai kai xin le", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"gao xing huai le", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"wo hao kai xin", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"wo zhen kai xin", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"zhen gao xing a", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"xin qing zhen hao", MODEL_VOICE_OFFLINE_INTENT_EMOTION_POSITIVE, 26, 2},
    {"biao yan yi xia", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"lai ge jie mu", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"zai lai yi duan", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"zhan shi ben ling", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"re nao yi xia", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"tiao ge wu ba", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"zhuan ge quan ba", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"zuo you yao yao", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"kai xin dong zuo", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"jiang ge gu shi", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"bo er tong gu shi", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"jiang ge xiao hua", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"shuo ge xiao hua", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"jiang dian hao wan de", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"lai dian you qu de", MODEL_VOICE_OFFLINE_INTENT_TASK, 13},
    {"wan wen da ba", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"bi sai da ti", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"tiao zhan you xi", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"an pai you xi", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"lai ge hu dong", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"huan ge wan fa", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"cai mi yu ba", MODEL_VOICE_OFFLINE_INTENT_TASK, 14},
    {"chang shou ge ba", MODEL_VOICE_OFFLINE_INTENT_TASK, 15},
    {"fang dian yin yue", MODEL_VOICE_OFFLINE_INTENT_TASK, 15},
    {"bo qing song yin yue", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"zhen hao ting ya", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"chang yi duan ba", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"xue wo shuo hua", MODEL_VOICE_OFFLINE_INTENT_QA, 15},
    {"ni jiao shen me", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni jiao shen me ming zi", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni ming zi jiao sha", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni jiao sha ya", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni jiao sha ming", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni de ming zi", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni shi shui ya", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni shi shui a", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"jie shao yi xia", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"ni hui shen me", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni hui gan sha", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni neng zuo sha", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni neng gan ma", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni dou hui sha", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni you shen me ben ling", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni you sha ben shi", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni neng pei wo wan ma", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni hui biao yan ma", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni hui chang ge ma", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"ni hui jiang gu shi ma", MODEL_VOICE_OFFLINE_INTENT_QA, 17},
    {"jin tian tian qi zen yang", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian tian qi zen me yang", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian tian qi hao me", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian tian qi hao ma", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian re bu re", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian leng bu leng", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian hui xia yu ma", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian you yu ma", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian shi he chu men ma", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"wai mian tian qi za yang", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"tian qi zen me yang", MODEL_VOICE_OFFLINE_INTENT_QA, 18},
    {"jin tian zhou ji", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"xian zai ji dian", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"wai mian ji du", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"jin tian ji hao", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"ji dian le ya", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"xian zai sha shi hou", MODEL_VOICE_OFFLINE_INTENT_QA, 19},
    {"zhe ci sha yi si", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"zhe hua za li jie", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"gui ze za li jie", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"jiang jian dan dian", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"huan ge shuo fa", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"ju ge li zi", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"xiang xi dian shuo", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"wo gai za ban", MODEL_VOICE_OFFLINE_INTENT_QA, 20},
    {"ni hao ben", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"ni zhen ben", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"ni shi ben dan", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"ni zhen chun", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"ni hao chun", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"ni tai ben le", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"zen me zhe me ben", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"ben ben de ni", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"you dian nan guo", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"bu tai kai xin", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"wo hen wei qu", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"wo xiang ku le", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"xin qing di luo", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"wo bu kai xin", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"wo xian zai bu kai xin", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"wo hao nan guo", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"fei chang nan guo", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"te bie shi luo", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 23, 2},
    {"an wei wo ba", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"gu li wo xia", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"wo hao lei a", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"ya li hao da", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"you dian fan zao", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
    {"wo hen jiao lv", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 25},
};

typedef struct {
    const char *label;
    model_voice_offline_intent_t intent;
    int tone_id;
    uint8_t tone_count;
} offline_intent_label_t;

static const offline_intent_label_t s_offline_intent_labels[] = {
    {"闲聊意图", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"xian liao yi tu", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"xian2 liao2 yi4 tu2", MODEL_VOICE_OFFLINE_INTENT_CHAT, 3},
    {"正面评价意图", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"zheng mian ping jia yi tu", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"zheng4 mian4 ping2 jia4 yi4 tu2", MODEL_VOICE_OFFLINE_INTENT_POSITIVE, 8, 3},
    {"任务型意图", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"ren wu xing yi tu", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"ren4 wu4 xing2 yi4 tu2", MODEL_VOICE_OFFLINE_INTENT_TASK, 12},
    {"问答型意图", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"wen da xing yi tu", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"wen4 da2 xing2 yi4 tu2", MODEL_VOICE_OFFLINE_INTENT_QA, 16},
    {"情感反馈意图", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"qing gan fan kui yi tu", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
    {"qing2 gan3 fan3 kui4 yi4 tu2", MODEL_VOICE_OFFLINE_INTENT_EMOTION_NEGATIVE, 21, 2},
};

static bool word_table_match(const offline_intent_word_t *words, size_t count, const char *command,
                             model_voice_offline_intent_t *intent, int *tone_id)
{
    for (size_t i = 0; i < count; i++) {
        if (strcmp(words[i].word, command) == 0) {
            *intent = words[i].intent;
            *tone_id = select_tone_id(words[i].tone_id, words[i].tone_count, command);
            return true;
        }
    }

    return false;
}

bool model_offline_intent_words_match(const char *command, model_voice_offline_intent_t *intent, int *tone_id)
{
    char normalized_command[64];

    if (intent == NULL || tone_id == NULL) {
        return false;
    }

    if (command == NULL || command[0] == '\0') {
        return false;
    }

    normalize_command(command, normalized_command, sizeof(normalized_command));
    command = normalized_command;
    if (command[0] == '\0') {
        return false;
    }

    if (word_table_match(s_offline_intent_words,
                         sizeof(s_offline_intent_words) / sizeof(s_offline_intent_words[0]),
                         command, intent, tone_id)) {
        return true;
    }

    if (word_table_match(s_offline_intent_pinyin_words,
                         sizeof(s_offline_intent_pinyin_words) / sizeof(s_offline_intent_pinyin_words[0]),
                         command, intent, tone_id)) {
        return true;
    }

    for (size_t i = 0; i < sizeof(s_offline_intent_labels) / sizeof(s_offline_intent_labels[0]); i++) {
        if (strcmp(s_offline_intent_labels[i].label, command) == 0) {
            *intent = s_offline_intent_labels[i].intent;
            *tone_id = select_tone_id(s_offline_intent_labels[i].tone_id,
                                      s_offline_intent_labels[i].tone_count,
                                      command);
            return true;
        }
    }

    return false;
}
