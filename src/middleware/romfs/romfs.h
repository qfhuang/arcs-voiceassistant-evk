#ifndef __ROMFS_H__
#define __ROMFS_H__

#include <stdint.h>
#include <stdbool.h>

struct romfs;

int romfs_init(struct romfs **p_fs, const void *base_addr, uint32_t size);
int romfs_deinit(struct romfs **p_fs);

int romfs_info_get(struct romfs *fs, const char *path, uint8_t **data, uint32_t *size);
bool romfs_exists(struct romfs *fs, const char *path);
bool romfs_isdir(struct romfs *fs, const char *path);
bool romfs_isfile(struct romfs *fs, const char *path);

#endif
