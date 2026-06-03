#include "sys_init.h"
#include "cJSON.h"
#include "config_parser.h"
#include "spiflash.h"
#include "chip.h"
#include "nvs.h"
#include "pdk_msg.h"
#include "app_datas.h"
#include "lisa_kv.h"
#if CONFIG_APP_PLAYER
#include "pa_manager.h"
#endif
#include "evs_utils.h"
#include "remote_logger.h"
#include "ipc_master.h"
#include "ic_message.h"
#include <stdbool.h>
#include "FreeRTOS.h"
#include "task.h"
#if CONFIG_ACOMP_WAKEUP
#include "wakeup_service.h"
#include "wakeup_pdk_adapter.h"
#include "wakeup_debug.h"
#if CONFIG_SERVER_VOICE_LSCHAT
#include "lschat_wakeup_audio_bridge.h"
#endif
#endif
#include "pdk_player_comm.h"
#include "listen_system.h"
#if CONFIG_MIDDLEWARE_TONE
#include "app_tone.h"

#if CONFIG_TONE_RUNTIME_UPDATE
#include "tone_update.h"
#endif
#endif

#if CONFIG_FILE_SYSTEM
#include "lsfs.h"
#include "disk/disk_access.h"
#include "lisa_sdmmc.h"
#endif

#if CONFIG_PARTITION_MANAGER
#include "partitions_gen.h"
#endif

#include "romfs.h"
#include <string.h>
#include "app_usb.h"

#if CONFIG_DISK_MEM_SERVER
#include "disk_mem.h"
#endif

#define SDMMC_DEVICE      "SD:"
#define SDMMC_MOUNT_POINT "/"SDMMC_DEVICE

#define TAG "platform"
#include "lisa_log.h"

#if CONFIG_LISA_MODEM
#include "lisa_modem_module.h"
#if CONFIG_CHERRYUSB_HOST && defined(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF) && CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF
#include "ec801e_ecm_netif.h"
#endif
#endif

#define AT_4G_UART_DEVICE              "uart0"        /* UART device name */
#if CONFIG_LISA_MODEM && \
    (!CONFIG_CHERRYUSB_HOST_CDC_ECM || \
     !(defined(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF) && CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF))
#define PDK_MODEM_NEEDS_ASYNC_INIT     1
#else
#define PDK_MODEM_NEEDS_ASYNC_INIT     0
#endif

#if PDK_MODEM_NEEDS_ASYNC_INIT
#define MODEM_INIT_TASK_STACK_SIZE     4096U
#define MODEM_INIT_TASK_PRIORITY       4U
#endif


extern int lisa_shell_init(void);
extern int uboot_wdt_feed(void);

#if CONFIG_FILE_SYSTEM
static struct lsfs_mount_t sdmmc_mnt = {
    .type = LSFS_FATFS,
    .mnt_point = SDMMC_MOUNT_POINT,
    .fs_data = NULL,
};
#endif

static void *cjson_malloc(size_t sz)
{
    return exram_malloc(4, sz);
}

static void cjson_free(void *ptr)
{
    exram_free(ptr);
}

cJSON_Hooks cjson_hooks = {
    .malloc_fn = cjson_malloc,
    .free_fn = cjson_free,
};

#if PDK_MODEM_NEEDS_ASYNC_INIT
static TaskHandle_t s_modem_init_task = NULL;
static volatile bool s_modem_init_task_running = false;

static void pdk_modem_init_task_complete(bool ready)
{
    if (ready) {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_IP_READY, NULL, 0);
    } else {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_MODEM_FAIL, NULL, 0);
    }

    s_modem_init_task = NULL;
    s_modem_init_task_running = false;

    vTaskDelete(NULL);
}

#if !CONFIG_CHERRYUSB_HOST_CDC_ECM
static void pdk_modem_uart_init_task(void *arg)
{
    const char *uart_dev = (const char *)arg;

    LISA_LOGI(TAG, "4G modem UART init task start");
    pdk_modem_init_task_complete(lisa_modem_module_init(uart_dev));
}
#endif

#if CONFIG_CHERRYUSB_HOST_CDC_ECM && \
    !(defined(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF) && CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF)
static void pdk_modem_usb_at_init_task(void *arg)
{
    extern bool lisa_modem_usb_at_init(void);

    (void)arg;

    LISA_LOGI(TAG, "4G modem USB AT init task start");
    pdk_modem_init_task_complete(lisa_modem_usb_at_init());
}
#endif

static bool pdk_modem_start_init_task(TaskFunction_t task, const char *name, void *arg)
{
    bool already_started = false;

    if (lisa_modem_get_default() || s_modem_init_task_running) {
        already_started = true;
    } else {
        s_modem_init_task_running = true;
    }

    if (already_started) {
        return true;
    }

    if (xTaskCreate(task, name, MODEM_INIT_TASK_STACK_SIZE, arg,
                    MODEM_INIT_TASK_PRIORITY, &s_modem_init_task) != pdPASS) {
        s_modem_init_task = NULL;
        s_modem_init_task_running = false;
        LISA_LOGE(TAG, "Failed to create %s task", name);
        return false;
    }

    return true;
}
#endif

#if CFG_NVS
#if CONFIG_PARTITION_MANAGER
#define NVDS_FLASH_ADDRESS_OFFSET PARTITION_NVDS_OFFSET
#define NVDS_FLASH_SIZE           PARTITION_NVDS_SIZE
#else
/* Fallback for apps that do not build from partitions.yaml yet. */
#define NVDS_FLASH_ADDRESS_OFFSET (0xFF8000)
#define NVDS_FLASH_SIZE           (0x8000)
#endif

struct nvs_fs arcs_nvs_fs;
FLASH_DEV arcs_flash_dev = {.base_addr = CMN_FLASHC_BASE,
                            .d_width = 4,
                            .sclk_div = 0xFF, // divider is 1
                            .run_mod = RUN_WITHOUT_INT,
                            .timeout = 0x180000};
int arcs_nvs_init(void)
{
    struct flash_pages_info info;
    flash_if_init(&arcs_flash_dev, 0, 0);
    arcs_nvs_fs.offset = NVDS_FLASH_ADDRESS_OFFSET;
    arcs_nvs_fs.flash_device = &arcs_flash_dev;
    flash_get_page_info_by_offs(&arcs_flash_dev, arcs_nvs_fs.offset, &info);
    arcs_nvs_fs.sector_size = info.size;
    arcs_nvs_fs.sector_count = NVDS_FLASH_SIZE / info.size;
    nvds_init(&arcs_nvs_fs);
    LISA_LOGI(TAG, "NVS init done, flash offset: 0x%08X, sector size: %d, sector count: %d\n",
              arcs_nvs_fs.offset, arcs_nvs_fs.sector_size, arcs_nvs_fs.sector_count);
    return 0;
}
#endif

static int pdk_platform_critic_init(void)
{
    LISA_LOGI(TAG,"Solution build time: %s %s", __DATE__, __TIME__);
    // struct ipc_master_cb_tag ipc_cb = {
    //     .wifi_tx_data_cfm   = NULL,
    //     .wifi_rx_data       = NULL,
    //     .indication_handler = NULL
    // };
    heap_caps_malloc_extmem_enable(16);
    cJSON_InitHooks(&cjson_hooks);

    ls_sys_init(AREA_TIMEZONE);

    /**
    * AP侧先核间通信建立后再进行wifi初始化
    * 此处先进行核间通信的建立
    */

    ic_message_init();
    LISA_LOGI(TAG, "IC message init end");

    while (!ic_message_remote_is_connected(IC_MESSAGE_ID_ACOMP));
#if CONFIG_ACOMP
    acomp_init();
#endif
}
SYS_INIT(pdk_platform_critic_init, SYS_INIT_LEVEL_PRE_APPLICATION, 40);

static int pdk_platform_init(void)
{
    int ret;


    // uint32_t time = xTaskGetTickCount();
    // const Config *config = config_init((const char *)0x300f0000);
    // time = xTaskGetTickCount() - time;
    // if (config) {
    //     config_print(config);
    // } else {
    //     LISA_LOGW(TAG,"config parse failed\n");
    // }
    // LISA_LOGI(TAG,"config parse elapsed time: %d ms\n", time);

    // ipc_mem_init(1);
    // ipc_master_init(&ipc_cb);

#if CONFIG_LISA_SHELL
    lisa_shell_init();
    // lisa_log_backend_add("user.shell", log_shell_backend_output, NULL);
#endif

#ifdef CONFIG_FILE_SYSTEM
    lisa_sdmmc_probe(lisa_device_get("sdmmc0"));
    disk_init(NULL);
#if CONFIG_LVFS
    lvfs_init();
#endif
    lsfs_init();

    if (lsfs_mount(&sdmmc_mnt) != 0) {
        LOGI("Mount failed, formatting...");
        ret = lsfs_mkfs(LSFS_FATFS, SDMMC_DEVICE, NULL, 0);
        if (ret == 0) {
            if (lsfs_mount(&sdmmc_mnt) == 0) {
                LOGI("Mounted %s successfully\n", SDMMC_MOUNT_POINT);
            }
        } else {
            LOGE("Failed to mkfs filesystem: %d", ret);
        }
    } else {
        LOGI("Mounted %s successfully\n", SDMMC_MOUNT_POINT);
    }
#if CONFIG_DISK_MEM_SERVER
    disk_mem_urpc_init();
    LISA_LOGI(TAG, "disk_mem_urpc_init done");
#endif
#endif

    // Check if KV storage is already initialized (e.g., from factory reset)
    lisa_kv_init();
    app_datas_init();
#ifdef CONFIG_CHERRYUSB_DEVICE
    user_usb_start();
#if CONFIG_DISK_DRIVER_SDMMC
    /* USB-MSC模式下, 不运行应用程序, 只支持USB文件传输 */
    if (app_usb_msc_enabled()) {
        LISA_LOGW(TAG," Enter USB MSC mode, application will not start.\n");
        app_usb_set_msc_enabled(false);
        while (1) {
            uboot_wdt_feed();
            lisa_thread_mdelay(100);
        }
    }
#endif
#endif
    arcs_nvs_init();
    #if CONFIG_SAL_USING_POSIX
     /* Initialize network device subsystem */
    netdev_init();

    /* Initialize Socket Abstraction Layer */
    sal_init();
    #endif

#if CONFIG_LS_CHAT
    mcp_init();
#endif

#if CONFIG_APP_PLAYER && CONFIG_PDK_AUTO_INIT_APP_PLAYER
    pdk_player_platform_init();
#endif

#if CONFIG_LISA_SNTP
    network_probe_init();
#endif

#if CONFIG_LISA_MODEM
#if CONFIG_CHERRYUSB_HOST_CDC_ECM
#if defined(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF) && CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF
    if (!ec801e_ecm_netif_init()) {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_MODEM_FAIL, NULL, 0);
    }
#else
    if (!pdk_modem_start_init_task(pdk_modem_usb_at_init_task, "modem_usb_at", NULL)) {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_MODEM_FAIL, NULL, 0);
    }
#endif
#else
    if (!pdk_modem_start_init_task(pdk_modem_uart_init_task, "modem_uart", (void *)AT_4G_UART_DEVICE)) {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_MODEM_FAIL, NULL, 0);
    }
#endif
#endif

#if CONFIG_LISA_BLUETOOTH && CONFIG_PDK_AUTO_INIT_BLUETOOTH
    LISA_LOGI(TAG, "BLE init start\n");
    lisa_bluetooth_init(NULL);
    LISA_LOGI(TAG, "BLE init end\n");
#endif
    // // Wifi预初始化
    // ls_wifi_init(NULL);
    // ls_wifi_pre_init(NULL);
#if CONFIG_WIFI && CONFIG_PDK_AUTO_INIT_WIFI
    sys_wifi_init();
#endif


#if CONFIG_ACMF
    acmf_init();

#if CONFIG_ACMF_CARD_ADC
        acmf_card_adc_init();
#endif

#if CONFIG_ACMF_CARD_DAC
        acmf_card_dac_init();
#endif
#endif

    struct romfs *romfs = NULL;
    if (CONFIG_ROMFS_IMAGE_ADDR != 0 && CONFIG_ROMFS_IMAGE_SIZE != 0) {
        if (romfs_init(&romfs, (const void *)CONFIG_ROMFS_IMAGE_ADDR, CONFIG_ROMFS_IMAGE_SIZE) != 0) {
            LOGE("romfs init failed");
            romfs = NULL;
        }
    }

    char *temp_buf = NULL;
    char locale[16] = {0};
    if (lisa_kv_get_string("user.locale", &temp_buf) == 0) {
        strncpy(locale, temp_buf, sizeof(locale) - 1);
        lisa_kv_free(temp_buf);
    }

#if CONFIG_ACOMP
    acomp_init();
#if CONFIG_ACOMP_LOGGER
    acomp_logger_init();
    acomp_logger_start();
    acomp_logger_set_output_callback(remote_log_output_printf);
#endif

#if CONFIG_ACOMP_WAKEUP && CONFIG_PDK_AUTO_INIT_WAKEUP
    wakeup_service_resources_t res = {0};
    wakeup_service_config_t wakeup_config = {
        .resources = &res,
    };

    if (romfs != NULL) {
        const char *algo_mlp_path = "zh-CN/algo.bin";
        const char *algo_wrap_path = "zh-CN/wrap.json";

        if (strcmp(locale, "en-GB") == 0) {
            algo_mlp_path = "en-GB/algo.bin";
            algo_wrap_path = "en-GB/wrap.json";
        }

        {
            uint8_t *mlp_addr = NULL;
            if (romfs_info_get(romfs, algo_mlp_path, &mlp_addr, &res.mlp.size) != 0) {
                LOGE("romfs file info get failed, path: %s", algo_mlp_path);
                while (1) {
                    vTaskDelay(100);
                }
            }
            res.mlp.storage = WAKEUP_SERVICE_RES_STORAGE_FLASH;
            res.mlp.addr = (uintptr_t)mlp_addr;
        }
        LOGI("algo resource info, name: %s, address: %p, size: %d", algo_mlp_path, (void *)res.mlp.addr, res.mlp.size);

        {
            uint8_t *wrap_addr = NULL;
            if (romfs_info_get(romfs, algo_wrap_path, &wrap_addr, &res.wrap.size) != 0) {
                LOGE("romfs file info get failed, path: %s", algo_wrap_path);
                while (1) {
                    vTaskDelay(100);
                }
            }
            res.wrap.storage = WAKEUP_SERVICE_RES_STORAGE_FLASH;
            res.wrap.addr = (uintptr_t)wrap_addr;
        }
        LOGI("algo resource info, name: %s, address: %p, size: %d", algo_wrap_path, (void *)res.wrap.addr, res.wrap.size);
    } else {
        res.mlp.storage = WAKEUP_SERVICE_RES_STORAGE_FLASH;
        res.mlp.addr = CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS;
        res.mlp.size = CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH;
        res.wrap.storage = WAKEUP_SERVICE_RES_STORAGE_FLASH;
        res.wrap.addr = CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS;
        res.wrap.size = CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH;
    }

    ret = wakeup_service_init(&wakeup_config);
    if (ret != 0) {
        LOGE("wakeup_service_init failed: %d", ret);
        while (1) {
            vTaskDelay(100);
        }
    }

    ret = wakeup_pdk_adapter_init();
    if (ret != 0) {
        LOGE("wakeup_pdk_adapter_init failed: %d", ret);
        while (1) {
            vTaskDelay(100);
        }
    }

    ret = wakeup_debug_init();
    if (ret != 0) {
        LOGE("wakeup_debug_init failed: %d", ret);
        while (1) {
            vTaskDelay(100);
        }
    }

#if CONFIG_SERVER_VOICE_LSCHAT
    ret = lschat_wakeup_audio_bridge_init();
    if (ret != 0) {
        LOGE("lschat_wakeup_audio_bridge_init failed: %d", ret);
        while (1) {
            vTaskDelay(100);
        }
    }
#endif

#if !CONFIG_CATEGORY_SMART_DOOR_LOCK
    ret = wakeup_service_start();
    if (ret != 0) {
        LOGE("wakeup_service_start failed: %d", ret);
        while (1) {
            vTaskDelay(100);
        }
    }
#endif
#endif

#endif
	evs_utils_init();

#if CONFIG_MIDDLEWARE_TONE && CONFIG_PDK_AUTO_INIT_TONE && CONFIG_TONE_RUNTIME_UPDATE
    if (tone_update_recover_if_needed() != 0) {
        LOGW("tone update recovery failed");
    }
#endif

#if CONFIG_MIDDLEWARE_TONE && CONFIG_PDK_AUTO_INIT_TONE
    if (romfs) {
        const char *tone_path = "zh-CN/tone.bin";
        if (strcmp(locale, "en-GB") == 0) {
            tone_path = "en-GB/tone.bin";
        }
        uint8_t *tone_data;
        uint32_t tone_size;

        if (romfs_info_get(romfs, tone_path, &tone_data, &tone_size) != 0) {
            LOGE("romfs file info get failed, path: %s", tone_path);
            while (1) {
                vTaskDelay(100);
            }
        }
#if CONFIG_MIDDLEWARE_TONE
        if (app_tone_init_ex((uint32_t)tone_data, tone_size) != 0) {
            LOGE("tone init failed, addr: %p", tone_data);
            while (1) {
                vTaskDelay(100);
            }
        }
#endif
    }
    else {
        app_tone_default_init();
    }

    LISA_LOGI(TAG, "tone init end");
#endif

    pdk_msg_pub(PDK_MSG_PLATFORM_READY, NULL, 0);

    // app_ble_adv_start(0, BLE_ADV_GEN);
    LISA_LOGI(TAG, "==== Application Ready!!!=====\n");

    if (romfs) {
        romfs_deinit(&romfs);
    }

    return 0;
}

SYS_INIT(pdk_platform_init, SYS_INIT_LEVEL_PRE_APPLICATION, 60);
