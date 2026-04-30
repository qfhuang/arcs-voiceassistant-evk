#ifndef __plat_os_h__
#define __plat_os_h__

#include <stdint.h>
#include <string.h>
#include "sysheap.h"

#define OS_NO_WAIT      0
#define OS_WAIT_FOREVER 0xFFFFFFFF

#define OS_EFAIL       -1
#define OS_EOK          0

#define OS_MEM_IRAM    0   //芯片内部ram
#define OS_MEM_ERAM    1   //芯片外部ram 

void* os_mem_alloc(unsigned int size);
void* os_mem_realloc(void* old_ptr, unsigned int new_size);
void* os_mem_calloc(unsigned int num, unsigned int size);
void os_mem_free(void* ptr);
void* os_mem_alloc_ext(unsigned int size, int type);
void* os_mem_realloc_ext(void* old_ptr, unsigned int new_size, int type);

// uint32_t os_ticks_get(void);

//psram strdup
char *pendup(char *s);
#endif