#include <string.h>
#include "FreeRTOS.h"
#include "plat_os.h"
#include "lisa_log.h"


#define MEM_DEBUG   0
#if MEM_DEBUG 
static long sram_allocated=0,psram_allocated=0;
#endif
void* os_mem_alloc_ext(unsigned int size, int type)
{
#if MEM_DEBUG
    if(type)
        psram_allocated+=size;
    else 
        sram_allocated+=size;
    //LOGI("[plat_os]alloc ext size:%u,type:%d,total:%ld/%ld\n",size,type,sram_allocated,psram_allocated);
    vTaskDelay(10);
#endif
    switch(type)
    {
        case OS_MEM_IRAM:
            return psram_malloc_align(64,size);
        case OS_MEM_ERAM:
            return psram_malloc_align(64,size);
        default:
            return NULL;
    }
    return NULL;
}

void* os_mem_realloc_ext(void* old_ptr, unsigned int new_size, int type)
{
    switch(type)
    {
        case OS_MEM_IRAM:
            return psram_realloc(old_ptr, new_size);
        case OS_MEM_ERAM:
            return psram_realloc(old_ptr, new_size);
        default:
            return NULL;
    }
    return NULL;
}

void* os_mem_alloc(unsigned int size)
{
    void *ptr = os_mem_alloc_ext(size, OS_MEM_ERAM);
    if(ptr)
    {
        memset(ptr, 0, size);
    }
    
    return ptr;
}

void* os_mem_realloc(void* old_ptr, unsigned int new_size)
{
    void *ptr = os_mem_realloc_ext(old_ptr, new_size, OS_MEM_ERAM);

    return ptr;
}

void* os_mem_calloc(unsigned int num, unsigned int size)
{
    void *ptr = os_mem_alloc_ext(num * size, OS_MEM_ERAM);
    if(ptr)
    {
        memset(ptr, 0, num * size);
    }
    return ptr;
}

void os_mem_free(void* ptr)
{
    psram_free(ptr);
    return;
}

// extern uint32_t get_time_us(void);

uint32_t os_ticks_get(void)
{
    TickType_t ticks = xTaskGetTickCount();
    return (uint32_t)ticks;
}

//psram strdup
char *pendup(char *s)  
{
    if(s == NULL||*s==0)
        return NULL;
    uint32_t len = strlen(s) + 1;
    if(len>1024){
        LOGW("[pendup]big str,len>1k:%lu\n",len);
    }
    void *new = os_mem_alloc(len);
	if(new == NULL) return NULL;
	return (char *)memcpy(new, s, len);
}
