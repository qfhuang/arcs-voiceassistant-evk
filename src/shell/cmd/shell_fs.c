/**
 * @file shell_fs.c
 * @author Letter (nevermindzzt@gmail.com)
 * @brief shell 文件系统支持实现
 * @version 0.1
 * @date 2020-07-22
 * 
 * @copyright (c) 2020 Letter
 * 
 */
#include "shell_fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdbool.h>
#include <time.h>
#include <stdint.h>
#include "dirent.h"
#include "lsfs.h"

// 内部函数前向声明
static size_t scanpenListdirEx(char *dir, char *buffer, size_t maxLen, bool showAll, bool longFormat);
static int shellCopyFile(const char *source, const char *destination, bool recursive, bool verbose, Shell *shell);
static void shellResolvePath(const char *inputPath, char *outputPath, size_t outputSize, Shell *shell);
static void shellFormatBytes(char *out, size_t outSize, unsigned long long bytes);
static void shellNormalizePath(char *path);

/* scanpen 已知挂载点表。根目录 "/" 的 ls 会枚举其中可访问的项。
 * 首个可访问的项会作为默认 cwd。*/
static const char *kKnownMounts[] = {
    "/SD:/",
    "/FLASH:/",
    NULL
};

/**
 * @brief 获取或懒分配 + 注册 shell FS companion。
 *
 * shellGetCurrent() 仅在命令执行上下文中返回有效的 Shell*，所以无法在
 * 平台初始化时就注册 FS companion。采用懒初始化策略：首次 FS 命令调用
 * 时才创建 ShellFs 实例，绑定 scanpen 平台适配层并挂接为 companion。
 *
 * 分配失败时返回 NULL（后续所有 FS 命令会因 SHELL_ASSERT 直接返回）。
 */
/* scanpen 实际挂载点: /SD:/ 下是真正的文件系统根, "/" 只是 VFS 占位 */
#define SHELL_FS_DEFAULT_CWD "/SD:/"

static ShellFs *shellFsGetOrInit(Shell *shell)
{
    ShellFs *shellFs = shellCompanionGet(shell, SHELL_COMPANION_ID_FS);
    if (shellFs) return shellFs;

    shellFs = calloc(1, sizeof(ShellFs));
    if (!shellFs) return NULL;

    char *pathBuffer = calloc(1, 1024);
    if (!pathBuffer) {
        free(shellFs);
        return NULL;
    }

    shellFsInit(shellFs, pathBuffer, 1024);   // 同时绑定平台 ops 和初始 cwd

    // 底层 VFS (FatFS) 的 getcwd 多数情况返回 "/" (不跟踪 chdir), 所以不能
    // 靠 getcwd 确认挂载点。直接在已知挂载点表里挑第一个 opendir 能打开的,
    // 内部 cwd 直接写该挂载点; 再尝试 chdir 同步底层 (失败也无所谓)。
    if (!pathBuffer[0] || strcmp(pathBuffer, "/") == 0) {
        const char *defaultCwd = SHELL_FS_DEFAULT_CWD;
        for (int i = 0; kKnownMounts[i] != NULL; i++) {
            DIR *probe = opendir(kKnownMounts[i]);
            if (probe) { closedir(probe); defaultCwd = kKnownMounts[i]; break; }
        }
        strncpy(pathBuffer, defaultCwd, 1024 - 1);
        pathBuffer[1024 - 1] = '\0';
        if (shellFs->chdir) {
            shellFs->chdir(pathBuffer);  // 尽力而为, 不校验返回值
        }
    }

    shellSetPath(shell, pathBuffer);
    shellCompanionAdd(shell, SHELL_COMPANION_ID_FS, shellFs);
    return shellFs;
}
/**
 * @brief 切换当前目录 (shell 命令 cd)
 *
 * @param dir 目标目录路径
 */
void shellCD(char *dir)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    if (!dir || strlen(dir) == 0) {
        // 无参数时显示当前目录
        shellWriteString(shell, shellFs->info.path);
        shellWriteString(shell, "\r\n");
        return;
    }
    
    // 将相对路径解析为绝对路径
    char resolvedPath[512];
    shellResolvePath(dir, resolvedPath, sizeof(resolvedPath), shell);

    // 用 stat 验证是目录 — 不依赖 chdir 成功 (底层 VFS 可能不支持 chdir)
    struct stat st;
    if (stat(resolvedPath, &st) != 0 || !S_ISDIR(st.st_mode)) {
        shellWriteString(shell, "error: ");
        shellWriteString(shell, dir);
        shellWriteString(shell, " is not a directory\r\n");
        return;
    }

    // 目录有效则更新内部 cwd; chdir 尽力而为 (对支持的 VFS 同步 process cwd)
    if (shellFs->chdir) {
        shellFs->chdir(resolvedPath);
    }
    strncpy(shellFs->info.path, resolvedPath, shellFs->info.pathLen - 1);
    shellFs->info.path[shellFs->info.pathLen - 1] = '\0';
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_FUNC)|SHELL_CMD_DISABLE_RETURN,
cd, shellCD, change directory);

/**
 * @brief 列出目录内容 (shell 命令 ls)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellLS(int argc, char **argv)
{
    size_t count;
    char *buffer;
    char *targetPath = NULL;
    bool showAll = false;
    bool longFormat = false;
    
    Shell *shell = shellGetCurrent();
    if (!shell) {
        printf("Error: shell is NULL\n");
        return;
    }
    
    ShellFs *shellFs = shellFsGetOrInit(shell);
    if (!shellFs) {
        printf("Error: shellFs is NULL\n");
        return;
    }
    
    if (!shellFs->listdir) {
        shellWriteString(shell, "Error: listdir function not available\r\n");
        return;
    }
    
    // 解析参数
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            // 解析选项位
            for (int j = 1; argv[i][j] != '\0'; j++) {
                switch (argv[i][j]) {
                    case 'a':
                        showAll = true;
                        break;
                    case 'l':
                        longFormat = true;
                        break;
                    default:
                        shellWriteString(shell, "ls: invalid option -- '");
                        shellWriteString(shell, &argv[i][j]);
                        shellWriteString(shell, "'\r\n");
                        return;
                }
            }
        } else {
            // 非选项参数即目标路径
            targetPath = argv[i];
        }
    }

    // 未指定路径时使用当前工作目录
    if (!targetPath) {
        targetPath = shellGetPath(shell);
        if (!targetPath) {
            targetPath = "/";  // 兜底到根目录
        }
    }
    
    // 将相对路径解析为绝对路径
    char resolvedPath[512];
    shellResolvePath(targetPath, resolvedPath, sizeof(resolvedPath), shell);
    
    buffer = SHELL_MALLOC(SHELL_FS_LIST_FILE_BUFFER_MAX);
    if (!buffer) {
        shellWriteString(shell, "Error: failed to allocate memory\r\n");
        return;
    }
    
    // 清零缓冲区, 避免上次残留
    memset(buffer, 0, SHELL_FS_LIST_FILE_BUFFER_MAX);
    
    count = scanpenListdirEx(resolvedPath, buffer, SHELL_FS_LIST_FILE_BUFFER_MAX, showAll, longFormat);
    
    if (count > 0) {
        shellWriteString(shell, buffer);
    } else {
        shellWriteString(shell, "No output from listdir function\r\n");
    }
    
    SHELL_FREE(buffer);
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
ls, shellLS, list files);

/**
 * @brief 移动/重命名文件或目录 (shell 命令 mv)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellMV(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    if (argc != 3) {
        shellWriteString(shell, "usage: mv <source> <destination>\r\n");
        return;
    }
    
    if (!shellFs->rename) {
        shellWriteString(shell, "error: mv command not supported\r\n");
        return;
    }
    
    // 将相对路径解析为绝对路径
    char resolvedSource[512];
    char resolvedDest[512];
    shellResolvePath(argv[1], resolvedSource, sizeof(resolvedSource), shell);
    shellResolvePath(argv[2], resolvedDest, sizeof(resolvedDest), shell);
    
    if (shellFs->rename(resolvedSource, resolvedDest) != 0) {
        shellWriteString(shell, "error: failed to move ");
        shellWriteString(shell, argv[1]);
        shellWriteString(shell, " to ");
        shellWriteString(shell, argv[2]);
        shellWriteString(shell, "\r\n");
    } else {
        shellWriteString(shell, "moved ");
        shellWriteString(shell, argv[1]);
        shellWriteString(shell, " to ");
        shellWriteString(shell, argv[2]);
        shellWriteString(shell, "\r\n");
    }
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
mv, shellMV, move/rename file or directory);

/**
 * @brief 删除文件或目录 (shell 命令 rm)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellRM(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    if (argc < 2) {
        shellWriteString(shell, "usage: rm <file/directory> [file2] ...\r\n");
        return;
    }
    
    if (!shellFs->remove) {
        shellWriteString(shell, "error: rm command not supported\r\n");
        return;
    }
    
    for (int i = 1; i < argc; i++) {
        // 将相对路径解析为绝对路径
        char resolvedPath[512];
        shellResolvePath(argv[i], resolvedPath, sizeof(resolvedPath), shell);
        
        if (shellFs->remove(resolvedPath) != 0) {
            shellWriteString(shell, "error: failed to remove ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        } else {
            shellWriteString(shell, "removed ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        }
    }
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
rm, shellRM, remove file or directory);

/**
 * @brief 创建目录 (shell 命令 mkdir)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellMKDIR(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    if (argc < 2) {
        shellWriteString(shell, "usage: mkdir <directory> [directory2] ...\r\n");
        return;
    }
    
    if (!shellFs->mkdir) {
        shellWriteString(shell, "error: mkdir command not supported\r\n");
        return;
    }
    
    for (int i = 1; i < argc; i++) {
        // 将相对路径解析为绝对路径
        char resolvedPath[512];
        shellResolvePath(argv[i], resolvedPath, sizeof(resolvedPath), shell);
        
        if (shellFs->mkdir(resolvedPath) != 0) {
            shellWriteString(shell, "error: failed to create directory ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        } else {
            shellWriteString(shell, "created directory ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        }
    }
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
mkdir, shellMKDIR, create directory);

/**
 * @brief 删除目录 (shell 命令 rmdir)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellRMDIR(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    if (argc < 2) {
        shellWriteString(shell, "usage: rmdir <directory> [directory2] ...\r\n");
        return;
    }
    
    if (!shellFs->rmdir) {
        shellWriteString(shell, "error: rmdir command not supported\r\n");
        return;
    }
    
    for (int i = 1; i < argc; i++) {
        // 将相对路径解析为绝对路径
        char resolvedPath[512];
        shellResolvePath(argv[i], resolvedPath, sizeof(resolvedPath), shell);
        
        if (shellFs->rmdir(resolvedPath) != 0) {
            shellWriteString(shell, "error: failed to remove directory ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        } else {
            shellWriteString(shell, "removed directory ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        }
    }
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
rmdir, shellRMDIR, remove directory);

/**
 * @brief 显示文件内容 (shell 命令 cat)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellCAT(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    if (argc < 2) {
        shellWriteString(shell, "usage: cat <file> [file2] ...\r\n");
        return;
    }
    
    if (!shellFs->readfile) {
        shellWriteString(shell, "error: cat command not supported\r\n");
        return;
    }
    
    char *buffer = SHELL_MALLOC(SHELL_FS_LIST_FILE_BUFFER_MAX);
    SHELL_ASSERT(buffer, return);
    
    for (int i = 1; i < argc; i++) {
        // 将相对路径解析为绝对路径
        char resolvedPath[512];
        shellResolvePath(argv[i], resolvedPath, sizeof(resolvedPath), shell);
        
        size_t bytesRead = shellFs->readfile(resolvedPath, buffer, SHELL_FS_LIST_FILE_BUFFER_MAX - 1);
        if (bytesRead == 0) {
            shellWriteString(shell, "error: failed to read file ");
            shellWriteString(shell, argv[i]);
            shellWriteString(shell, "\r\n");
        } else {
            buffer[bytesRead] = '\0';  // Ensure null termination
            shellWriteString(shell, buffer);
            if (argc > 2 && i < argc - 1) {
                shellWriteString(shell, "\r\n--- ");
                shellWriteString(shell, argv[i + 1]);
                shellWriteString(shell, " ---\r\n");
            }
        }
    }
    
    SHELL_FREE(buffer);
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
cat, shellCAT, display file content);

/**
 * @brief 打印当前工作目录 (shell 命令 pwd)
 */
void shellPWD(void)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    shellWriteString(shell, shellFs->info.path);
    shellWriteString(shell, "\r\n");
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_FUNC)|SHELL_CMD_DISABLE_RETURN,
pwd, shellPWD, print working directory);

/**
 * @brief 显示文件系统空间占用 (shell 命令 df)
 *
 * 用法: df [path]
 */
void shellDF(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);

    const char *targetPath = NULL;
    if (argc >= 2 && argv[1] && argv[1][0] != '\0') {
        targetPath = argv[1];
    } else {
        targetPath = shellGetPath(shell);
    }

    // lsfs_statvfs 不识别 "/" 这种 VFS 根, 兜底到实际挂载点 /SD:/
    if (!targetPath || targetPath[0] == '\0' || strcmp(targetPath, "/") == 0) {
        targetPath = SHELL_FS_DEFAULT_CWD;
    }

    char resolvedPath[512];
    shellResolvePath(targetPath, resolvedPath, sizeof(resolvedPath), shell);

    struct lsfs_statvfs statvfs;
    memset(&statvfs, 0, sizeof(statvfs));
    int result = lsfs_statvfs(resolvedPath, &statvfs);
    if (result != 0) {
        char numStr[32];
        shellWriteString(shell, "error: lsfs_statvfs failed, rc=");
        snprintf(numStr, sizeof(numStr), "%d", result);
        shellWriteString(shell, numStr);
        shellWriteString(shell, "\r\n");
        return;
    }

    unsigned long long unitSize = (statvfs.f_frsize != 0) ? (unsigned long long)statvfs.f_frsize
                                                         : (unsigned long long)statvfs.f_bsize;
    unsigned long long totalBytes = unitSize * (unsigned long long)statvfs.f_blocks;
    unsigned long long freeBytes = unitSize * (unsigned long long)statvfs.f_bfree;
    unsigned long long usedBytes = (totalBytes >= freeBytes) ? (totalBytes - freeBytes) : 0ULL;

    char out[128];
    char totalStr[32];
    char usedStr[32];
    char freeStr[32];

    shellFormatBytes(totalStr, sizeof(totalStr), totalBytes);
    shellFormatBytes(usedStr, sizeof(usedStr), usedBytes);
    shellFormatBytes(freeStr, sizeof(freeStr), freeBytes);

    shellWriteString(shell, "path: ");
    shellWriteString(shell, resolvedPath);
    shellWriteString(shell, "\r\n");

    snprintf(out, sizeof(out), "total: %s\r\n", totalStr);
    shellWriteString(shell, out);
    snprintf(out, sizeof(out), "used : %s\r\n", usedStr);
    shellWriteString(shell, out);
    snprintf(out, sizeof(out), "free : %s\r\n", freeStr);
    shellWriteString(shell, out);
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
df, shellDF, show filesystem total/used/free);

static void shellFormatBytes(char *out, size_t outSize, unsigned long long bytes)
{
    if (!out || outSize == 0) {
        return;
    }

    static const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    const unsigned long long base = 1024ULL;
    unsigned long long value = bytes;
    unsigned long long remainder = 0ULL;
    size_t unitIndex = 0;

    while (value >= base && unitIndex + 1 < (sizeof(units) / sizeof(units[0]))) {
        remainder = value % base;
        value /= base;
        unitIndex++;
    }

    if (unitIndex == 0) {
        snprintf(out, outSize, "%llu %s", bytes, units[0]);
        return;
    }

    unsigned long long decimal = (remainder * 10ULL) / base;
    if (decimal > 9ULL) {
        decimal = 9ULL;
    }
    snprintf(out, outSize, "%llu.%llu %s", value, decimal, units[unitIndex]);
}

/**
 * @brief 复制文件或目录 (shell 命令 cp)
 *
 * @param argc 参数个数
 * @param argv 参数数组
 */
void shellCP(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);
    
    bool recursive = false;
    bool verbose = false;
    int sourceIndex = 1;
    
    if (argc < 3) {
        shellWriteString(shell, "usage: cp [-r] [-v] <source> <destination>\r\n");
        shellWriteString(shell, "  -r  copy directories recursively\r\n");
        shellWriteString(shell, "  -v  verbose output\r\n");
        return;
    }
    
    // 解析选项
    for (int i = 1; i < argc - 2; i++) {
        if (argv[i][0] == '-') {
            for (int j = 1; argv[i][j] != '\0'; j++) {
                switch (argv[i][j]) {
                    case 'r':
                    case 'R':
                        recursive = true;
                        break;
                    case 'v':
                        verbose = true;
                        break;
                    default:
                        shellWriteString(shell, "cp: invalid option -- '");
                        shellWriteString(shell, &argv[i][j]);
                        shellWriteString(shell, "'\r\n");
                        return;
                }
            }
            sourceIndex++;
        } else {
            break;
        }
    }
    
    if (argc - sourceIndex < 2) {
        shellWriteString(shell, "usage: cp [-r] [-v] <source> <destination>\r\n");
        return;
    }
    
    char *source = argv[sourceIndex];
    char *destination = argv[sourceIndex + 1];
    
    // 将相对路径解析为绝对路径
    char resolvedSource[512];
    char resolvedDest[512];
    shellResolvePath(source, resolvedSource, sizeof(resolvedSource), shell);
    shellResolvePath(destination, resolvedDest, sizeof(resolvedDest), shell);
    
    if (shellCopyFile(resolvedSource, resolvedDest, recursive, verbose, shell) == 0) {
        if (verbose) {
            shellWriteString(shell, "copied '");
            shellWriteString(shell, source);
            shellWriteString(shell, "' to '");
            shellWriteString(shell, destination);
            shellWriteString(shell, "'\r\n");
        }
    } else {
        shellWriteString(shell, "cp: failed to copy '");
        shellWriteString(shell, source);
        shellWriteString(shell, "' to '");
        shellWriteString(shell, destination);
        shellWriteString(shell, "'\r\n");
    }
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN)|SHELL_CMD_DISABLE_RETURN,
cp, shellCP, copy files or directories);

/**
 * @brief 将路径解析为绝对路径
 *
 * @param inputPath  输入路径 (相对或绝对)
 * @param outputPath 解析结果写入的缓冲区
 * @param outputSize outputPath 大小
 * @param shell      shell 对象, 用于获取当前工作目录
 */
static void shellResolvePath(const char *inputPath, char *outputPath, size_t outputSize, Shell *shell)
{
    if (!inputPath || !outputPath || outputSize == 0) {
        if (outputPath && outputSize > 0) {
            outputPath[0] = '\0';
        }

        return;
    }

    // 以 '/' 开头视为绝对路径, 直接拷贝 (后面统一规范化)
    if (inputPath[0] == '/') {
        strncpy(outputPath, inputPath, outputSize - 1);
        outputPath[outputSize - 1] = '\0';
        shellNormalizePath(outputPath);
        return;
    }

    // 获取当前工作目录
    char *currentDir = NULL;
    if (shell) {
        ShellFs *shellFs = shellFsGetOrInit(shell);
        if (shellFs && shellFs->info.path) {
            currentDir = shellFs->info.path;
        }
    }

    // 兜底到 /SD:/
    if (!currentDir || strlen(currentDir) == 0) {
        currentDir = "/SD:/";
    }

    // printf("shellResolvePath: currentDir='%s', inputPath='%s'\n", currentDir, inputPath);

    // 拼接绝对路径
    if (strcmp(currentDir, "/") == 0) {
        snprintf(outputPath, outputSize, "/%s", inputPath);
    } else {
        // 判断 currentDir 是否已以 '/' 结尾, 避免拼出 "//"
        size_t currentLen = strlen(currentDir);
        if (currentLen > 0 && currentDir[currentLen - 1] == '/') {
            snprintf(outputPath, outputSize, "%s%s", currentDir, inputPath);
        } else {
            snprintf(outputPath, outputSize, "%s/%s", currentDir, inputPath);
        }
    }

    // printf("shellResolvePath: relative path '%s' -> '%s'\n", inputPath, outputPath);
    shellNormalizePath(outputPath);
}

/**
 * @brief 规范化路径 (就地修改)
 *
 * 底层 VFS (如 FatFS) 不认识 "./", "../", "//" 等 POSIX 段, 所以 shell 层在
 * 路径解析后走一次此函数消除:
 *   - "//"  → "/"
 *   - "/./" → "/"   (以及结尾 "/.")
 *   - "/../" → 回退一个段 (无父级时丢弃)
 *   - 结尾遗留驱动前缀如 "/SD:" 自动补回 "/SD:/" (FatFS 需要)
 */
static void shellNormalizePath(char *path)
{
    if (!path || !*path) return;

    bool absolute = (path[0] == '/');

    // 工作副本, 原地分词
    char work[512];
    strncpy(work, path, sizeof(work) - 1);
    work[sizeof(work) - 1] = '\0';

    // 分词并解析 "." / ".."
    const char *segs[32];
    size_t seglen[32];
    int depth = 0;

    char *p = work + (absolute ? 1 : 0);
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - start);

        if (len == 1 && start[0] == '.') continue;               // 跳过 "."
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (depth > 0) depth--;                              // 回退一层
            continue;
        }
        if (depth < 32) {
            segs[depth] = start;
            seglen[depth] = len;
            depth++;
        }
    }

    // 重建
    char out[512];
    size_t olen = 0;
    if (absolute) out[olen++] = '/';
    for (int i = 0; i < depth; i++) {
        if (i > 0 && olen < sizeof(out) - 1) out[olen++] = '/';
        if (olen + seglen[i] >= sizeof(out)) break;
        memcpy(out + olen, segs[i], seglen[i]);
        olen += seglen[i];
    }
    out[olen] = '\0';

    // 驱动前缀形式 "/SD:" 自动补 "/" (FatFS 挂载点需要)
    if (olen > 0 && out[olen - 1] == ':' && olen < sizeof(out) - 1) {
        out[olen++] = '/';
        out[olen] = '\0';
    }

    // 全部退化为空时回到 "/"
    if (out[0] == '\0') {
        out[0] = '/';
        out[1] = '\0';
    }

    // 规范化后长度 ≤ 原长, 直接拷回 (调用方 buffer ≥ 512, out 也 ≤ 512)
    strcpy(path, out);
}

/**
 * @brief 复制单个文件
 *
 * @param source      源文件路径
 * @param destination 目标文件路径
 * @param shell       shell 对象, 用于输出错误信息
 * @return 0 成功, -1 失败
 */
static int shellCopyFileSimple(const char *source, const char *destination, Shell *shell)
{
    FILE *src, *dst;
    char buffer[1024];
    size_t bytesRead, bytesWritten;
    struct stat srcStat;
    
    // 检查源文件是否存在并获取元信息
    if (stat(source, &srcStat) != 0) {
        shellWriteString(shell, "cp: cannot stat '");
        shellWriteString(shell, source);
        shellWriteString(shell, "': No such file or directory\r\n");
        return -1;
    }
    
    // 调试: 输出源文件大小
    char sizeStr[32];
    snprintf(sizeStr, sizeof(sizeStr), "%ld", (long)srcStat.st_size);
    shellWriteString(shell, "cp: copying file of size ");
    shellWriteString(shell, sizeStr);
    shellWriteString(shell, " bytes\r\n");

    // 未加 -r 时不复制目录
    if (S_ISDIR(srcStat.st_mode)) {
        shellWriteString(shell, "cp: omitting directory '");
        shellWriteString(shell, source);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // 打开源文件
    src = fopen(source, "rb");
    if (!src) {
        shellWriteString(shell, "cp: cannot open '");
        shellWriteString(shell, source);
        shellWriteString(shell, "' for reading\r\n");
        return -1;
    }
    
    // 打开目标文件
    dst = fopen(destination, "wb");
    if (!dst) {
        fclose(src);
        shellWriteString(shell, "cp: cannot create '");
        shellWriteString(shell, destination);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // 分块拷贝文件内容
    size_t totalBytes = 0;
    while ((bytesRead = fread(buffer, 1, sizeof(buffer), src)) > 0) {
        bytesWritten = fwrite(buffer, 1, bytesRead, dst);
        if (bytesWritten != bytesRead) {
            fclose(src);
            fclose(dst);
            shellWriteString(shell, "cp: write error - read ");
            char numStr[32];
            snprintf(numStr, sizeof(numStr), "%zu", bytesRead);
            shellWriteString(shell, numStr);
            shellWriteString(shell, " bytes, wrote ");
            snprintf(numStr, sizeof(numStr), "%zu", bytesWritten);
            shellWriteString(shell, numStr);
            shellWriteString(shell, " bytes\r\n");
            return -1;
        }
        totalBytes += bytesWritten;
        
        // 每次写入后立即 flush, 保证数据落盘
        if (fflush(dst) != 0) {
            fclose(src);
            fclose(dst);
            shellWriteString(shell, "cp: flush error\r\n");
            return -1;
        }
    }
    
    // 检查是否有读错误
    if (ferror(src)) {
        fclose(src);
        fclose(dst);
        shellWriteString(shell, "cp: read error\r\n");
        return -1;
    }
    
    fclose(src);
    fclose(dst);
    
    // 调试: 输出累计拷贝字节数
    char totalStr[32];
    snprintf(totalStr, sizeof(totalStr), "%zu", totalBytes);
    shellWriteString(shell, "cp: successfully copied ");
    shellWriteString(shell, totalStr);
    shellWriteString(shell, " bytes\r\n");
    
    return 0;
}

/**
 * @brief 递归复制目录
 *
 * @param source      源目录路径
 * @param destination 目标目录路径
 * @param verbose     是否输出详细信息
 * @param shell       shell 对象, 用于输出错误信息
 * @return 0 成功, -1 失败
 */
static int shellCopyDirectory(const char *source, const char *destination, bool verbose, Shell *shell)
{
    DIR *dp;
    struct dirent *entry;
    struct stat srcStat;
    char srcPath[512], dstPath[512];
    
    // 检查源路径是否为目录
    if (stat(source, &srcStat) != 0 || !S_ISDIR(srcStat.st_mode)) {
        return -1;
    }

    // 创建目标目录
    if (mkdir(destination, srcStat.st_mode & 0777) != 0 && errno != EEXIST) {
        shellWriteString(shell, "cp: cannot create directory '");
        shellWriteString(shell, destination);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // 打开源目录
    dp = opendir(source);
    if (!dp) {
        shellWriteString(shell, "cp: cannot open directory '");
        shellWriteString(shell, source);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // 遍历目录项
    while ((entry = readdir(dp)) != NULL) {
        // 跳过 . 和 ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        // 拼接源 / 目标完整路径
        snprintf(srcPath, sizeof(srcPath), "%s/%s", source, entry->d_name);
        snprintf(dstPath, sizeof(dstPath), "%s/%s", destination, entry->d_name);
        
        if (shellCopyFile(srcPath, dstPath, true, verbose, shell) != 0) {
            closedir(dp);
            return -1;
        }
    }
    
    closedir(dp);
    return 0;
}

/**
 * @brief 带选项的通用复制入口 (文件或目录)
 *
 * @param source      源路径
 * @param destination 目标路径
 * @param recursive   是否递归复制目录
 * @param verbose     是否输出详细信息
 * @param shell       shell 对象, 用于输出错误信息
 * @return 0 成功, -1 失败
 */
static int shellCopyFile(const char *source, const char *destination, bool recursive, bool verbose, Shell *shell)
{
    struct stat srcStat, dstStat;
    char finalDest[512];
    
    // 检查源路径是否存在
    if (stat(source, &srcStat) != 0) {
        shellWriteString(shell, "cp: cannot stat '");
        shellWriteString(shell, source);
        shellWriteString(shell, "': No such file or directory\r\n");
        return -1;
    }
    
    // 计算最终目标路径: destination 是目录时拼接源文件名
    if (stat(destination, &dstStat) == 0 && S_ISDIR(dstStat.st_mode)) {
        const char *filename = strrchr(source, '/');
        if (filename) {
            filename++; // 跳过 '/'
        } else {
            filename = source;
        }
        snprintf(finalDest, sizeof(finalDest), "%s/%s", destination, filename);
    } else {
        strncpy(finalDest, destination, sizeof(finalDest) - 1);
        finalDest[sizeof(finalDest) - 1] = '\0';
    }
    
    if (verbose) {
        shellWriteString(shell, "'");
        shellWriteString(shell, source);
        shellWriteString(shell, "' -> '");
        shellWriteString(shell, finalDest);
        shellWriteString(shell, "'\r\n");
    }
    
    if (S_ISDIR(srcStat.st_mode)) {
        if (!recursive) {
            shellWriteString(shell, "cp: omitting directory '");
            shellWriteString(shell, source);
            shellWriteString(shell, "'\r\n");
            return -1;
        }
        return shellCopyDirectory(source, finalDest, verbose, shell);
    } else {
        return shellCopyFileSimple(source, finalDest, shell);
    }
}

/* =====================================================================
 * scanpen 平台文件系统操作适配 (posix 封装)
 * ===================================================================== */

/**
 * @brief 获取当前工作目录
 *
 * @param buffer 存放路径的缓冲区
 * @param size   缓冲区大小
 * @return 写入的字符串长度
 */
static size_t scanpenGetCwd(char *buffer, size_t size)
{
    if (getcwd(buffer, size) != NULL) {
        return strlen(buffer);
    }
    // getcwd 失败则兜底到根目录
    strncpy(buffer, "/", size - 1);
    buffer[size - 1] = '\0';
    return strlen(buffer);
}

/**
 * @brief 切换工作目录
 *
 * @param path 目标目录
 * @return 0 成功, 非 0 失败
 */
static size_t scanpenChdir(char *path)
{
    return chdir(path);
}

// 终端显示用的 ANSI 颜色码
#define ANSI_COLOR_RESET   "\033[0m"
#define ANSI_COLOR_BLUE    "\033[34m"     // 目录
#define ANSI_COLOR_GREEN   "\033[32m"     // 可执行文件
#define ANSI_COLOR_CYAN    "\033[36m"     // 符号链接
#define ANSI_COLOR_WHITE   "\033[37m"     // 普通文件
#define ANSI_COLOR_YELLOW  "\033[33m"     // 设备文件

/**
 * @brief 列目录内容并按选项格式化输出 (内部实现)
 *
 * @param dir        目录路径
 * @param buffer     输出缓冲区
 * @param maxLen     缓冲区大小
 * @param showAll    是否显示隐藏文件 (对应 -a)
 * @param longFormat 是否输出详细信息 (对应 -l)
 * @return 写入的字节数
 */
static size_t scanpenListdirEx(char *dir, char *buffer, size_t maxLen, bool showAll, bool longFormat)
{
    DIR *dp = NULL;
    struct dirent *entry;
    struct stat statbuf;
    char fullPath[512];
    size_t offset = 0;
    int entryCount = 0;
    
    // 入参校验
    if (!buffer || maxLen == 0) {
        return 0;
    }

    // printf("[%s %d] dir=%s, maxLen=%zu, showAll=%d, longFormat=%d\n",
    //        __func__, __LINE__, dir ? dir : "NULL", maxLen, showAll, longFormat);

    // dir 为空视为根
    if (!dir || strlen(dir) == 0) {
        dir = "/";
    }

    // 根目录特殊处理: 先尝试 opendir("/"), 失败则枚举 kKnownMounts 中可访问的项
    if (strcmp(dir, "/") == 0) {
        dp = opendir("/");
        if (!dp) {
            int mountCount = 0;
            for (int i = 0; kKnownMounts[i] != NULL && offset < maxLen - 128; i++) {
                DIR *mp = opendir(kKnownMounts[i]);
                if (!mp) continue;
                closedir(mp);
                mountCount++;

                // 去掉结尾 '/' 再加上 '/' 后缀作为目录标记 (简洁格式与长格式差异)
                char nameBuf[48];
                strncpy(nameBuf, kKnownMounts[i], sizeof(nameBuf) - 1);
                nameBuf[sizeof(nameBuf) - 1] = '\0';
                size_t n = strlen(nameBuf);
                if (n > 0 && nameBuf[n - 1] == '/') nameBuf[n - 1] = '\0';

                int written;
                if (longFormat) {
                    written = snprintf(buffer + offset, maxLen - offset,
                                       "d---------   -        - -            %s%s/%s\r\n",
                                       ANSI_COLOR_BLUE, nameBuf, ANSI_COLOR_RESET);
                } else {
                    written = snprintf(buffer + offset, maxLen - offset,
                                       "%s%s/%s  ",
                                       ANSI_COLOR_BLUE, nameBuf, ANSI_COLOR_RESET);
                }
                if (written > 0 && (size_t)written < maxLen - offset) offset += written;
            }
            if (!longFormat && offset > 0 && offset < maxLen - 2) {
                buffer[offset++] = '\r';
                buffer[offset++] = '\n';
            }
            if (mountCount == 0 && maxLen - offset > 32) {
                offset += snprintf(buffer + offset, maxLen - offset,
                                   "(no mounts)\r\n");
            }
            return offset;
        }
        // opendir("/") 成功则走下面通用路径 (dp 已打开, 跳过再次 open)
    }
    
    if (dp == NULL) dp = opendir(dir);
    if (dp == NULL) {
        if (offset < maxLen - 100) {
            int written = snprintf(buffer + offset, maxLen - offset,
                                 "ls: cannot open '%s' (errno %d)\r\n",
                                 dir ? dir : "NULL", errno);
            if (written > 0 && written < (maxLen - offset)) {
                offset += written;
            }
        }
        return offset;
    }
    
    while ((entry = readdir(dp)) != NULL && offset < maxLen - 200) {
        entryCount++;
        
        // 非 showAll 时跳过以 '.' 开头的隐藏项 (保留 . 与 .. 方便 -a)
        if (!showAll && entry->d_name[0] == '.' && strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
            continue;
        }

        // 拼接完整路径用于 stat
        if (strcmp(dir, "/") == 0) {
            snprintf(fullPath, sizeof(fullPath), "/%s", entry->d_name);
        } else {
            snprintf(fullPath, sizeof(fullPath), "%s/%s", dir, entry->d_name);
        }
        
        if (stat(fullPath, &statbuf) == 0) {
            if (longFormat) {
                // 详细格式 (-l)
                char permissions[11];
                char timeStr[20];
                struct tm *timeinfo;

                // 构造权限串 drwxrwxrwx
                permissions[0] = S_ISDIR(statbuf.st_mode) ? 'd' :
                                S_ISLNK(statbuf.st_mode) ? 'l' : '-';
                permissions[1] = (statbuf.st_mode & S_IRUSR) ? 'r' : '-';
                permissions[2] = (statbuf.st_mode & S_IWUSR) ? 'w' : '-';
                permissions[3] = (statbuf.st_mode & S_IXUSR) ? 'x' : '-';
                permissions[4] = (statbuf.st_mode & S_IRGRP) ? 'r' : '-';
                permissions[5] = (statbuf.st_mode & S_IWGRP) ? 'w' : '-';
                permissions[6] = (statbuf.st_mode & S_IXGRP) ? 'x' : '-';
                permissions[7] = (statbuf.st_mode & S_IROTH) ? 'r' : '-';
                permissions[8] = (statbuf.st_mode & S_IWOTH) ? 'w' : '-';
                permissions[9] = (statbuf.st_mode & S_IXOTH) ? 'x' : '-';
                permissions[10] = '\0';
                
                // 格式化修改时间
                timeinfo = localtime(&statbuf.st_mtime);
                strftime(timeStr, sizeof(timeStr), "%b %d %H:%M", timeinfo);

                // 根据类型挑选颜色
                const char *color = ANSI_COLOR_WHITE;
                const char *suffix = "";
                
                if (S_ISDIR(statbuf.st_mode)) {
                    color = ANSI_COLOR_BLUE;
                    suffix = "/";
                } else if (statbuf.st_mode & S_IXUSR) {
                    color = ANSI_COLOR_GREEN;
                } else if (S_ISLNK(statbuf.st_mode)) {
                    color = ANSI_COLOR_CYAN;
                }
                
                int written = snprintf(buffer + offset, maxLen - offset, 
                                     "%s %3ld %8ld %s %s%s%s%s\r\n",
                                     permissions,
                                     (long)statbuf.st_nlink,
                                     (long)statbuf.st_size,
                                     timeStr,
                                     color,
                                     entry->d_name,
                                     suffix,
                                     ANSI_COLOR_RESET);
                
                if (written > 0 && written < (maxLen - offset)) {
                    offset += written;
                }
            } else {
                // 简洁格式
                const char *color = ANSI_COLOR_WHITE;
                const char *suffix = "";
                
                if (S_ISDIR(statbuf.st_mode)) {
                    color = ANSI_COLOR_BLUE;
                    suffix = "/";
                } else if (statbuf.st_mode & S_IXUSR) {
                    color = ANSI_COLOR_GREEN;
                } else if (S_ISLNK(statbuf.st_mode)) {
                    color = ANSI_COLOR_CYAN;
                }
                
                int written = snprintf(buffer + offset, maxLen - offset, 
                                     "%s%s%s%s  ",
                                     color,
                                     entry->d_name,
                                     suffix,
                                     ANSI_COLOR_RESET);
                
                if (written > 0 && written < (maxLen - offset)) {
                    offset += written;
                }
            }
        } else {
            // stat 失败时仍列出条目名
            int written = snprintf(buffer + offset, maxLen - offset,
                                 "? %8s %s\r\n",
                                 "       ?", entry->d_name);
            if (written > 0 && written < (maxLen - offset)) {
                offset += written;
            }
        }
    }
    
    // 简洁格式末尾补换行
    if (!longFormat && offset > 0 && offset < maxLen - 2) {
        buffer[offset++] = '\r';
        buffer[offset++] = '\n';
    }

    closedir(dp);

    // 空目录时给一个简短提示, 其它情况直接返回
    if (offset == 0 && maxLen > 64) {
        int written = snprintf(buffer + offset, maxLen - offset,
                             "(empty)\r\n");
        if (written > 0 && written < (maxLen - offset)) {
            offset += written;
        }
    }
    (void)entryCount;

    return offset;
}

/**
 * @brief 列目录内容 (兼容包装, 不带选项)
 *
 * @param dir    目录路径
 * @param buffer 输出缓冲区
 * @param maxLen 缓冲区大小
 * @return 写入的字节数
 */
static size_t scanpenListdir(char *dir, char *buffer, size_t maxLen)
{
    // 以默认参数 (不显示隐藏项, 简洁格式) 调用扩展版
    return scanpenListdirEx(dir, buffer, maxLen, false, false);
}

/**
 * @brief 删除文件或目录
 *
 * @param path 路径
 * @return 0 成功, 非 0 失败
 */
static int scanpenRemove(const char *path)
{
    struct stat statbuf;
    
    if (stat(path, &statbuf) != 0) {
        return -1;
    }
    
    return unlink(path);
}

/**
 * @brief 重命名 / 移动文件或目录
 *
 * @param oldpath 原路径
 * @param newpath 目标路径
 * @return 0 成功, 非 0 失败
 */
static int scanpenRename(const char *oldpath, const char *newpath)
{
    return rename(oldpath, newpath);
}

/**
 * @brief 创建目录
 *
 * @param path 目录路径
 * @return 0 成功, 非 0 失败
 */
static int scanpenMkdir(const char *path)
{
    return mkdir(path, 0755);
}

/**
 * @brief 删除空目录
 *
 * @param path 目录路径
 * @return 0 成功, 非 0 失败
 */
static int scanpenRmdir(const char *path)
{
    // 嵌入式环境下简化实现: 用 unlink 移除 (scanpen 项目的 FS 限制)
    return unlink(path);
}

/**
 * @brief 读取文件内容
 *
 * @param path   文件路径
 * @param buffer 输出缓冲区
 * @param maxLen 缓冲区大小
 * @return 实际读取字节数
 */
static size_t scanpenReadfile(const char *path, char *buffer, size_t maxLen)
{
    FILE *fp;
    size_t bytesRead = 0;
    
    fp = fopen(path, "r");
    if (fp == NULL) {
        return 0;
    }
    
    bytesRead = fread(buffer, 1, maxLen, fp);
    fclose(fp);
    
    return bytesRead;
}

/**
 * @brief 绑定 scanpen 平台的文件系统操作函数指针 (内部辅助)
 *
 * 被 shellFsInit() 调用。独立出一个函数方便测试或未来的替代移植复用。
 */
static void scanpenFsOpsInit(ShellFs *shellFs)
{
    shellFs->getcwd   = scanpenGetCwd;
    shellFs->chdir    = scanpenChdir;
    shellFs->listdir  = scanpenListdir;
    shellFs->remove   = scanpenRemove;
    shellFs->rename   = scanpenRename;
    shellFs->mkdir    = scanpenMkdir;
    shellFs->rmdir    = scanpenRmdir;
    shellFs->readfile = scanpenReadfile;
}

/**
 * @brief 初始化 shell 文件系统支持 (唯一对外入口)
 *
 * 内部绑定 scanpen 平台适配层, 并从 getcwd() 读取初始工作目录。
 * 调用方需保证 pathBuffer 已预分配, 且生命周期覆盖 shellFs 的使用期。
 */
void shellFsInit(ShellFs *shellFs, char *pathBuffer, size_t pathLen)
{
    scanpenFsOpsInit(shellFs);
    shellFs->info.path = pathBuffer;
    shellFs->info.pathLen = pathLen;
    if (shellFs->getcwd) {
        shellFs->getcwd(shellFs->info.path, pathLen);
    }
}

/**
 * @brief 向后兼容别名 —— 仅设置平台 ops 指针。
 *
 * 新代码请使用 shellFsInit() 一次性完成 ops + path 初始化。
 */
void scanpenFsInit(ShellFs *shellFs)
{
    scanpenFsOpsInit(shellFs);
}