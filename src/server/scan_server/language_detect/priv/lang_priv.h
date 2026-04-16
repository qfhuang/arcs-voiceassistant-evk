#ifndef __LANGUAGE_PRIV_H_
#define __LANGUAGE_PRIV_H_
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

static const char* lang_phonecn_list[] = {
"ang",      "ao",       "bei",      "bi",   "bian",     "biao",     "bie",  "bo",   "bu",       "ca",       "cai",      "cao",      "ce",       "cen",      "ceng",     "chan",
"chang",    "chao",     "che",      "chen", "cheng",    "chong",    "chu",  "chua", "chuai",    "chuan",    "chuang",   "chui",     "chun",     "chuo",     "ci",       "cong",     
"cou",      "cu",       "cuan",     "cui",  "cuo",      "cei",      "deng", "di",   "dia",      "dian",     "diao",     "diu",      "dou",      "duan",     "dui",      "ei",       
"eng",      "fei",      "feng",     "fo",   "fu",       "fiao",     "ga",   "gai",  "gao",      "ge",       "gei",      "geng",     "gu",       "gua",      "guai",     "guang",
"gui",      "guo",      "hai",      "hei",  "heng",     "hou",      "hu",   "hua",  "huai",     "huan",     "huang",    "huo",      "ji",       "jia",      "jian",     "jiang",
"jiao",     "jie",      "jiong",    "jiu",  "ju",       "juan",     "jue",  "jun",  "kai",      "kan",      "kang",     "kao",      "ke",       "keng",     "ku",       "kua",
"kuai",     "kuang",    "kui",      "kun",  "lai",      "lan",      "lang", "le",   "leng",     "li",       "lia",      "lian",     "liao",     "lin",      "liu",      "lou",      
"lu",       "lue",      "lun",      "m",    "mang",     "mao",      "mei",  "meng", "mian",     "miao",     "mie",      "miu",      "mo",       "mou",      "nai",      "nang",     
"nao",      "nei",      "nen",      "neng", "ng",       "ni",       "nian", "niang","niao",     "nie",      "ning",     "niu",      "nuan",     "nuo",      "nve",      "ou",       
"pao",      "pei",      "peng",     "pi",   "piao",     "pou",      "pu",   "qi",   "qia",      "qian",     "qiao",     "qie",      "qin",      "qing",     "qiong",    "qiu",
"qu",       "quan",     "que",      "qun",  "rao",      "reng",     "ri",   "rong", "rou",      "ru",       "ruan",     "rui",      "ruo",      "sa",       "sai",      "san",      
"sao",      "seng",     "shai",     "shao", "shei",     "shen",     "shi",  "shou", "shu",      "shua",     "shuai",    "shuan",    "shuang",   "shui",     "shuo",     "su",
"suan",     "sui",      "suo",      "teng", "tian",     "tiao",     "tou",  "tu",   "tuan",     "tuo",      "wa",       "wai",      "wang",     "wei",      "weng",     "wu",
"xia",      "xian",     "xiang",    "xiao", "xie",      "xin",      "xing", "xiong","xiu",      "xu",       "xuan",     "xue",      "xun",      "yang",     "yao",      "ying",
"yong",     "yu",       "yun",      "zai",  "zao",      "ze",       "zei",  "zeng", "zha",      "zhai",     "zhan",     "zhang",    "zhao",     "zhe",      "zhei",     "zhen",
"zheng",    "zhi",      "zhong",    "zhou", "zhu",      "zhua",     "zhuai","zhuan","zhuang",   "zhui",     "zhun",     "zhuo",     "zi",       "zong",     "zou",      "zu",
"zuan",     "zui",      "zun",      "zuo"
};


static int is_special_phonecn(const char* text,uint32_t len){
    uint32_t ui32i;
    uint32_t ui32len;

    for(ui32i=0;ui32i<sizeof(lang_phonecn_list)/sizeof(lang_phonecn_list[0]);ui32i++){
        ui32len = strlen(lang_phonecn_list[ui32i]);

        if( (ui32len == len)&&
            (0 == memcmp(lang_phonecn_list[ui32i],
                        text,len)))
        {
            return true;
            
        }
    }
    return false;   
}

#ifdef __cplusplus
}
#endif

#endif