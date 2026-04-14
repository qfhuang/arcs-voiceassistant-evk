#ifndef SYSHEAP_H
#define SYSHEAP_H

#include <stddef.h>

void *inram_malloc(size_t align, size_t size);
void inram_free(void *ptr);

#endif
