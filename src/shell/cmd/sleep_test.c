/**
 * @file sleep_test.c
 * @brief Shell commands for RTC and GPIO wakeup sleep tests
 *
 * Usage:
 *   sleep_test [delay_seconds] [mode]
 *   sleep_gpio_test <gpio_b_pin> <high|low> [mode]
 *
 * Example:
 *   sleep_test              -> 10s later RTC alarm wakeup from MODE2
 *   sleep_test 5            -> 5s later RTC alarm wakeup from MODE2
 *   sleep_test 30 3         -> 30s later RTC alarm wakeup from MODE3
 *   sleep_gpio_test 4 low 2 -> GPIOB_04 low level wakeup from MODE2
 */
#include "shell.h"
#include "lisa_device.h"
#include "lisa_gpio.h"
#include "lisa_rtc.h"
#include "sleep_manager.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define RTC_DEVICE       "rtc0"
#define DEFAULT_DELAY_S  10
#define DEFAULT_MODE     2

static int parse_int_range(const char *value, int min, int max, int *out)
{
    char *end = NULL;
    long parsed = strtol(value, &end, 10);

    if (end == value || *end != '\0' || parsed < min || parsed > max) {
        return -1;
    }

    *out = (int)parsed;
    return 0;
}

static int parse_sleep_mode(const char *value, int *mode)
{
    return parse_int_range(value, 2, 3, mode);
}

static int parse_gpio_polarity(const char *value, uint8_t *polarity)
{
    if (strcmp(value, "high") == 0 || strcmp(value, "h") == 0) {
        *polarity = 0;
        return 0;
    }

    if (strcmp(value, "low") == 0 || strcmp(value, "l") == 0) {
        *polarity = 1;
        return 0;
    }

    return -1;
}

static bool gpio_level_is_active(int level, uint8_t polarity)
{
    return polarity ? (level == LISA_GPIO_LOW) : (level == LISA_GPIO_HIGH);
}

static void reset_wakeup_state(void)
{
    sleep_disable_all_wakeup_srcs();
    sleep_clear_wakeup_cause();
}

static void add_seconds(lisa_rtc_alarm_t *alarm, int seconds)
{
    int total_sec = alarm->second + seconds;
    alarm->second = total_sec % 60;

    int total_min = alarm->minute + total_sec / 60;
    alarm->minute = total_min % 60;

    int total_hour = alarm->hour + total_min / 60;
    alarm->hour = total_hour % 24;

    alarm->day += total_hour / 24;
}

static int configure_rtc_wakeup(Shell *shell, int delay_s)
{
    lisa_device_t *rtc_dev = lisa_device_get(RTC_DEVICE);
    if (!lisa_device_ready(rtc_dev)) {
        shellPrint(shell, "Error: %s not ready\r\n", RTC_DEVICE);
        return -1;
    }

    lisa_rtc_time_t now;
    int ret = lisa_rtc_get_time(rtc_dev, &now);
    if (ret != LISA_DEVICE_OK) {
        shellPrint(shell, "Error: get time failed (%d)\r\n", ret);
        return -1;
    }

    shellPrint(shell, "Current: 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
               now.year, now.month, now.day, now.hour, now.minute, now.second);

    lisa_rtc_alarm_t alarm = {
        .year = now.year,
        .month = now.month,
        .day = now.day,
        .weekday = LISA_RTC_ALARM_IGNORE_WEEKDAY,
        .hour = now.hour,
        .minute = now.minute,
        .second = now.second,
    };
    add_seconds(&alarm, delay_s);

    ret = lisa_rtc_set_alarm(rtc_dev, 0, &alarm);
    if (ret != LISA_DEVICE_OK) {
        shellPrint(shell, "Error: set alarm failed (%d)\r\n", ret);
        return -1;
    }

    ret = lisa_rtc_enable_alarm(rtc_dev, 0, true);
    if (ret != LISA_DEVICE_OK) {
        shellPrint(shell, "Error: enable alarm failed (%d)\r\n", ret);
        return -1;
    }

    shellPrint(shell, "Alarm: 20%02d-%02d-%02d %02d:%02d:%02d (+%ds)\r\n",
               alarm.year, alarm.month, alarm.day,
               alarm.hour, alarm.minute, alarm.second, delay_s);

    sleep_enable_wakeup_src(PMU_WAKEUP_RTC);
    return 0;
}

static void enter_sleep_mode(Shell *shell, int mode)
{
    sleep_config_t cfg = SLEEP_CONFIG_DEFAULT();
    cfg.mode = (mode == 2) ? PMU_SLEEPMODE_MODE2 : PMU_SLEEPMODE_MODE3;

    sleep_enter(&cfg);

    shellPrint(shell, "Error: sleep failed!\r\n");
}

static int shell_sleep_test(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    int delay_s = DEFAULT_DELAY_S;
    int mode = DEFAULT_MODE;

    if (argc >= 2 && parse_int_range(argv[1], 1, 3600, &delay_s) != 0) {
        shellPrint(shell, "Error: delay must be 1~3600s\r\n");
        return -1;
    }

    if (argc >= 3 && parse_sleep_mode(argv[2], &mode) != 0) {
        shellPrint(shell, "Error: mode must be 2 or 3\r\n");
        return -1;
    }

    reset_wakeup_state();

    if (configure_rtc_wakeup(shell, delay_s) != 0) {
        return -1;
    }

    shellPrint(shell, "Entering sleep MODE%d, expect RTC wakeup in %ds...\r\n", mode, delay_s);
    enter_sleep_mode(shell, mode);
    return -1;
}

static int shell_sleep_gpio_test(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    int gpio_pin;
    int mode = DEFAULT_MODE;
    uint8_t polarity;

    if (argc < 3) {
        shellPrint(shell, "Usage: sleep_gpio_test <gpio_b_pin> <high|low> [mode]\r\n");
        return -1;
    }

    if (parse_int_range(argv[1], 0, 9, &gpio_pin) != 0) {
        shellPrint(shell, "Error: gpio_b_pin must be 0~9\r\n");
        return -1;
    }

    if (parse_gpio_polarity(argv[2], &polarity) != 0) {
        shellPrint(shell, "Error: polarity must be high or low\r\n");
        return -1;
    }

    if (argc >= 4 && parse_sleep_mode(argv[3], &mode) != 0) {
        shellPrint(shell, "Error: mode must be 2 or 3\r\n");
        return -1;
    }

    reset_wakeup_state();

    pmu_wakeupsrc_t gpio_src = (pmu_wakeupsrc_t)(PMU_WAKEUP_GPIOB_00 + gpio_pin);
    lisa_device_t *gpio_dev = lisa_device_get("gpiob");
    if (!lisa_device_ready(gpio_dev)) {
        shellPrint(shell, "Error: gpiob not ready\r\n");
        return -1;
    }

    int level = lisa_gpio_read_pin(gpio_dev, gpio_pin);
    if (level < 0) {
        shellPrint(shell, "Error: read GPIOB_%02d failed (%d)\r\n", gpio_pin, level);
        return -1;
    }

    if (gpio_level_is_active(level, polarity)) {
        shellPrint(shell,
                   "Error: GPIOB_%02d is already active-%s, release it before sleep\r\n",
                   gpio_pin, polarity ? "low" : "high");
        return -1;
    }

    if (sleep_enable_wakeup_gpio(gpio_src, polarity) != 0) {
        shellPrint(shell, "Error: enable GPIOB_%02d wakeup failed\r\n", gpio_pin);
        return -1;
    }

    shellPrint(shell, "GPIO wakeup: GPIOB_%02d active-%s\r\n", gpio_pin, polarity ? "low" : "high");
    shellPrint(shell, "Entering sleep MODE%d, expect GPIO wakeup...\r\n", mode);
    enter_sleep_mode(shell, mode);
    return -1;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 sleep_test, shell_sleep_test,
                 "RTC wakeup sleep test [delay_s] [mode(2|3)]");

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 sleep_gpio_test, shell_sleep_gpio_test,
                 "GPIOB wakeup sleep test <gpio_b_pin> <high|low> [mode(2|3)]");
