#ifndef __SCAN_CALIB_H__
#define __SCAN_CALIB_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SCAN_CALIB_CMD_SET_MODE = 0xA1,
    SCAN_CALIB_CMD_SET_BRIGHTNESS = 0xA2,
    SCAN_CALIB_CMD_ADJUST_COORD = 0xA3,
    SCAN_CALIB_CMD_GET_COORD = 0xA4,
    SCAN_CALIB_CMD_SET_COORD = 0xA5,
    SCAN_CALIB_CMD_SAVE_PARAMS = 0xA6,
    SCAN_CALIB_CMD_GET_BRIGHTNESS = 0xA7,
};

enum {
    SCAN_CALIB_RESP_COORD = 0xC1,
    SCAN_CALIB_RESP_SAVE_RESULT = 0xC2,
    SCAN_CALIB_RESP_BRIGHTNESS = 0xC3,
};

enum {
    SCAN_CALIB_MODE_SINGLELINE = 0x00,
    SCAN_CALIB_MODE_MULTILINE = 0x01,
    SCAN_CALIB_MODE_DEBUG = 0x04,
    SCAN_CALIB_MODE_ADJUST = 0x06,
};

enum {
    SCAN_CALIB_COORD_Y_UP = 0x00,
    SCAN_CALIB_COORD_Y_DOWN = 0x01,
    SCAN_CALIB_COORD_X_LEFT = 0x02,
    SCAN_CALIB_COORD_X_RIGHT = 0x03,
};

int scan_calib_init(void);
int scan_calib_activate(void);
int scan_calib_set_brightness(uint8_t brightness);
uint8_t scan_calib_get_brightness(void);
int scan_calib_get_coord(int16_t *x, int16_t *y);
int scan_calib_set_coord(int16_t x, int16_t y, bool apply_now);
int scan_calib_adjust_coord(uint8_t direction, bool apply_now);
int scan_calib_send_coord_response(void);
int scan_calib_send_brightness_response(void);
int scan_calib_save_params(void);
int scan_calib_load_params(void);
int scan_calib_send_save_result(bool success);
int scan_calib_start_streaming(void);
int scan_calib_stop_streaming(void);
bool scan_calib_is_streaming(void);
int scan_calib_stream_once(void);

#ifdef __cplusplus
}
#endif

#endif /* __SCAN_CALIB_H__ */
