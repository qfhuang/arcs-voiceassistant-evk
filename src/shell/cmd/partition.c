/**
 * @file partition.c
 * @brief `part` shell command — partition table inspection and maintenance.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include "cmd.h"
#include "shell.h"
#include "partition_manager.h"

static const char *type_name(partition_type_t t)
{
    switch (t) {
    case PARTITION_TYPE_BOOTLOADER: return "bootloader";
    case PARTITION_TYPE_FIRMWARE:   return "firmware";
    case PARTITION_TYPE_RESOURCE:   return "resource";
    case PARTITION_TYPE_FACTORY:    return "factory";
    case PARTITION_TYPE_METADATA:   return "metadata";
    case PARTITION_TYPE_DATA:       return "data";
    default:                   return "?";
    }
}

static const char *storage_name(storage_id_t s)
{
    switch (s) {
    case PARTITION_STORAGE_FLASH: return "flash";
    case PARTITION_STORAGE_EMMC:  return "emmc";
    default:            return "?";
    }
}

static int list_visitor(const partition_desc_t *p, void *ctx)
{
    (void)ctx;
    printf("  %-14s %-10s %-10s 0x%010" PRIx64 " 0x%010" PRIx64 " %s%s%s%s\n",
           p->name, type_name(p->type), storage_name(p->storage),
           p->offset, p->size,
           (p->attrs & PARTITION_ATTR_RO) ? "ro " : "",
           (p->attrs & PARTITION_ATTR_RW) ? "rw " : "",
           (p->attrs & PARTITION_ATTR_OTA) ? "ota " : "",
           p->encrypted ? "enc" : "");
    return 0;
}

static int part_cmd_list(int argc, char **argv)
{
    (void)argc; (void)argv;
    printf("  %-14s %-10s %-10s %-12s %-12s %s\n",
           "NAME", "TYPE", "STORAGE", "OFFSET", "SIZE", "FLAGS");
    partition_foreach(list_visitor, NULL);
    return 0;
}

static int part_cmd_info(int argc, char **argv)
{
    if (argc < 1) {
        printf("usage: part info <name>\n");
        return -1;
    }
    const partition_desc_t *p = partition_find_by_name(argv[0]);
    if (p == NULL) {
        printf("partition '%s' not found\n", argv[0]);
        return -1;
    }
    printf("name:      %s\n", p->name);
    printf("type:      %s\n", type_name(p->type));
    printf("storage:   %s\n", storage_name(p->storage));
    printf("offset:    0x%" PRIx64 "\n", p->offset);
    printf("size:      0x%" PRIx64 "\n", p->size);
    printf("attrs:     0x%08x\n", p->attrs);
    printf("encrypted: %u\n", (unsigned)p->encrypted);
    return 0;
}

static int part_cmd_dump(int argc, char **argv)
{
    if (argc < 1) {
        printf("usage: part dump <name> [off] [len]\n");
        return -1;
    }
    const partition_desc_t *p = partition_find_by_name(argv[0]);
    if (p == NULL) {
        printf("partition '%s' not found\n", argv[0]);
        return -1;
    }
    uint64_t off  = (argc > 1) ? (uint64_t)strtoull(argv[1], NULL, 0) : 0;
    uint64_t req  = (argc > 2) ? (uint64_t)strtoull(argv[2], NULL, 0) : 64;
    uint32_t len  = req > 256 ? 256 : (uint32_t)req;

    uint8_t buf[256];
    int rc = partition_read(p, off, buf, len);
    if (rc) {
        printf("read failed: %d\n", rc);
        return rc;
    }
    for (uint32_t i = 0; i < len; i++) {
        if ((i & 0x0f) == 0) printf("\n  0x%08" PRIx64 ":", off + i);
        printf(" %02x", buf[i]);
    }
    printf("\n");
    return 0;
}

static int part_cmd_erase(int argc, char **argv)
{
    if (argc < 1) {
        printf("usage: part erase <name>\n");
        return -1;
    }
    const partition_desc_t *p = partition_find_by_name(argv[0]);
    if (p == NULL) {
        printf("partition '%s' not found\n", argv[0]);
        return -1;
    }
    int rc = partition_erase(p);
    if (rc) {
        printf("erase failed: %d\n", rc);
        return rc;
    }
    printf("erased %s (0x%" PRIx64 " bytes)\n", p->name, p->size);
    return 0;
}

static int part_cmd_help(int argc, char **argv);
static const struct listen_cmd_t g_part_cmds[] = {
    {"list", part_cmd_list, "list all partitions"},
    {"info", part_cmd_info, "part info <name>"},
    {"dump", part_cmd_dump,  "part dump <name> [off] [len]"},
    {"erase", part_cmd_erase, "part erase <name>"},
    {"help", part_cmd_help, NULL},
};

static int part_cmd_help(int argc, char **argv)
{
    (void)argc; (void)argv;
    int n = sizeof(g_part_cmds) / sizeof(g_part_cmds[0]);
    for (int i = 0; i < n; i++) {
        if (g_part_cmds[i].help) {
            printf("%-12s: %s\n", g_part_cmds[i].name, g_part_cmds[i].help);
        }
    }
    return 0;
}

static int part_cmd_handler(int argc, char **argv)
{
    if (argc < 2) {
        part_cmd_help(argc, argv);
        return 0;
    }
    int n = sizeof(g_part_cmds) / sizeof(g_part_cmds[0]);
    for (int i = 0; i < n; i++) {
        if (strcmp(g_part_cmds[i].name, argv[1]) == 0) {
            return g_part_cmds[i].exec(argc - 2, argv + 2);
        }
    }
    part_cmd_help(argc, argv);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 part, part_cmd_handler, partition manager cmd group);
