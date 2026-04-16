/**
 * @file shell_fs.c
 * @author Letter (nevermindzzt@gmail.com)
 * @brief shell file system support implementation
 * @version 0.1
 * @date 2020-07-22
 * 
 * @copyright (c) 2020 Letter
 * 
 */
#include "shell_fs.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdbool.h>
#include <time.h>
#include "dirent.h"
#include "sysheap.h"

// Forward declarations
static size_t scanpenListdirEx(char *dir, char *buffer, size_t maxLen, bool showAll, bool longFormat);
static int shellCopyFile(const char *source, const char *destination, bool recursive, bool verbose, Shell *shell);
static void shellResolvePath(const char *inputPath, char *outputPath, size_t outputSize, Shell *shell);

/**
 * @brief Get or lazily initialize the shell FS companion
 *
 * shellGetCurrent() only works inside command execution context (isActive == 1),
 * so we cannot register the FS companion during platform init. Instead, we
 * lazily initialize it on first command use.
 *
 * @param shell current shell instance
 * @return ShellFs* shell file system object, or NULL on failure
 */
static ShellFs *shellFsGetOrInit(Shell *shell)
{
    ShellFs *shellFs = shellCompanionGet(shell, SHELL_COMPANION_ID_FS);
    if (shellFs) {
        return shellFs;
    }

    shellFs = psram_malloc(sizeof(ShellFs));
    if (!shellFs) {
        return NULL;
    }
    memset(shellFs, 0, sizeof(ShellFs));

    char *pathBuffer = psram_malloc(1024);
    if (!pathBuffer) {
        psram_free(shellFs);
        return NULL;
    }
    memset(pathBuffer, 0, 1024);
    snprintf(pathBuffer, 1024, "/");

    shellFsInit(shellFs, pathBuffer, 1024);
    shellSetPath(shell, pathBuffer);
    shellCompanionAdd(shell, SHELL_COMPANION_ID_FS, shellFs);

    return shellFs;
}

/**
 * @brief Change current directory (shell command)
 * 
 * @param dir directory path
 */
void shellCD(char *dir)
{
    Shell *shell = shellGetCurrent();
    ShellFs *shellFs = shellFsGetOrInit(shell);
    SHELL_ASSERT(shellFs, return);

    if (!dir || strlen(dir) == 0) {
        // Show current directory if no argument
        shellWriteString(shell, shellFs->info.path);
        shellWriteString(shell, "\r\n");
        return;
    }
    
    // Resolve path to absolute path
    char resolvedPath[512];
    shellResolvePath(dir, resolvedPath, sizeof(resolvedPath), shell);
    
    if (shellFs->chdir(resolvedPath) != 0)
    {
        shellWriteString(shell, "error: ");
        shellWriteString(shell, dir);
        shellWriteString(shell, " is not a directory\r\n");
    }
    shellFs->getcwd(shellFs->info.path, shellFs->info.pathLen);
}
SHELL_EXPORT_CMD(
SHELL_CMD_PERMISSION(0)|SHELL_CMD_TYPE(SHELL_TYPE_CMD_FUNC)|SHELL_CMD_DISABLE_RETURN,
cd, shellCD, change directory);

/**
 * @brief List files (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
        printf("Error: shellFs init failed\n");
        return;
    }

    if (!shellFs->listdir) {
        shellWriteString(shell, "Error: listdir function not available\r\n");
        return;
    }
    
    // Parse arguments
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            // Parse options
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
            // This is a path argument
            targetPath = argv[i];
        }
    }
    
    // Use current path if no path specified
    if (!targetPath) {
        targetPath = shellGetPath(shell);
        if (!targetPath) {
            targetPath = "/";  // fallback to root
        }
    }
    
    // Resolve path to absolute path
    char resolvedPath[512];
    shellResolvePath(targetPath, resolvedPath, sizeof(resolvedPath), shell);
    
    buffer = SHELL_MALLOC(SHELL_FS_LIST_FILE_BUFFER_MAX);
    if (!buffer) {
        shellWriteString(shell, "Error: failed to allocate memory\r\n");
        return;
    }
    
    // Clear buffer to ensure clean state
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
 * @brief Move/rename file or directory (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
    
    // Resolve paths to absolute paths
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
 * @brief Remove file or directory (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
        // Resolve path to absolute path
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
 * @brief Create directory (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
        // Resolve path to absolute path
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
 * @brief Remove directory (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
        // Resolve path to absolute path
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
 * @brief Display file content (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
        // Resolve path to absolute path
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
 * @brief Print working directory (shell command)
 * 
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
 * @brief Copy file or directory (shell command)
 * 
 * @param argc argument count
 * @param argv argument vector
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
    
    // Parse options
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
    
    // Resolve paths to absolute paths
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
 * @brief Resolve relative path to absolute path
 * 
 * @param inputPath input path (relative or absolute)
 * @param outputPath output buffer for resolved path
 * @param outputSize size of output buffer
 * @param shell shell object to get current directory
 */
static void shellResolvePath(const char *inputPath, char *outputPath, size_t outputSize, Shell *shell)
{
    if (!inputPath || !outputPath || outputSize == 0) {
        if (outputPath && outputSize > 0) {
            outputPath[0] = '\0';
        }

        return;
    }
    
    // If path starts with '/', it's already absolute
    if (inputPath[0] == '/') {
        strncpy(outputPath, inputPath, outputSize - 1);
        outputPath[outputSize - 1] = '\0';
        return;
    }
    
    // Get current working directory
    char *currentDir = NULL;
    if (shell) {
        ShellFs *shellFs = shellCompanionGet(shell, SHELL_COMPANION_ID_FS);
        if (shellFs && shellFs->info.path) {
            currentDir = shellFs->info.path;
        }
    }
    
    // Fallback to /SD:/ if no current directory
    if (!currentDir || strlen(currentDir) == 0) {
        currentDir = "/SD:/";
    }
    
    // printf("shellResolvePath: currentDir='%s', inputPath='%s'\n", currentDir, inputPath);
    
    // Build absolute path
    if (strcmp(currentDir, "/") == 0) {
        snprintf(outputPath, outputSize, "/%s", inputPath);
    } else {
        // Check if current directory ends with '/'
        size_t currentLen = strlen(currentDir);
        if (currentLen > 0 && currentDir[currentLen - 1] == '/') {
            // Current dir already ends with '/', just append
            snprintf(outputPath, outputSize, "%s%s", currentDir, inputPath);
        } else {
            // Add '/' between current dir and input path
            snprintf(outputPath, outputSize, "%s/%s", currentDir, inputPath);
        }
    }
    
    // printf("shellResolvePath: relative path '%s' -> '%s'\n", inputPath, outputPath);
}

/**
 * @brief Copy a single file
 * 
 * @param source source file path
 * @param destination destination file path
 * @param shell shell object for output
 * @return int 0 on success, -1 on error
 */
static int shellCopyFileSimple(const char *source, const char *destination, Shell *shell)
{
    FILE *src, *dst;
    char buffer[1024];
    size_t bytesRead, bytesWritten;
    struct stat srcStat;
    
    // Check if source file exists and get its info
    if (stat(source, &srcStat) != 0) {
        shellWriteString(shell, "cp: cannot stat '");
        shellWriteString(shell, source);
        shellWriteString(shell, "': No such file or directory\r\n");
        return -1;
    }
    
    // Debug: show file size
    char sizeStr[32];
    snprintf(sizeStr, sizeof(sizeStr), "%ld", (long)srcStat.st_size);
    shellWriteString(shell, "cp: copying file of size ");
    shellWriteString(shell, sizeStr);
    shellWriteString(shell, " bytes\r\n");
    
    // Don't copy directories without -r flag
    if (S_ISDIR(srcStat.st_mode)) {
        shellWriteString(shell, "cp: omitting directory '");
        shellWriteString(shell, source);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // Open source file
    src = fopen(source, "rb");
    if (!src) {
        shellWriteString(shell, "cp: cannot open '");
        shellWriteString(shell, source);
        shellWriteString(shell, "' for reading\r\n");
        return -1;
    }
    
    // Open destination file
    dst = fopen(destination, "wb");
    if (!dst) {
        fclose(src);
        shellWriteString(shell, "cp: cannot create '");
        shellWriteString(shell, destination);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // Copy file contents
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
        
        // Flush after each write to ensure data is written
        if (fflush(dst) != 0) {
            fclose(src);
            fclose(dst);
            shellWriteString(shell, "cp: flush error\r\n");
            return -1;
        }
    }
    
    // Check for read errors
    if (ferror(src)) {
        fclose(src);
        fclose(dst);
        shellWriteString(shell, "cp: read error\r\n");
        return -1;
    }
    
    fclose(src);
    fclose(dst);
    
    // Debug: show total bytes copied
    char totalStr[32];
    snprintf(totalStr, sizeof(totalStr), "%zu", totalBytes);
    shellWriteString(shell, "cp: successfully copied ");
    shellWriteString(shell, totalStr);
    shellWriteString(shell, " bytes\r\n");
    
    return 0;
}

/**
 * @brief Copy directory recursively
 * 
 * @param source source directory path
 * @param destination destination directory path
 * @param verbose verbose output
 * @param shell shell object for output
 * @return int 0 on success, -1 on error
 */
static int shellCopyDirectory(const char *source, const char *destination, bool verbose, Shell *shell)
{
    DIR *dp;
    struct dirent *entry;
    struct stat srcStat;
    char srcPath[512], dstPath[512];
    
    // Check if source is a directory
    if (stat(source, &srcStat) != 0 || !S_ISDIR(srcStat.st_mode)) {
        return -1;
    }
    
    // Create destination directory
    if (mkdir(destination, srcStat.st_mode & 0777) != 0 && errno != EEXIST) {
        shellWriteString(shell, "cp: cannot create directory '");
        shellWriteString(shell, destination);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // Open source directory
    dp = opendir(source);
    if (!dp) {
        shellWriteString(shell, "cp: cannot open directory '");
        shellWriteString(shell, source);
        shellWriteString(shell, "'\r\n");
        return -1;
    }
    
    // Copy each entry
    while ((entry = readdir(dp)) != NULL) {
        // Skip . and ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        
        // Build full paths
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
 * @brief Copy file or directory with options
 * 
 * @param source source path
 * @param destination destination path
 * @param recursive copy directories recursively
 * @param verbose verbose output
 * @param shell shell object for output
 * @return int 0 on success, -1 on error
 */
static int shellCopyFile(const char *source, const char *destination, bool recursive, bool verbose, Shell *shell)
{
    struct stat srcStat, dstStat;
    char finalDest[512];
    
    // Check if source exists
    if (stat(source, &srcStat) != 0) {
        shellWriteString(shell, "cp: cannot stat '");
        shellWriteString(shell, source);
        shellWriteString(shell, "': No such file or directory\r\n");
        return -1;
    }
    
    // Determine final destination path
    if (stat(destination, &dstStat) == 0 && S_ISDIR(dstStat.st_mode)) {
        // Destination is a directory, append source filename
        const char *filename = strrchr(source, '/');
        if (filename) {
            filename++; // Skip the '/'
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

/**
 * @brief Initialize shell file system support
 * 
 * @param shellFs shell file system object
 * @param pathBuffer shell path buffer
 * @param pathLen path buffer size
 */
/**
 * @brief Platform-specific file system operations for scanpen
 */

/**
 * @brief Get current working directory
 * 
 * @param buffer buffer to store path
 * @param size buffer size
 * @return size_t path length
 */
static size_t scanpenGetCwd(char *buffer, size_t size)
{
    if (getcwd(buffer, size) != NULL) {
        return strlen(buffer);
    }
    // Fallback to root directory
    strncpy(buffer, "/", size - 1);
    buffer[size - 1] = '\0';
    return strlen(buffer);
}

/**
 * @brief Change directory
 * 
 * @param path directory path
 * @return size_t 0 on success, non-zero on error
 */
static size_t scanpenChdir(char *path)
{
    return chdir(path);
}

// ANSI color codes for terminal display
#define ANSI_COLOR_RESET   "\033[0m"
#define ANSI_COLOR_BLUE    "\033[34m"     // Directory
#define ANSI_COLOR_GREEN   "\033[32m"     // Executable
#define ANSI_COLOR_CYAN    "\033[36m"     // Link
#define ANSI_COLOR_WHITE   "\033[37m"     // Regular file
#define ANSI_COLOR_YELLOW  "\033[33m"     // Device

/**
 * @brief List directory contents with formatting options (internal function)
 * 
 * @param dir directory path
 * @param buffer output buffer
 * @param maxLen buffer size
 * @param showAll show hidden files (for -a option)
 * @param longFormat show detailed info (for -l option)
 * @return size_t number of bytes written
 */
static size_t scanpenListdirEx(char *dir, char *buffer, size_t maxLen, bool showAll, bool longFormat)
{
    DIR *dp;
    struct dirent *entry;
    struct stat statbuf;
    char fullPath[512];
    size_t offset = 0;
    int entryCount = 0;
    
    // Validate input parameters
    if (!buffer || maxLen == 0) {
        return 0;
    }
    
    // printf("[%s %d] dir=%s, maxLen=%zu, showAll=%d, longFormat=%d\n", 
    //        __func__, __LINE__, dir ? dir : "NULL", maxLen, showAll, longFormat);
    
    // Try common paths if dir is empty or "/"
    if (!dir || strlen(dir) == 0 || strcmp(dir, "/") == 0) {
        const char *testPaths[] = {"/SD:/", "/FLASH:/", "/", "/tmp", "/var", NULL};
        
        for (int i = 0; testPaths[i] != NULL && offset < maxLen - 50; i++) {
            dp = opendir(testPaths[i]);
            if (dp != NULL) {
                int written = snprintf(buffer + offset, maxLen - offset, 
                                     "Found accessible directory: %s\r\n", testPaths[i]);
                if (written > 0 && written < (maxLen - offset)) {
                    offset += written;
                }
                closedir(dp);
                dir = (char*)testPaths[i];
                break;
            }
        }
    }
    
    dp = opendir(dir);
    if (dp == NULL) {
        if (offset < maxLen - 100) {
            int written = snprintf(buffer + offset, maxLen - offset, 
                                 "error: cannot open directory '%s' (errno: %d)\r\n", 
                                 dir ? dir : "NULL", errno);
            if (written > 0 && written < (maxLen - offset)) {
                offset += written;
            }
        }
        
        // Try to list some common directories
        if (offset < maxLen - 50) {
            int written = snprintf(buffer + offset, maxLen - offset, 
                                 "Trying common paths:\r\n");
            if (written > 0 && written < (maxLen - offset)) {
                offset += written;
            }
        }
        
        const char *commonPaths[] = {"/SD:/", "/FLASH:/", "/tmp", "/var", "/etc", NULL};
        for (int i = 0; commonPaths[i] != NULL && offset < maxLen - 100; i++) {
            DIR *testDp = opendir(commonPaths[i]);
            if (testDp != NULL) {
                int written = snprintf(buffer + offset, maxLen - offset, 
                                     "  %s - accessible\r\n", commonPaths[i]);
                if (written > 0 && written < (maxLen - offset)) {
                    offset += written;
                }
                closedir(testDp);
            } else {
                int written = snprintf(buffer + offset, maxLen - offset, 
                                     "  %s - not accessible\r\n", commonPaths[i]);
                if (written > 0 && written < (maxLen - offset)) {
                    offset += written;
                }
            }
        }
        return offset;
    }
    
    while ((entry = readdir(dp)) != NULL && offset < maxLen - 200) {
        entryCount++;
        
        // Skip hidden files starting with '.' unless showAll is true
        if (!showAll && entry->d_name[0] == '.' && strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
            continue;
        }
        
        // Build full path for stat
        if (strcmp(dir, "/") == 0) {
            snprintf(fullPath, sizeof(fullPath), "/%s", entry->d_name);
        } else {
            snprintf(fullPath, sizeof(fullPath), "%s/%s", dir, entry->d_name);
        }
        
        if (stat(fullPath, &statbuf) == 0) {
            if (longFormat) {
                // Long format display (-l option)
                char permissions[11];
                char timeStr[20];
                struct tm *timeinfo;
                
                // Format permissions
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
                
                // Format time
                timeinfo = localtime(&statbuf.st_mtime);
                strftime(timeStr, sizeof(timeStr), "%b %d %H:%M", timeinfo);
                
                // Choose color based on file type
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
                // Simple format display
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
            // Still show the entry even if stat fails
            int written = snprintf(buffer + offset, maxLen - offset, 
                                 "? %8s %s\r\n", 
                                 "       ?", entry->d_name);
            if (written > 0 && written < (maxLen - offset)) {
                offset += written;
            }
        }
    }
    
    // Add final newline for simple format
    if (!longFormat && offset > 0 && offset < maxLen - 2) {
        buffer[offset++] = '\r';
        buffer[offset++] = '\n';
    }
    
    closedir(dp);
    
    // If no entries were shown, add a message
    if (offset == 0 && maxLen > 100) {
        int written = snprintf(buffer + offset, maxLen - offset, 
                             "Directory '%s' is empty or contains only hidden files\r\n", dir);
        if (written > 0 && written < (maxLen - offset)) {
            offset += written;
        }
    } else if (offset > 0 && offset < maxLen - 50) {
        int written = snprintf(buffer + offset, maxLen - offset, 
                             "Total entries processed: %d\r\n", entryCount);
        if (written > 0 && written < (maxLen - offset)) {
            offset += written;
        }
    }
    
    return offset;
}

/**
 * @brief List directory contents (compatibility wrapper)
 * 
 * @param dir directory path
 * @param buffer output buffer
 * @param maxLen buffer size
 * @return size_t number of bytes written
 */
static size_t scanpenListdir(char *dir, char *buffer, size_t maxLen)
{
    // Call the extended function with default parameters (no showAll, no longFormat)
    return scanpenListdirEx(dir, buffer, maxLen, false, false);
}

/**
 * @brief Remove file or directory
 * 
 * @param path file/directory path
 * @return int 0 on success, non-zero on error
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
 * @brief Rename/move file or directory
 * 
 * @param oldpath source path
 * @param newpath destination path
 * @return int 0 on success, non-zero on error
 */
static int scanpenRename(const char *oldpath, const char *newpath)
{
    return rename(oldpath, newpath);
}

/**
 * @brief Create directory
 * 
 * @param path directory path
 * @return int 0 on success, non-zero on error
 */
static int scanpenMkdir(const char *path)
{
    return mkdir(path, 0755);
}

/**
 * @brief Remove directory
 * 
 * @param path directory path
 * @return int 0 on success, non-zero on error
 */
static int scanpenRmdir(const char *path)
{
    // In embedded environment, use unlink for directory removal
    // This is a simplified implementation for scanpen project
    return unlink(path);
}

/**
 * @brief Read file content
 * 
 * @param path file path
 * @param buffer output buffer
 * @param maxLen buffer size
 * @return size_t number of bytes read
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
 * @brief Initialize shell file system support
 * 
 * @param shellFs shell file system object
 * @param pathBuffer shell path buffer
 * @param pathLen path buffer size
 */
void shellFsInit(ShellFs *shellFs, char *pathBuffer, size_t pathLen)
{
    shellFs->getcwd = scanpenGetCwd;
    shellFs->chdir = scanpenChdir;
    shellFs->listdir = scanpenListdir;
    shellFs->remove = scanpenRemove;
    shellFs->rename = scanpenRename;
    shellFs->mkdir = scanpenMkdir;
    shellFs->rmdir = scanpenRmdir;
    shellFs->readfile = scanpenReadfile;

    shellFs->info.path = pathBuffer;
    shellFs->info.pathLen = pathLen;
    if (shellFs->getcwd) {
        shellFs->getcwd(shellFs->info.path, pathLen);
    }
}

