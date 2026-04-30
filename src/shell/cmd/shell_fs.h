/**
 * @file shell_fs.h
 * @author Letter (nevermindzzt@gmail.com)
 * @brief scanpen 项目的 shell 文件系统支持
 * @version 0.1
 * @date 2020-07-22
 *
 * @copyright (c) 2020 Letter
 *
 */
#ifndef __SHELL_FS_H__
#define __SHELL_FS_H__

#include "stddef.h"
#include "shell.h"

#define     SHELL_FS_VERSION                "1.0.0"

#define     SHELL_COMPANION_ID_FS           100

#define     SHELL_FS_LIST_FILE_BUFFER_MAX   4096

/**
 * @brief shell 文件系统支持结构体
 *
 * 承载平台适配层的各个操作函数指针 + 当前工作目录信息
 */
typedef struct shell_fs
{
    size_t (*getcwd)(char *, size_t);
    size_t (*chdir)(char *);
    size_t (*listdir)(char *dir, char *buffer, size_t maxLen);
    int (*remove)(const char *path);
    int (*rename)(const char *oldpath, const char *newpath);
    int (*mkdir)(const char *path);
    int (*rmdir)(const char *path);
    size_t (*readfile)(const char *path, char *buffer, size_t maxLen);

    struct {
        char *path;
        size_t pathLen;
    } info;
} ShellFs;

/**
 * @brief 初始化 shell 文件系统支持 —— 唯一对外入口
 *
 * 内部会绑定 scanpen 平台适配层 (getcwd/chdir/listdir/...)，
 * 并从平台的 getcwd() 读取初始 cwd 写入 info.path。
 * 每个 ShellFs 实例调用一次即可；不要再额外调用 scanpenFsInit()。
 *
 * 注意：实际项目中 shell FS 命令 (cd/ls/mv/...) 首次使用时会懒分配并注册
 * ShellFs companion，应用层通常不需要直接调用本函数。仅为自定义 shell
 * host 需要挂接自己的 ShellFs 实例时保留此入口。
 *
 * @param shellFs    shell 文件系统对象 (调用方预分配)
 * @param pathBuffer 路径缓冲区 (调用方预分配, 生命周期 >= shellFs)
 * @param pathLen    路径缓冲区字节数
 */
void shellFsInit(ShellFs *shellFs, char *pathBuffer, size_t pathLen);

/**
 * @brief 向后兼容别名 —— 只设置平台操作函数指针，不初始化 path。
 *
 * 新代码请使用 shellFsInit() 一次性完成 ops 设置 + path 初始化。
 * @deprecated 仅设指针的 API 容易导致"忘记初始化 path"的 bug。
 */
void scanpenFsInit(ShellFs *shellFs);

#endif
