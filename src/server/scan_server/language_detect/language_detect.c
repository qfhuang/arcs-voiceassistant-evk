#include "language_detect.h"
#include "priv/lang_priv.h"

#include <string.h>

#define TAG "language_detect"
#include "lisa_log.h"

static int enc_utf8_to_unicode_one(const unsigned char *pInput, unsigned long *Unic)
{
	char b1, b2, b3, b4, b5, b6;
	int utfbytes = get_utf8_encoder_bytes(*pInput);
	unsigned char *pOutput = (unsigned char *)Unic;

	*Unic = 0x0; /*把 *Unic 初始化为全零 */
	switch (utfbytes) {
	case 1:
		*pOutput = *pInput;
		utfbytes += 1;
		break;
	case 2:
		b1 = *pInput;
		b2 = *(pInput + 1);
		if ((b2 & 0xC0) != 0x80) {
			return 0;
		}
		*pOutput = (b1 << 6) + (b2 & 0x3F);
		*(pOutput + 1) = (b1 >> 2) & 0x07;
		break;
	case 3:
		b1 = *pInput;
		b2 = *(pInput + 1);
		b3 = *(pInput + 2);
		if (((b2 & 0xC0) != 0x80) || ((b3 & 0xC0) != 0x80))
			return 0;
		*pOutput = (b2 << 6) + (b3 & 0x3F);
		*(pOutput + 1) = (b1 << 4) + ((b2 >> 2) & 0x0F);
		break;
	case 4:
		b1 = *pInput;
		b2 = *(pInput + 1);
		b3 = *(pInput + 2);
		b4 = *(pInput + 3);
		if (((b2 & 0xC0) != 0x80) || ((b3 & 0xC0) != 0x80) || ((b4 & 0xC0) != 0x80))
			return 0;
		*pOutput = (b3 << 6) + (b4 & 0x3F);
		*(pOutput + 1) = (b2 << 4) + ((b3 >> 2) & 0x0F);
		*(pOutput + 2) = ((b1 << 2) & 0x1C) + ((b2 >> 4) & 0x03);
		break;
	case 5:
		b1 = *pInput;
		b2 = *(pInput + 1);
		b3 = *(pInput + 2);
		b4 = *(pInput + 3);
		b5 = *(pInput + 4);
		if (((b2 & 0xC0) != 0x80) || ((b3 & 0xC0) != 0x80) || ((b4 & 0xC0) != 0x80) || ((b5 & 0xC0) != 0x80))
			return 0;
		*pOutput = (b4 << 6) + (b5 & 0x3F);
		*(pOutput + 1) = (b3 << 4) + ((b4 >> 2) & 0x0F);
		*(pOutput + 2) = (b2 << 2) + ((b3 >> 4) & 0x03);
		*(pOutput + 3) = (b1 << 6);
		break;
	case 6:
		b1 = *pInput;
		b2 = *(pInput + 1);
		b3 = *(pInput + 2);
		b4 = *(pInput + 3);
		b5 = *(pInput + 4);
		b6 = *(pInput + 5);
		if (((b2 & 0xC0) != 0x80) || ((b3 & 0xC0) != 0x80) || ((b4 & 0xC0) != 0x80) || ((b5 & 0xC0) != 0x80) || ((b6 & 0xC0) != 0x80))
			return 0;
		*pOutput = (b5 << 6) + (b6 & 0x3F);
		*(pOutput + 1) = (b5 << 4) + ((b6 >> 2) & 0x0F);
		*(pOutput + 2) = (b3 << 2) + ((b4 >> 4) & 0x03);
		*(pOutput + 3) = ((b1 << 6) & 0x40) + (b2 & 0x3F);
		break;
	default:
		return 0;
		break;
	}

	return utfbytes;
}

static inline int is_number(const char *text, uint32_t len, uint32_t *code_size)
{
	if ((*text >= '0' && *text <= '9')) {
		*code_size = 1;
		return true;
	}
	return false;
}

static const char *phonetic_list_cn[] = {"ā", "á", "ǎ", "à", "ō", "ó", "ǒ", "ò", "ê", "ê̄", "ế", "ê̌", "ề", "ē", "é", "ě", "è", "ī", "í", "ǐ",
					 "ì", "ū", "ú", "ǔ", "ù", "ü", "ǖ", "ǘ", "ǚ", "ǜ", "m̄", "ḿ", "m̀", "ń", "ň", "ǹ", "ẑ", "ĉ", "ŝ", "ŋ"};

static const char *phonetic_list_en[] = {
	"ɑ::", "ɑːː", "ɑ:", "ɑː", "ɑ",	 "ɒ:", "ɒː",  "ɪə",  "ɪr", "ɔː", "ɔ:", "ʊə", "ʊr", "ɜː", "ɜ:", "ɝ",  "ə:",
	"əː",  "ɔɪ",  "ɔi", "əʊ", "oʊʊ", "oʊ", "iːː", "i::", "iː", "i:", "tʃ", "eə", "eɪ", "aʊ", "aɪ", "dʒ", "uː",
	"u:",  "æ",   "ʌ",  "ɪ",  "ə",	 "ɚ",  "ŋ",   "ʃ",   "θ",  "ʒ",	 "ð",  "dr", "ɒ",  "ɔ",	 "ʊ",  "ɡ",  "ɛ",
};

static const char *symbol_list_en[] = {".", "?", "!", ",", ":", "…", ";", "-", "–", "—", "(", ")", "[", "]", "{",  "}", "\"",
				       "'", "'", "/", "&", "$", "#", "%", "^", "*", "@", "_", "|", ">", "<", "\\", "π"};

static const char *symbol_list_cn[] = {
	"。", "？", "！", "，", "、", "；", "：", "”", "”",  "﹃", "﹄", "‘",  "’",    "﹁", "﹂",   "（", "）", "［", "］", "〔", "〕", "【", "】",
	"——", "—",  "……", "…",	"－", "-",  "～", "·", "《", "》", "〈", "〉", "﹏﹏", "﹏", "＿＿", "＿", ".",	 "+",  "-",  "×",  "÷",	 "=",  "￥",
};

#define IS_ASCII_CHAR(chr)  (((chr >= 'a') && (chr <= 'z')) || ((chr >= 'A') && (chr <= 'Z')))
#define IS_ASCII_SPACE(chr) ((chr == ' ') || (chr == '\t') || (chr == '\r') || (chr == '\n'))
#define IS_NUMBER(chr)	    ((chr >= '0') && (chr <= '9'))
#define IS_INCONNECTOR_CHAR(chr)                                                                                                                     \
	((chr == '-') || (chr == '\'') || (chr == '.') || (chr == '(') || (chr == ')') || (chr == '&') || (chr == ':') || (chr == '/'))

static inline int is_character_cn(const char *text, uint32_t len, uint32_t *code_size)
{
	uint32_t ui32size = 0;
	unsigned long unicode_value = 0;

	ui32size = enc_utf8_to_unicode_one(text, &unicode_value);

	if (((unicode_value >= 0x2e80) && (unicode_value <= 0x2eff)) || // 中日韓部首補充（CJK Radicals Supplement）
	    ((unicode_value >= 0x2f00) && (unicode_value <= 0x2fdf)) || // 康熙部首（Kangxi Radicals）
	    ((unicode_value >= 0x2ff0) && (unicode_value <= 0x2fff)) || // 表意文字描述字元（Ideographic Description Characters）
	    ((unicode_value >= 0x3100) && (unicode_value <= 0x312f)) || // 注音符號（Bopomofo）
	    ((unicode_value >= 0x3190) && (unicode_value <= 0x319f)) || // 漢文標註號（Kanbun）
	    ((unicode_value >= 0x3200) && (unicode_value <= 0x32ff)) || // 中日韓圍繞字元及月份（Enclosed CJK Letters and Months）
	    ((unicode_value >= 0x3400) && (unicode_value <= 0x4db5)) || // 中日韓統一表意文字擴展區A（CJK Unified Ideographs Extension A）
	    ((unicode_value >= 0x4e00) && (unicode_value <= 0x9fd5)) || // 中日韓統一表意文字（CJK Unified Ideographs）
	    ((unicode_value >= 0xf900) && (unicode_value <= 0xfad9)) ||
	    ((unicode_value >= 0xfa30) && (unicode_value <= 0xfa6a)) || // 中日韓相容表意文字（CJK Compatibility Ideographs）
	    ((unicode_value >= 0xfa70) && (unicode_value <= 0xfad9)) ||
	    ((unicode_value >= 0x20000) && (unicode_value <= 0x2a6d6)) || // 中日韓統一表意文字擴展區B（CJK Unified Ideographs Extension B）
	    ((unicode_value >= 0x2a700) && (unicode_value <= 0x2b734)) || // 中日韓統一表意文字擴展區C（CJK Unified Ideographs Extension C）
	    ((unicode_value >= 0x2b740) && (unicode_value <= 0x2b81d)) || // 中日韓統一表意文字擴展區D（CJK Unified Ideographs Extension D）
	    ((unicode_value >= 0x2f800) && (unicode_value <= 0x2fa1d)) // 中日韓統一表意文字擴展區E（CJK Unified Ideographs Extension E）
	) {
		*code_size = ui32size;
		return true;
	}

	return false;
}
static inline int is_phonetic_en(const char *text, uint32_t len, uint32_t *code_size)
{
	uint32_t ui32i;
	const char *in_pos = text;

	for (ui32i = 0; ui32i < sizeof(phonetic_list_en) / sizeof(phonetic_list_en[0]); ui32i++) {
		if ((0 == memcmp(phonetic_list_en[ui32i], in_pos, strlen(phonetic_list_en[ui32i]))) &&
		    (in_pos + strlen(phonetic_list_en[ui32i]) <= text + len)) {

			*code_size = strlen(phonetic_list_en[ui32i]);
			return true;
		}
	}
	return false;
}
static inline int is_phonetic_cn(const char *text, uint32_t len, uint32_t *code_size)
{
	uint32_t ui32i;
	const char *in_pos = text;

	for (ui32i = 0; ui32i < sizeof(phonetic_list_cn) / sizeof(phonetic_list_cn[0]); ui32i++) {
		if ((0 == memcmp(phonetic_list_cn[ui32i], in_pos, strlen(phonetic_list_cn[ui32i]))) &&
		    (in_pos + strlen(phonetic_list_cn[ui32i]) <= text + len)) {

			*code_size = strlen(phonetic_list_cn[ui32i]);
			return true;
		}
	}
	return false;
}

static inline int is_symbol(const char *text, uint32_t len, uint32_t *code_size)
{
	uint32_t ui32i;
	const char *in_pos = text;

	/*English phone*/
	for (ui32i = 0; ui32i < sizeof(symbol_list_en) / sizeof(symbol_list_en[0]); ui32i++) {
		if ((0 == memcmp(symbol_list_en[ui32i], in_pos, strlen(symbol_list_en[ui32i]))) &&
		    (in_pos + strlen(symbol_list_en[ui32i]) <= text + len)) {

			*code_size = strlen(symbol_list_en[ui32i]);
			return true;
		}
	}

	/*Chinese phone*/
	for (ui32i = 0; ui32i < sizeof(symbol_list_cn) / sizeof(symbol_list_cn[0]); ui32i++) {
		if ((0 == memcmp(symbol_list_cn[ui32i], in_pos, strlen(symbol_list_cn[ui32i]))) &&
		    (in_pos + strlen(symbol_list_cn[ui32i]) <= text + len)) {

			*code_size = strlen(symbol_list_cn[ui32i]);
			return true;
		}
	}
	return false;
}

character_type_t character_detect(const char *text, uint32_t len, uint32_t *code_size)
{
	const char *pos = text;
	uint32_t ui32size = 0;

	/*clean space*/
	for (pos = text; pos < text + len; pos++) {
		if (!IS_ASCII_SPACE(*pos)) {
			break;
		}
	}

	if (IS_NUMBER(*pos)) {
		pos++;
		*code_size = (uint32_t)(pos - text);
		return CHARACTER_TYPE_NUMBER;
	} else if (is_character_cn(pos, (uint32_t)((text + len) - pos), &ui32size)) {
		pos += ui32size;
		*code_size = (uint32_t)(pos - text);
		return CHARACTER_TYPE_CN;
	} else if (is_symbol(pos, (uint32_t)((text + len) - pos), &ui32size)) {
		pos += ui32size;
		*code_size = (uint32_t)(pos - text);
		return CHARACTER_TYPE_SYMBOL_CN;
	} else {
		int phonecn_cnt = 0;
		int phoneen_cnt = 0;
		int en_cnt = 0;
		const char *pstr = pos;
		const char *ptail = NULL;

		for (; pos < text + len;) {

			if (is_phonetic_en(pos, text + len - pos, &ui32size)) {
				phoneen_cnt++;
				pos += ui32size;
				continue;
			} else if (is_phonetic_cn(pos, text + len - pos, &ui32size)) {
				phonecn_cnt++;
				pos += ui32size;
				continue;
			} else if (IS_ASCII_CHAR(*pos)) {
				en_cnt++;
				pos++;
				continue;
			} else if (IS_INCONNECTOR_CHAR(*pos)) {
				pos++;
				continue;
			} else {
				ptail = pos;
				if (IS_ASCII_SPACE(*pos)) {
					pos++;
				}
				break;
			}
		}
		if (ptail == NULL) {
			ptail = pos;
		}
		*code_size = (uint32_t)(pos - text);
		if (phonecn_cnt > 0) {
			return CHARACTER_TYPE_PINYIN;
		} else if (phoneen_cnt > 0) {
			return CHARACTER_TYPE_PHONETIC;
		} else if (en_cnt > 0) {
			if (is_special_phonecn(pstr, ptail - pstr)) {
				return CHARACTER_TYPE_PINYIN;
			}

			return CHARACTER_TYPE_EN;
		}

		return CHARACTER_TYPE_UNKNOWN;
	}
}

language_type_e language_detect(const char *text, language_detect_priority_t method)
{
	int ch_cnt = 0;
	int en_cnt = 0;
	int ch_phone_cnt = 0;
	int en_phone_cnt = 0;
	int number_cnt = 0;
	int symbol_cnt = 0;
	int unknown_cnt = 0;
	const char *pos;
	character_type_t type;
	unsigned long unicode_value = 0;
	uint32_t code_size = 0;

	if(text == NULL){
		return LANGUAGE_TYPE_EN;
	}

	for (pos = text; pos < text + strlen(text);) {

		type = character_detect(pos, (uint32_t)(text + strlen(text) - pos), &code_size);

		if (CHARACTER_TYPE_NUMBER == type) {
			number_cnt++;
		} else if (CHARACTER_TYPE_EN == type) {
			en_cnt++;
		} else if (CHARACTER_TYPE_CN == type) {
			ch_cnt++;
		} else if (CHARACTER_TYPE_PHONETIC == type) {
			en_phone_cnt++;
		} else if (CHARACTER_TYPE_PINYIN == type) {
			ch_phone_cnt++;
		} else if ((CHARACTER_TYPE_SYMBOL_CN == type) || (CHARACTER_TYPE_SYMBOL_EN == type)) {
			symbol_cnt++;
		} else {
			code_size = enc_utf8_to_unicode_one(pos, &unicode_value);
			LISA_LOGW(TAG, "unrecognition idx(%d)(%s)", (uint32_t)(pos - text), pos);
			unknown_cnt++;
		}

		if (code_size == 0) {
			LISA_LOGW(TAG, "unrecognition idx(%d)(%s)", (uint32_t)(pos - text), pos);
			code_size = 1; // FIXME: 如果输入的UTF-8文本编码错误，就跳过这里，然后继续解析
		}

		pos += code_size;
	}

	LISA_LOGI(TAG, "ch_cnt(%d),en_cnt(%d),ch_phone_cnt(%d),en_phone_cnt(%d),number_cnt(%d),symbol_cnt(%d),unknown_cnt(%d)", ch_cnt,
		en_cnt, ch_phone_cnt, en_phone_cnt, number_cnt, symbol_cnt, unknown_cnt);

	symbol_cnt += unknown_cnt;
	/*纯中文*/
	if ((ch_cnt > 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_CN;
	/*纯英文*/
	else if ((ch_cnt == 0) && (en_cnt > 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_EN;
	/*纯拼音*/
	else if ((ch_cnt == 0) && (en_cnt == 0) && (ch_phone_cnt > 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_PINYIN;
	/*纯音标*/
	else if ((ch_cnt == 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt > 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_PHONETIC;
	/*纯数字*/
	else if ((ch_cnt == 0) && (en_cnt == 0) && (ch_phone_cnt > 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_EN;
	/*纯符号*/
	else if ((ch_cnt == 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt == 0) && (symbol_cnt > 0))
		return LANGUAGE_TYPE_EN;

	/*中+英*/
	else if ((ch_cnt > en_cnt) && (en_cnt > 0))
		return LANGUAGE_TYPE_CN;
	else if ((en_cnt >= ch_cnt) && (ch_cnt > 0))
		return LANGUAGE_TYPE_EN;

	/*中+数字*/
	else if ((ch_cnt > 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt > 0))
		return LANGUAGE_TYPE_CN;
	/*中文+数字+符号*/
	else if ((ch_cnt > 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt > 0))
		return LANGUAGE_TYPE_CN;
	/*英文+数字*/
	else if ((ch_cnt == 0) && (en_cnt > 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt > 0))
		return LANGUAGE_TYPE_EN;
	/*英文+数字+符号*/
	else if ((ch_cnt == 0) && (en_cnt > 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt > 0))
		return LANGUAGE_TYPE_EN;
	/*数字+符号*/
	else if ((ch_cnt == 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt > 0))
		return LANGUAGE_TYPE_CN;

	/*中文+拼音*/
	else if ((ch_cnt > 0) && (en_cnt == 0) && (ch_phone_cnt > 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_CN;
	/*英文+音标*/
	else if ((ch_cnt == 0) && (en_cnt > 0) && (ch_phone_cnt == 0) && (en_phone_cnt > 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_EN;

	/*中文+音标*/
	else if ((ch_cnt > 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt > 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_CN;
	/*英文+拼音*/
	else if ((ch_cnt == 0) && (en_cnt > 0) && (ch_phone_cnt > 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_EN;
	/*中文+符号*/
	else if ((ch_cnt > 0) && (en_cnt == 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_CN;
	/*英文+符号*/
	else if ((ch_cnt == 0) && (en_cnt > 0) && (ch_phone_cnt == 0) && (en_phone_cnt == 0) && (number_cnt == 0))
		return LANGUAGE_TYPE_EN;
	else {
		return LANGUAGE_TYPE_EN;
	}

	return LANGUAGE_TYPE_EN;
}
