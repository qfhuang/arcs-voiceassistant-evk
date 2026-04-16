/**
 * @file sleep_test.c
 * @brief Shell command for RTC alarm wakeup sleep test
 *
 * Usage: sleep_test [delay_seconds] [mode]
 *   delay_seconds: RTC alarm delay in seconds (default: 10)
 *   mode: sleep mode 2 or 3 (default: 2)
 *
 * Example:
 *   sleep_test          -> 10s later RTC alarm wakeup from MODE2
 *   sleep_test 5        -> 5s later RTC alarm wakeup from MODE2
 *   sleep_test 30 3     -> 30s later RTC alarm wakeup from MODE3
 */
#include "shell.h"
#include "lisa_device.h"
#include "lisa_rtc.h"
#include "sleep_manager.h"

#include <stdlib.h>

#define TAG "sleep_test"
#include "lisa_log.h"

#define RTC_DEVICE       "rtc0"
#define DEFAULT_DELAY_S  10
#define DEFAULT_MODE     2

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

static int shell_sleep_test(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    int delay_s = DEFAULT_DELAY_S;
    int mode = DEFAULT_MODE;

    if (argc >= 2) {
        delay_s = atoi(argv[1]);
    }
    if (argc >= 3) {
        mode = atoi(argv[2]);
    }

    if (delay_s < 1 || delay_s > 3600) {
        shellPrint(shell, "Error: delay must be 1~3600s\r\n");
        return -1;
    }
    if (mode != 2 && mode != 3) {
        shellPrint(shell, "Error: mode must be 2 or 3\r\n");
        return -1;
    }

    /* 获取 RTC 设备 */
    lisa_device_t *rtc_dev = lisa_device_get(RTC_DEVICE);
    if (!lisa_device_ready(rtc_dev)) {
        shellPrint(shell, "Error: %s not ready\r\n", RTC_DEVICE);
        return -1;
    }

    /* 读取当前时间 */
    lisa_rtc_time_t now;
    int ret = lisa_rtc_get_time(rtc_dev, &now);
    if (ret != LISA_DEVICE_OK) {
        shellPrint(shell, "Error: get time failed (%d)\r\n", ret);
        return -1;
    }

    shellPrint(shell, "Current: 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
               now.year, now.month, now.day, now.hour, now.minute, now.second);

    /* 设置闹钟 = 当前时间 + delay_s */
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

    /* 使能 RTC 唤醒源 */
    sleep_enable_wakeup_src(PMU_WAKEUP_RTC);

    /* 配置睡眠 */
    sleep_config_t cfg = SLEEP_CONFIG_DEFAULT();
    cfg.mode = (mode == 2) ? PMU_SLEEPMODE_MODE2 : PMU_SLEEPMODE_MODE3;

    shellPrint(shell, "Entering sleep MODE%d, expect RTC wakeup in %ds...\r\n", mode, delay_s);

    /* 进入睡眠（不会返回） */
    sleep_enter(&cfg);

    /* 不应到达这里 */
    shellPrint(shell, "Error: sleep failed!\r\n");
    return -1;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 sleep_test, shell_sleep_test,
                 "RTC wakeup sleep test [delay_s] [mode(2|3)]");
