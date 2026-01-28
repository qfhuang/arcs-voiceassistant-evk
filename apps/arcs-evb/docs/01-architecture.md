# 系统架构设计

## 分层架构

```
┌─────────────────────────────────────────────────────────────────┐
│                        应用层 (apps/)                           │
│   main.c, services/, voice_player.c                            │
├─────────────────────────────────────────────────────────────────┤
│                      产品分类层 (category/)                      │
│   comm/, evb/, yuba/  - 产品差异化实现                          │
├─────────────────────────────────────────────────────────────────┤
│                      消息框架层 (framework/)                     │
│   voice_msg - 发布/订阅消息总线                                 │
├─────────────────────────────────────────────────────────────────┤
│                      服务层 (server/)                           │
│   lschat_server - 云端通信服务                                  │
├─────────────────────────────────────────────────────────────────┤
│                      中间件层 (middleware/)                      │
│   audio, wifi, ble, player, button, led, display...            │
├─────────────────────────────────────────────────────────────────┤
│                      SDK 组件层 (arcs-sdk/components/)          │
│   lisa_wifi, lisa_bluetooth, lisa_kv, lisa_log, lisa_shell...  │
├─────────────────────────────────────────────────────────────────┤
│                      驱动层 (arcs-sdk/drivers/)                 │
│   lisa_uart, lisa_gpio, lisa_spi, lisa_i2c, lisa_audio...      │
├─────────────────────────────────────────────────────────────────┤
│                      系统层 (arcs-sdk/modules/)                 │
│   FreeRTOS, mbedTLS, LVGL, cJSON, libcurl...                   │
└─────────────────────────────────────────────────────────────────┘
```

## 多核架构

ARCS 芯片采用双核架构：

| 核心 | 功能 | 应用 |
|------|------|------|
| **CP 核** | 通信处理核 | 主应用、网络、UI |
| **AP 核** | 音频处理核 | 唤醒算法、音频编解码 |

核间通过 IPC（进程间通信）机制交换数据和消息。

## 系统初始化机制 (SYS_INIT)

系统采用分层初始化框架，类似 Zephyr OS 的 SYS_INIT 机制：

```c
#define SYS_INIT(_init_fn, _level, _sub_priority)
```

**初始化层级**（按执行顺序）：

| 层级 | 值 | 执行时机 | 用途 |
|------|---|---------|------|
| PRE_SYSTEM_INIT | 0 | scatload 前 | 关键硬件初始化 |
| PRE_DEVICES_INIT | 1 | 设备初始化前 | 设备准备 |
| PRE_KERNEL | 2 | 调度器启动前 | 内核前设置 |
| POST_KERNEL | 3 | 调度器启动后 | RTOS 相关初始化 |
| PRE_APPLICATION | 4 | main() 调用前 | 应用级初始化 |

**子优先级范围**: 0-99（数值越小优先级越高）

**使用示例**：
```c
int voice_msg_init(void) {
    // 初始化消息系统
    return 0;
}
SYS_INIT(voice_msg_init, SYS_INIT_LEVEL_PRE_APPLICATION, 30);
```

## 启动流程

```
startup.S (_start)
    │
    ▼
entry() [中断禁用]
    ├── syslog_init_early()
    ├── boot_watchdog_init()
    ├── scatload_psram()           // .data 复制, .bss 清零
    ├── sysheap_init()
    ├── sys_init_run_level(PRE_DEVICES_INIT)
    ├── lisa_device_init()
    ├── sys_init_run_level(PRE_KERNEL)
    ├── sys_init_run_level(POST_KERNEL)
    ├── xTaskCreate(main_task)
    └── vTaskStartScheduler()
            │
            ▼
    main_task() [RTOS 运行中]
        ├── sys_init_run_level(PRE_APPLICATION)
        │       ├── voice_msg_init (sub=30)
        │       ├── voice_platform_evt_init (sub=50)
        │       ├── voice_wakeup_evt_init (sub=50)
        │       ├── voice_wifi_evt_init (sub=50)
        │       ├── voice_cloud_evt_init (sub=50)
        │       ├── voice_platform_init (sub=60)
        │       └── voice_rcmd_msg_process_init (sub=90)
        │
        └── main(argc, argv)
                ├── 订阅关键消息
                ├── service_led_init()
                ├── service_volume_init()
                ├── service_button_init()
                ├── service_camera_init()
                ├── lisa_ui_init()
                └── 主循环（看门狗喂养）
```

## 初始化顺序参考

| 模块 | 层级 | 子优先级 |
|------|------|---------|
| voice_msg_init | PRE_APPLICATION | 30 |
| voice_platform_evt_init | PRE_APPLICATION | 50 |
| voice_wakeup_evt_init | PRE_APPLICATION | 50 |
| voice_wifi_evt_init | PRE_APPLICATION | 50 |
| voice_cloud_evt_init | PRE_APPLICATION | 50 |
| voice_platform_init | PRE_APPLICATION | 60 |
| voice_rcmd_msg_process_init | PRE_APPLICATION | 90 |
