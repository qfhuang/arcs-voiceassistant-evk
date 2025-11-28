#ifndef __WIFI_SCAN_MANAGER_H__
#define __WIFI_SCAN_MANAGER_H__

#include <stdint.h>
#include <stdbool.h>
#include "wifi_manager/wifi_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_SCAN_MAX_RESULTS 20

/**
 * @brief WiFi连接回调函数类型
 * @param ssid 连接的WiFi SSID
 * @param success 连接是否成功
 */
typedef void (*wifi_connect_callback_t)(const char *ssid, bool success);

/**
 * @brief Initialize WiFi scan manager
 * @return 0 on success, negative on error
 */
int wifi_scan_manager_init(void);

/**
 * @brief Deinitialize WiFi scan manager
 */
void wifi_scan_manager_deinit(void);

/**
 * @brief Trigger a WiFi scan (async, result via controller event)
 * @return 0 on success, negative on error
 */
int wifi_scan_manager_trigger(void);

/**
 * @brief Check if a scan is in progress
 * @return true if scanning, false otherwise
 */
bool wifi_scan_manager_is_scanning(void);

/**
 * @brief Get scan results
 * @param results Output buffer for results
 * @param max_count Maximum number of results to return
 * @return Number of results returned
 */int wifi_scan_manager_get_results(wifi_mgr_scan_info_t *results, int max_count);

/**
 * @brief Connect to WiFi with automatic cleanup
 * @param ssid WiFi SSID
 * @param password WiFi password
 * @param callback Callback function when connection completes (can be NULL)
 * @return 0 on success, negative on error
 */
int wifi_scan_manager_connect(const char *ssid, const char *password, wifi_connect_callback_t callback);

/**
 * @brief Check if WiFi is connecting
 * @return true if connecting, false otherwise
 */
bool wifi_scan_manager_is_connecting(void);

/**
 * @brief Get current WiFi connection status
 * @return WiFi connection status
 */
wifi_mgr_connection_status_t wifi_scan_manager_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* __WIFI_SCAN_MANAGER_H__ */
