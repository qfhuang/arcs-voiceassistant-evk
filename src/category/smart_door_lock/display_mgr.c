/**
 * @file display_mgr.c
 * @brief 显示管理抽象层实现
 */

#include "display_mgr.h"

#define TAG "display_mgr"
#include "lisa_log.h"

static const struct display_ops *s_display_ops;

int display_mgr_register(const struct display_ops *ops)
{
    if (!ops) {
        return -1;
    }
    LISA_LOGI(TAG, "register display ops");
    s_display_ops = ops;
    return 0;
}

int display_mgr_init(void)
{
    if (!s_display_ops) {
        LISA_LOGW(TAG, "display ops not registered");
        return -1;
    }
    if (!s_display_ops->init) {
        return 0;
    }
    return s_display_ops->init();
}

int display_mgr_show_frame(const uint8_t *data, uint32_t size,
                           uint32_t width, uint32_t height, uint32_t format)
{
    if (!s_display_ops || !s_display_ops->show_frame) {
        return -1;
    }
    return s_display_ops->show_frame(data, size, width, height, format);
}

int display_mgr_clear(void)
{
    if (!s_display_ops || !s_display_ops->clear) {
        return -1;
    }
    return s_display_ops->clear();
}

void display_mgr_deinit(void)
{
    if (s_display_ops && s_display_ops->deinit) {
        s_display_ops->deinit();
    }
}
