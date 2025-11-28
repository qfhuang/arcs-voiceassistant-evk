/**
 * 
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef __LISAUI_LAUNCHER_PAGES_H__
#define __LISAUI_LAUNCHER_PAGES_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif


typedef enum{
    LAUNCHER_PAGE_MAIN_UPDATE_ADD_ICON = 0,
}launcher_page_update_event_t;

typedef struct{
    launcher_page_update_event_t event;
    union{
        struct {
            void* group;
        }update_icon;

    };

}launcher_page_update_parameter_t;

/**
 * @brief Check if primary page is currently active
 * @return true if primary page is active, false otherwise
 */
bool is_primary_page_active(void);

/**
 * @brief Get primary page UI object
 * @return UI object pointer if page is active, NULL otherwise
 */
struct _lv_obj_t *page_primary_get_ui_object(void);

#ifdef __cplusplus
}
#endif

#endif /* __LISAUI_LAUNCHER_PAGES_H__ */
