#ifndef __LANGUAGE_DETECT_H_
#define __LANGUAGE_DETECT_H_
#include <stdint.h>

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*语种类别*/
typedef enum {
	LANGUAGE_TYPE_CN = 0,	    /*中文*/
	LANGUAGE_TYPE_EN = 1,	    /*英文*/
	LANGUAGE_TYPE_PINYIN = 3,   /*拼音*/
	LANGUAGE_TYPE_PHONETIC = 4, /*音标*/
} language_type_e;

typedef enum {
	LANGUAGE_DETECT_CN_PRIORITY = 0,  /*语种判断中文优先*/
	LANGUAGE_DETECT_EN_PRIORITY = 1,  /*语种判断英文优先*/
	LANGUAGE_DETECT_FIX_PRIORITY = 3, /*语种判断固定优先级*/
} language_detect_priority_t;

typedef enum {

	CHARACTER_TYPE_UNKNOWN = 0,   /*未知字符*/
	CHARACTER_TYPE_NUMBER = 1,    /*数字*/
	CHARACTER_TYPE_PINYIN = 2,    /*中文拼音*/
	CHARACTER_TYPE_PHONETIC = 3,  /*英文音标*/
	CHARACTER_TYPE_CN = 4,	      /*中文*/
	CHARACTER_TYPE_EN = 5,	      /*英文*/
	CHARACTER_TYPE_SYMBOL_CN = 6, /*中文标点符号*/
	CHARACTER_TYPE_SYMBOL_EN = 7, /*英文标点符号*/

} character_type_t;

/*****************************************************************************
 * 将一个字符的UTF8编码转换成Unicode(UCS-2和UCS-4)编码.
 *
 * 参数:
 *    pInput      指向输入缓冲区, 以UTF-8编码
 *    Unic        指向输出缓冲区, 其保存的数据即是Unicode编码值,
 *                类型为unsigned long .
 *
 * 返回值:
 *    成功则返回该字符的UTF8编码所占用的字节数; 失败则返回0.
 *
 * 注意:
 *     1. UTF8没有字节序问题, 但是Unicode有字节序要求;
 *        字节序分为大端(Big Endian)和小端(Little Endian)两种;
 *        在Intel处理器中采用小端法表示, 在此采用小端法表示. (低地址存低位)
 ****************************************************************************/
static int inline get_utf8_encoder_bytes(const unsigned char Input)
{
	unsigned char c = Input;

	if (c < 0x80)
		return 1; // 0xxxxxxx 返回0
	if (c >= 0x80 && c < 0xC0)
		return -1; // 10xxxxxx 返回-1
	if (c >= 0xC0 && c < 0xE0)
		return 2; // 110xxxxx 返回2
	if (c >= 0xE0 && c < 0xF0)
		return 3; // 1110xxxx 返回3
	if (c >= 0xF0 && c < 0xF8)
		return 4; // 11110xxx 返回4
	if (c >= 0xF8 && c < 0xFC)
		return 5; // 111110xx 返回5
	if (c >= 0xFC)
		return 6; // 1111110x 返回6

	return 0;
}

extern character_type_t character_detect(const char *text, uint32_t len, uint32_t *code_size);
extern language_type_e language_detect(const char *text, language_detect_priority_t priority);
extern void tester_language_detect(void);

#ifdef __cplusplus
}
#endif

#endif