#include "wifi_scan_manager.h"
#include "lisa_semaphore.h"
#include "lisa_thread.h"
#include "lisa_log.h"
#include "controller/assistant_controller.h"
#include <string.h>
#include <stdlib.h>
#include <sys/time.h>

#define TAG "wifi_scan_mgr"
#define WIFI_CONNECT_TIMEOUT_MS 5000  // 15秒超时，给4WAY_HANDSHAKE足够时间

// WiFi scan manager context
static struct {
    lisa_thread_t *thread;
    lisa_semaphore_t *sem;
    bool running;
    bool scanning;
    wifi_mgr_scan_info_t results[WIFI_SCAN_MAX_RESULTS];
    int result_count;
    
    // WiFi connection management
    bool connecting;
    bool connection_started;  // 标志是否已开始新WiFi连接
    bool timeout_triggered;   // 标志超时保护是否已触发
    uint32_t connect_start_time;  // 连接开始时间（毫秒）
    char connecting_ssid[33];
    wifi_connect_callback_t connect_callback;
} g_scan_ctx = {0};

/**
 * @brief WiFi scan thread entry
 */
static void wifi_scan_thread_entry(void *arg)
{
    (void)arg;
    
    LISA_LOGI(TAG, "WiFi scan thread started");
    
    while (g_scan_ctx.running) {
        // Wait for scan trigger
        if (lisa_semaphore_take(g_scan_ctx.sem, LISA_OS_WAIT_FOREVER) == LISA_OK) {
            if (!g_scan_ctx.running) {
                break;  // Exit thread
            }
            
            LISA_LOGI(TAG, "WiFi scan triggered");
            g_scan_ctx.scanning = true;
            
            // Clear previous results
            g_scan_ctx.result_count = 0;
            memset(g_scan_ctx.results, 0, sizeof(g_scan_ctx.results));
            
            // Execute WiFi scan (blocking operation)
            int result = wifi_mgr_scan_ap(g_scan_ctx.results, WIFI_SCAN_MAX_RESULTS, false);
            
            // 先设置结果数量，确保UI能获取到
            if (result > 0) {
                g_scan_ctx.result_count = result;
                LISA_LOGI(TAG, "WiFi scan completed, found %d APs, result_count set to %d", 
                         result, g_scan_ctx.result_count);
            } else {
                g_scan_ctx.result_count = 0;
                LISA_LOGW(TAG, "WiFi scan failed with result %d", result);
            }
            
            g_scan_ctx.scanning = false;
            
            // 添加内存屏障，确保result_count已写入内存
            __asm__ volatile("" ::: "memory");
            
            // 添加短暂延迟，确保所有数据完全写入内存
            // 避免UI线程在数据准备好之前就读取结果
            lisa_thread_mdelay(50);
            
            LISA_LOGI(TAG, "Before sending event: result_count=%d", g_scan_ctx.result_count);
            
            // 发送WiFi扫描完成事件，通知UI更新
            assist_controller_trigger_event(CONTROLLER_EVENT_STATE_WIFI_SCANNED, NULL, 0);
            
            LISA_LOGI(TAG, "WiFi scan complete event sent, result_count=%d", g_scan_ctx.result_count);
        }
    }
    
    LISA_LOGI(TAG, "WiFi scan thread exited");
}

/**
 * @brief 懒加载初始化 - 第一次触发扫描时才创建线程
 */
static int wifi_scan_manager_lazy_init(void)
{
    if (g_scan_ctx.thread) {
        return 0;  // Already initialized
    }
    
    LISA_LOGI(TAG, "Lazy initializing WiFi scan manager...");
    
    // Create semaphore (counting semaphore with max count 1, initial count 0)
    g_scan_ctx.sem = lisa_semaphore_create(1);
    if (!g_scan_ctx.sem) {
        LISA_LOGE(TAG, "Failed to create semaphore");
        return -1;
    }
    
    // Create scan thread
    g_scan_ctx.running = true;
    
    lisa_thread_attr_t attr = {
        .name = "wifi_scan",
        .stack_size = 4096,
        .priority = 5  // 使用固定优先级，参考电源管理线程
    };
    
    g_scan_ctx.thread = lisa_thread_create(&attr, wifi_scan_thread_entry, NULL);
    if (!g_scan_ctx.thread) {
        LISA_LOGE(TAG, "Failed to create scan thread");
        lisa_semaphore_delete(g_scan_ctx.sem);
        g_scan_ctx.sem = NULL;
        g_scan_ctx.running = false;
        return -1;
    }
    
    LISA_LOGI(TAG, "WiFi scan manager initialized successfully");
    return 0;
}

int wifi_scan_manager_init(void)
{
    // 不做任何事，只是占位函数，实际初始化在第一次触发扫描时进行
    LISA_LOGI(TAG, "WiFi scan manager init placeholder (lazy init on first trigger)");
    return 0;
}

void wifi_scan_manager_deinit(void)
{
    if (!g_scan_ctx.thread) {
        return;
    }
    
    LISA_LOGI(TAG, "Deinitializing WiFi scan manager...");
    
    // Stop thread
    g_scan_ctx.running = false;
    
    // Wake up thread to exit
    if (g_scan_ctx.sem) {
        lisa_semaphore_give(g_scan_ctx.sem);
    }
    
    // Wait for thread to exit
    lisa_thread_mdelay(100);
    lisa_thread_delete(g_scan_ctx.thread);
    g_scan_ctx.thread = NULL;
    
    // Delete semaphore
    if (g_scan_ctx.sem) {
        lisa_semaphore_delete(g_scan_ctx.sem);
        g_scan_ctx.sem = NULL;
    }
    
    LISA_LOGI(TAG, "WiFi scan manager deinitialized");
}

int wifi_scan_manager_trigger(void)
{
    // 懒加载初始化
    if (!g_scan_ctx.thread) {
        LISA_LOGI(TAG, "First scan trigger, initializing WiFi scan manager...");
        int ret = wifi_scan_manager_lazy_init();
        if (ret != 0) {
            LISA_LOGE(TAG, "Failed to initialize WiFi scan manager");
            return ret;
        }
    }
    
    if (g_scan_ctx.scanning) {
        LISA_LOGW(TAG, "WiFi scan already in progress");
        return -2;
    }
    
    // Trigger scan
    lisa_semaphore_give(g_scan_ctx.sem);
    LISA_LOGI(TAG, "WiFi scan triggered");
    
    return 0;
}

int wifi_scan_manager_get_results(wifi_mgr_scan_info_t *results, int max_count)
{
    LISA_LOGI(TAG, "get_results called: result_count=%d, max_count=%d", 
             g_scan_ctx.result_count, max_count);
    
    if (!results || max_count <= 0) {
        LISA_LOGE(TAG, "get_results: invalid parameters");
        return 0;
    }
    
    int count = (g_scan_ctx.result_count < max_count) ? g_scan_ctx.result_count : max_count;
    LISA_LOGI(TAG, "get_results: will return %d results", count);
    
    if (count > 0) {
        memcpy(results, g_scan_ctx.results, count * sizeof(wifi_mgr_scan_info_t));
        LISA_LOGI(TAG, "get_results: copied %d results, first SSID: %s", 
                 count, g_scan_ctx.results[0].ssid);
    }
    
    return count;
}

bool wifi_scan_manager_is_scanning(void)
{
    return g_scan_ctx.scanning;
}

/**
 * @brief WiFi连接状态回调 - 内部使用
 */
static void wifi_connection_internal_callback(wifi_mgr_connection_info_t *connection_info, void *arg)
{
    (void)arg;  // 未使用的参数
    
    if (!connection_info) {
        LISA_LOGE(TAG, "Connection callback received NULL info");
        return;
    }
    
    LISA_LOGI(TAG, "=== Connection callback triggered ===");
    LISA_LOGI(TAG, "Callback status=%d, connecting=%d, connection_started=%d, timeout_triggered=%d", 
              connection_info->status, g_scan_ctx.connecting, g_scan_ctx.connection_started, g_scan_ctx.timeout_triggered);
    LISA_LOGI(TAG, "Callback connecting_ssid=%s", g_scan_ctx.connecting_ssid);
    
    if (connection_info->status == WIFI_MGR_STA_CONNECTED) {
        LISA_LOGI(TAG, "WiFi connected successfully: %s", connection_info->sta_info->ssid);
        
        // 1. 删除历史WiFi信息 - 搜索所有保存的WiFi
        wifi_mgr_sta_config_t **matched_list = NULL;
        int result = wifi_mgr_storage_search_ap(matched_list, SEARCH_ALL, NULL);
        
        if (result == 0 && matched_list) {
            LISA_LOGI(TAG, "Found saved WiFi configurations");
            
            // 遍历所有保存的WiFi，删除与当前连接SSID相同的旧配置
            for (int i = 0; matched_list[i] != NULL; i++) {
                if (strcmp(matched_list[i]->ssid, connection_info->sta_info->ssid) == 0) {
                    LISA_LOGI(TAG, "Deleting old WiFi config: %s", matched_list[i]->ssid);
                    wifi_mgr_storage_delete_ap(matched_list[i]);
                }
            }
            
            // 释放搜索结果内存
            if (matched_list) {
                free(matched_list);
                matched_list = NULL;
            }
        } else {
            LISA_LOGI(TAG, "No saved WiFi configurations found or search failed");
        }
        
        // 2. 保存新的WiFi配置（强制保存）
        LISA_LOGI(TAG, "Saving new WiFi configuration: %s", connection_info->sta_info->ssid);
        wifi_mgr_storage_save_ap_force(connection_info->sta_info);
        
        // 3. 移除连接回调
        wifi_mgr_sta_remove_connection_cb(wifi_connection_internal_callback);
        
        // 4. 调用用户回调
        if (g_scan_ctx.connect_callback) {
            g_scan_ctx.connect_callback(connection_info->sta_info->ssid, true);
            g_scan_ctx.connect_callback = NULL;
        }
        
        g_scan_ctx.connecting = false;
        g_scan_ctx.connection_started = false;
        g_scan_ctx.timeout_triggered = false;
        memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
        
        LISA_LOGI(TAG, "WiFi connection process completed successfully");
    }
    else if (connection_info->status == WIFI_MGR_STA_DISCONNECTED) {
        LISA_LOGI(TAG, "WiFi disconnected");
        
        // 只有在已开始新WiFi连接后的断开才算连接失败
        // 断开旧WiFi时的DISCONNECTED不算失败
        if (g_scan_ctx.connecting && g_scan_ctx.connection_started) {
            LISA_LOGE(TAG, "WiFi connection failed for: %s", g_scan_ctx.connecting_ssid);
            
            // 移除连接回调
            wifi_mgr_sta_remove_connection_cb(wifi_connection_internal_callback);
            
            // 调用用户回调
            if (g_scan_ctx.connect_callback) {
                g_scan_ctx.connect_callback(g_scan_ctx.connecting_ssid, false);
                g_scan_ctx.connect_callback = NULL;
            }
            
            g_scan_ctx.connecting = false;
            g_scan_ctx.connection_started = false;
            g_scan_ctx.timeout_triggered = false;
            memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
        } else if (!g_scan_ctx.connecting && g_scan_ctx.connection_started) {
            // 超时保护已触发，但真正的DISCONNECTED事件现在才到达
            // 需要清理状态并移除回调
            LISA_LOGI(TAG, "DISCONNECTED event arrived after timeout, cleaning up");
            wifi_mgr_sta_remove_connection_cb(wifi_connection_internal_callback);
            g_scan_ctx.connection_started = false;
            g_scan_ctx.timeout_triggered = false;
            memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
        } else if (g_scan_ctx.connecting && !g_scan_ctx.connection_started) {
            LISA_LOGI(TAG, "WiFi disconnected during preparation (expected)");
        }
    }
}

int wifi_scan_manager_connect(const char *ssid, const char *password, wifi_connect_callback_t callback)
{
    if (!ssid || !password) {
        LISA_LOGE(TAG, "Invalid SSID or password");
        return -1;
    }
    
    if (g_scan_ctx.connecting) {
        LISA_LOGW(TAG, "WiFi connection already in progress");
        return -2;
    }
    
    // 检查WiFi是否已启用
    if (!wifi_mgr_sta_is_enable()) {
        LISA_LOGE(TAG, "WiFi is not enabled, cannot connect");
        return -3;
    }
    
    LISA_LOGI(TAG, "Starting WiFi connection process for SSID: %s", ssid);
    
    // 保存连接信息
    strncpy(g_scan_ctx.connecting_ssid, ssid, sizeof(g_scan_ctx.connecting_ssid) - 1);
    g_scan_ctx.connecting_ssid[sizeof(g_scan_ctx.connecting_ssid) - 1] = '\0';
    g_scan_ctx.connect_callback = callback;
    g_scan_ctx.connecting = true;
    g_scan_ctx.connection_started = false;  // 还未开始新连接
    g_scan_ctx.timeout_triggered = false;   // 重置超时标志
    
    // 记录连接开始时间用于超时检测
    struct timeval tv;
    gettimeofday(&tv, NULL);
    g_scan_ctx.connect_start_time = (uint32_t)(tv.tv_sec * 1000ULL + tv.tv_usec / 1000ULL);
    
    // 1. 停止自动连接
    LISA_LOGI(TAG, "Stopping WiFi auto-connect");
    int ret = wifi_mgr_auto_connect_stop();
    if (ret != 0) {
        LISA_LOGW(TAG, "Failed to stop auto-connect, error: %d", ret);
    }
    
    // 2. 先注册连接状态回调（在断开之前注册，避免错过事件）
    LISA_LOGI(TAG, "Registering WiFi connection callback before disconnect");
    ret = wifi_mgr_sta_add_connection_cb(wifi_connection_internal_callback, NULL);
    if (ret != 0) {
        LISA_LOGE(TAG, "Failed to register connection callback, error: %d", ret);
        g_scan_ctx.connecting = false;
        memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
        g_scan_ctx.connect_callback = NULL;
        return -1;
    }
    LISA_LOGI(TAG, "WiFi connection callback registered successfully");
    
    // 3. 断开当前连接（不禁用WiFi，避免扫描时崩溃）
    LISA_LOGI(TAG, "Disconnecting from current WiFi network");
    ret = wifi_mgr_sta_disconnect(false);
    if (ret != 0 && ret != -5) {  // -5 (EIO) 表示已经断开，可以忽略
        LISA_LOGW(TAG, "Disconnect returned error: %d, continuing anyway", ret);
    }
    
    // 主动触发断开事件，确保主界面图标立即更新
    LISA_LOGI(TAG, "Triggering disconnect event to update UI");
    assist_controller_trigger_event(CONTROLLER_EVENT_STATE_WIFI_DISCONNECTED, NULL, 0);
    
    // 等待断开完成并稳定
    lisa_thread_mdelay(1000);
    
    // 4. 配置新的WiFi信息
    wifi_mgr_sta_config_t wifi_config = {0};
    strncpy(wifi_config.ssid, ssid, sizeof(wifi_config.ssid) - 1);
    strncpy(wifi_config.pwd, password, sizeof(wifi_config.pwd) - 1);
    
    // 5. 连接到新的WiFi网络（异步非阻塞模式）
    LISA_LOGI(TAG, "Connecting to new WiFi network: %s (async mode)", ssid);
    // 使用异步模式（true参数），避免阻塞UI线程
    // 连接结果会通过wifi_connection_internal_callback回调通知
    ret = wifi_mgr_sta_connect(&wifi_config, true);
    
    // 标记已开始新WiFi连接
    if (ret == 0 || ret == -116) {
        g_scan_ctx.connection_started = true;
        LISA_LOGI(TAG, "New WiFi connection started, connection_started flag set");
    }
    
    if (ret == 0) {
        LISA_LOGI(TAG, "WiFi connection request sent successfully (async)");
        return 0;
    } else if (ret == -116) {
        // -116 (EINPROGRESS) 表示操作正在进行中，可能是WiFi还在初始化
        LISA_LOGW(TAG, "WiFi busy (error: %d), waiting 500ms and retrying once...", ret);
        lisa_thread_mdelay(500);
        
        // 重试一次
        ret = wifi_mgr_sta_connect(&wifi_config, true);
        if (ret == 0) {
            LISA_LOGI(TAG, "WiFi connection request sent successfully after retry");
            return 0;
        } else if (ret == -116) {
            // 重试后仍然返回-116，但底层WiFi可能已经开始连接
            // 保持connecting标志，等待连接回调通知结果
            LISA_LOGW(TAG, "WiFi still busy after retry (error: %d), but keeping connecting state for callback", ret);
            return 0;  // 返回成功，保持connecting标志
        } else {
            // 重试失败且不是-116错误，底层不会启动连接，不会有回调
            // 需要立即清除标志
            LISA_LOGE(TAG, "Failed to connect after retry, error: %d", ret);
            wifi_mgr_sta_remove_connection_cb(wifi_connection_internal_callback);
            g_scan_ctx.connecting = false;
            g_scan_ctx.connection_started = false;
            g_scan_ctx.timeout_triggered = false;
            memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
            g_scan_ctx.connect_callback = NULL;
            return -1;
        }
    } else {
        LISA_LOGE(TAG, "Failed to send WiFi connection request, error: %d", ret);
        // 移除回调
        wifi_mgr_sta_remove_connection_cb(wifi_connection_internal_callback);
        g_scan_ctx.connecting = false;
        g_scan_ctx.connection_started = false;
        g_scan_ctx.timeout_triggered = false;
        memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
        g_scan_ctx.connect_callback = NULL;
        return -1;
    }
}

bool wifi_scan_manager_is_connecting(void)
{
    if (!g_scan_ctx.connecting) {
        return false;
    }
    
    // 超时检测：如果连接超过30秒未完成，自动清除连接状态
    // 用于处理WiFi底层不上报事件的失败场景（如ASSOCIATING失败）
    struct timeval tv;
    gettimeofday(&tv, NULL);
    uint32_t now_ms = (uint32_t)(tv.tv_sec * 1000ULL + tv.tv_usec / 1000ULL);
    uint32_t elapsed_ms = now_ms - g_scan_ctx.connect_start_time;
    
    if (elapsed_ms > WIFI_CONNECT_TIMEOUT_MS) {
        // 只在第一次触发时打印日志和调用回调
        if (!g_scan_ctx.timeout_triggered) {
            LISA_LOGE(TAG, "WiFi connection timeout after %u ms, cleaning up immediately", elapsed_ms);
            
            // 尝试断开WiFi连接
            int ret = wifi_mgr_sta_disconnect(true);  // 异步断开
            if (ret != 0 && ret != -5) {  // -5表示未连接，可以忽略
                LISA_LOGW(TAG, "WiFi disconnect returned: %d", ret);
            }
            
            // 不依赖DISCONNECTED事件，直接清理所有状态
            // 因为底层WiFi在SCANNING状态下disconnect不会发送EVENT_WIFI_DISCONNECT事件
            LISA_LOGI(TAG, "Directly cleaning up connection state (no event expected)");
            
            // 先设置timeout_triggered标志，防止重复触发
            g_scan_ctx.timeout_triggered = true;
            
            // 移除WiFi连接回调（在清理状态前移除，避免回调被触发）
            wifi_mgr_sta_remove_connection_cb(wifi_connection_internal_callback);
            
            // 通知用户连接失败（在清理connecting标志前通知）
            if (g_scan_ctx.connect_callback) {
                g_scan_ctx.connect_callback(g_scan_ctx.connecting_ssid, false);
                g_scan_ctx.connect_callback = NULL;
            }
            
            // 最后清理所有状态标志
            g_scan_ctx.connecting = false;
            g_scan_ctx.connection_started = false;
            memset(g_scan_ctx.connecting_ssid, 0, sizeof(g_scan_ctx.connecting_ssid));
            
            LISA_LOGI(TAG, "Connection state cleaned up, returning to idle");
            return false;  // 立即返回非连接状态，UI显示"未连接"
        }
        
        // 已经触发过超时清理了，返回非连接状态
        return false;
    }
    
    return true;
}

wifi_mgr_connection_status_t wifi_scan_manager_get_status(void)
{
    return wifi_mgr_sta_get_status();
}
