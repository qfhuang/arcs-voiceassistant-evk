#define LOG_TAG "va_bind_test"

#include <lisa_log.h>

extern int zig_voiceassistant_binding_contract_test(void);

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    int fails = zig_voiceassistant_binding_contract_test();
    if (fails == 0) {
        LISA_LOGI(LOG_TAG, "ebus Zig binding runtime contract PASS");
        LISA_LOGI(LOG_TAG, "voiceassistant Zig binding contract PASS");
    } else {
        LISA_LOGE(LOG_TAG, "voiceassistant Zig binding contract FAIL: %d", fails);
    }

    return fails;
}
