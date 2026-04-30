#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "wordseg_wrapper.h"

static int wordseg_cmd_handler(int argc, char **argv)
{
    char input[WS_INPUT_TEXT_MAX_LEN];
    char output[1024];
    size_t input_used = 0;
    size_t output_used = 0;
    int printed = 0;
    int result_num = 0;
    int ret = 0;
    friso_token_t result = NULL;
    text_attr_t attr = {0};

    if (argc < 2) {
        printf("usage: wordseg <text...>\n");
        return -1;
    }

    input[0] = '\0';
    for (int i = 1; i < argc; ++i) {
        int written = snprintf(input + input_used, sizeof(input) - input_used,
                               "%s%s", (i > 1) ? " " : "", argv[i]);
        if (written < 0) {
            printf("failed to build input text\n");
            return -1;
        }
        if ((size_t)written >= sizeof(input) - input_used) {
            printf("input text too long, max %u bytes\n", (unsigned)(sizeof(input) - 1));
            return -1;
        }
        input_used += (size_t)written;
    }

    ret = _wordseg_do(input, &result_num, &result, &attr);
    if (ret != 0) {
        printf("wordseg failed: %d\n", ret);
        return ret;
    }

    output[0] = '\0';
    for (int i = 0; i < result_num; ++i) {
        const char *token = result[i].word;
        int written = 0;

        if (token == NULL || token[0] == '\0' || strcmp(token, " ") == 0) {
            continue;
        }

        written = snprintf(output + output_used, sizeof(output) - output_used,
                           "%s%s", printed ? " " : "", token);
        if (written < 0) {
            break;
        }
        if ((size_t)written >= sizeof(output) - output_used) {
            output_used = sizeof(output) - 1;
            break;
        }

        output_used += (size_t)written;
        printed = 1;
    }

    printf("%s\n", printed ? output : "<empty>");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 wordseg, wordseg_cmd_handler, wordseg <text...>);
