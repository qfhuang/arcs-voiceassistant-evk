/*
 * Copyright (c) 2026, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "shell.h"
#include "sqlite3.h"

#define SQLITE_SHELL_DEFAULT_DB    "/SD:/scanpen_demo.db"
#define SQLITE_SHELL_TABLE         "scanpen_demo"
#define SQLITE_SHELL_MAX_SQL_PREVIEW 256

typedef struct {
    const char *db_path;
    int arg_offset;
} sqlite_shell_opts_t;

typedef struct {
    int rows;
} sqlite_shell_query_ctx_t;

static void sqlite_shell_user_args(int argc, char **argv, int *user_argc, char ***user_argv)
{
    if (argc > 0) {
        *user_argc = argc - 1;
        *user_argv = argv + 1;
        return;
    }

    *user_argc = 0;
    *user_argv = argv;
}

static int sqlite_shell_open(const char *db_path, sqlite3 **db_out)
{
    int rc;

    *db_out = NULL;

    rc = sqlite3_initialize();
    if (rc != SQLITE_OK) {
        printf("sqlite initialize failed: rc=%d\n", rc);
        return rc;
    }

    rc = sqlite3_open_v2(db_path, db_out,
                         SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                         NULL);
    if (rc != SQLITE_OK) {
        printf("open db failed: %s (rc=%d)\n", db_path, rc);
        if (*db_out != NULL) {
            printf("sqlite error: %s\n", sqlite3_errmsg(*db_out));
            sqlite3_close(*db_out);
            *db_out = NULL;
        }
        return rc;
    }

    return 0;
}

static int sqlite_shell_exec(sqlite3 *db, const char *sql,
                             int (*callback)(void *, int, char **, char **),
                             void *ctx, const char *step)
{
    char *err_msg = NULL;
    int rc = sqlite3_exec(db, sql, callback, ctx, &err_msg);

    if (rc != SQLITE_OK) {
        printf("%s failed: rc=%d, err=%s\n",
               step, rc, err_msg ? err_msg : sqlite3_errmsg(db));
        sqlite3_free(err_msg);
        return rc;
    }

    sqlite3_free(err_msg);
    return 0;
}

static int sqlite_shell_ensure_table(sqlite3 *db)
{
    static const char *sql =
        "CREATE TABLE IF NOT EXISTS " SQLITE_SHELL_TABLE " ("
        "id INTEGER PRIMARY KEY,"
        "word TEXT NOT NULL,"
        "meaning TEXT NOT NULL,"
        "created_at TEXT DEFAULT CURRENT_TIMESTAMP"
        ");";

    return sqlite_shell_exec(db, sql, NULL, NULL, "create table");
}

static void sqlite_shell_print_db_info(const char *db_path)
{
    struct stat st;

    if (stat(db_path, &st) == 0) {
        printf("db: %s (%lld bytes)\n", db_path, (long long)st.st_size);
        return;
    }

    printf("db: %s\n", db_path);
}

static int sqlite_shell_parse_opts(int argc, char **argv, sqlite_shell_opts_t *opts)
{
    opts->db_path = SQLITE_SHELL_DEFAULT_DB;
    opts->arg_offset = 0;

    if (argc >= 2 &&
        (strcmp(argv[0], "-d") == 0 || strcmp(argv[0], "--db") == 0)) {
        opts->db_path = argv[1];
        opts->arg_offset = 2;
        return 0;
    }

    if (argc >= 1 && strncmp(argv[0], "--db=", 5) == 0) {
        opts->db_path = argv[0] + 5;
        opts->arg_offset = 1;
        return 0;
    }

    return 0;
}

static char *sqlite_shell_join_args(int argc, char **argv, int start_idx)
{
    size_t total_len = 1;
    char *joined = NULL;
    char *cursor = NULL;

    for (int i = start_idx; i < argc; ++i) {
        total_len += strlen(argv[i]) + 1;
    }

    joined = (char *)malloc(total_len);
    if (joined == NULL) {
        return NULL;
    }

    cursor = joined;
    *cursor = '\0';

    for (int i = start_idx; i < argc; ++i) {
        size_t len = strlen(argv[i]);

        memcpy(cursor, argv[i], len);
        cursor += len;

        if (i + 1 < argc) {
            *cursor++ = ' ';
        }
    }

    *cursor = '\0';
    return joined;
}

static int sqlite_shell_query_cb(void *data, int argc, char **argv, char **col_names)
{
    sqlite_shell_query_ctx_t *ctx = (sqlite_shell_query_ctx_t *)data;

    ctx->rows++;
    printf("row %d:\n", ctx->rows);
    for (int i = 0; i < argc; ++i) {
        printf("  %s: %s\n", col_names[i], argv[i] ? argv[i] : "NULL");
    }
    return 0;
}

static void sqlite_shell_usage(void)
{
    printf("sqlite_create [-d <db_path>]\n");
    printf("sqlite_insert [-d <db_path>] <id> <word> <meaning...>\n");
    printf("sqlite_query  [-d <db_path>] [keyword...]\n");
    printf("default db: %s\n", SQLITE_SHELL_DEFAULT_DB);
}

static int cmd_sqlite_create(int argc, char **argv)
{
    sqlite3 *db = NULL;
    sqlite_shell_opts_t opts;
    int user_argc;
    char **user_argv;
    int rc;

    sqlite_shell_user_args(argc, argv, &user_argc, &user_argv);
    rc = sqlite_shell_parse_opts(user_argc, user_argv, &opts);

    if (rc != 0) {
        return rc;
    }

    rc = sqlite_shell_open(opts.db_path, &db);
    if (rc != 0) {
        return rc;
    }

    rc = sqlite_shell_ensure_table(db);
    if (rc == 0) {
        printf("sqlite database is ready\n");
        printf("table: %s\n", SQLITE_SHELL_TABLE);
        sqlite_shell_print_db_info(opts.db_path);
    }

    sqlite3_close(db);
    return rc;
}

static int cmd_sqlite_insert(int argc, char **argv)
{
    sqlite3 *db = NULL;
    sqlite_shell_opts_t opts;
    char *meaning = NULL;
    char *sql = NULL;
    char *end_ptr = NULL;
    long long id = 0;
    int arg_idx;
    int user_argc;
    char **user_argv;
    int rc;

    sqlite_shell_user_args(argc, argv, &user_argc, &user_argv);
    rc = sqlite_shell_parse_opts(user_argc, user_argv, &opts);
    if (rc != 0) {
        return rc;
    }

    arg_idx = opts.arg_offset;
    if (user_argc - arg_idx < 3) {
        printf("usage: sqlite_insert [-d <db_path>] <id> <word> <meaning...>\n");
        return -1;
    }

    id = strtoll(user_argv[arg_idx], &end_ptr, 0);
    if (end_ptr == NULL || *end_ptr != '\0') {
        printf("invalid id: %s\n", user_argv[arg_idx]);
        return -1;
    }

    meaning = sqlite_shell_join_args(user_argc, user_argv, arg_idx + 2);
    if (meaning == NULL) {
        printf("no memory for meaning text\n");
        return -1;
    }

    rc = sqlite_shell_open(opts.db_path, &db);
    if (rc != 0) {
        free(meaning);
        return rc;
    }

    rc = sqlite_shell_ensure_table(db);
    if (rc != 0) {
        free(meaning);
        sqlite3_close(db);
        return rc;
    }

    sql = sqlite3_mprintf(
        "INSERT OR REPLACE INTO " SQLITE_SHELL_TABLE
        " (id, word, meaning) VALUES (%lld, %Q, %Q);",
        id, user_argv[arg_idx + 1], meaning);
    if (sql == NULL) {
        printf("no memory for sql\n");
        free(meaning);
        sqlite3_close(db);
        return -1;
    }

    rc = sqlite_shell_exec(db, sql, NULL, NULL, "insert row");
    if (rc == 0) {
        printf("inserted row: id=%lld, word=%s\n", id, user_argv[arg_idx + 1]);
        sqlite_shell_print_db_info(opts.db_path);
    }

    sqlite3_free(sql);
    free(meaning);
    sqlite3_close(db);
    return rc;
}

static int cmd_sqlite_query(int argc, char **argv)
{
    sqlite3 *db = NULL;
    sqlite_shell_opts_t opts;
    sqlite_shell_query_ctx_t query_ctx = {0};
    char *keyword = NULL;
    char *sql = NULL;
    int arg_idx;
    int user_argc;
    char **user_argv;
    int rc;

    sqlite_shell_user_args(argc, argv, &user_argc, &user_argv);
    rc = sqlite_shell_parse_opts(user_argc, user_argv, &opts);
    if (rc != 0) {
        return rc;
    }

    arg_idx = opts.arg_offset;
    if (user_argc > arg_idx) {
        keyword = sqlite_shell_join_args(user_argc, user_argv, arg_idx);
        if (keyword == NULL) {
            printf("no memory for query keyword\n");
            return -1;
        }
    }

    rc = sqlite_shell_open(opts.db_path, &db);
    if (rc != 0) {
        free(keyword);
        return rc;
    }

    rc = sqlite_shell_ensure_table(db);
    if (rc != 0) {
        free(keyword);
        sqlite3_close(db);
        return rc;
    }

    if (keyword != NULL && keyword[0] != '\0') {
        sql = sqlite3_mprintf(
            "SELECT id, word, meaning, created_at FROM " SQLITE_SHELL_TABLE
            " WHERE word LIKE '%%%q%%' OR meaning LIKE '%%%q%%'"
            " ORDER BY id;",
            keyword, keyword);
    } else {
        sql = sqlite3_mprintf(
            "SELECT id, word, meaning, created_at FROM " SQLITE_SHELL_TABLE
            " ORDER BY id;");
    }

    if (sql == NULL) {
        printf("no memory for sql\n");
        free(keyword);
        sqlite3_close(db);
        return -1;
    }

    printf("sql: %.*s\n", SQLITE_SHELL_MAX_SQL_PREVIEW, sql);
    rc = sqlite_shell_exec(db, sql, sqlite_shell_query_cb, &query_ctx, "query rows");
    if (rc == 0 && query_ctx.rows == 0) {
        printf("(no rows)\n");
    }

    sqlite3_free(sql);
    free(keyword);
    sqlite3_close(db);
    return rc;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 sqlite_create, cmd_sqlite_create, create sqlite demo database);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 sqlite_insert, cmd_sqlite_insert, insert one row into sqlite demo database);

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 sqlite_query, cmd_sqlite_query, query rows from sqlite demo database);
