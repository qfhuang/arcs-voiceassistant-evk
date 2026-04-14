# 内存布局

## Flash 分区

**总容量**: 16 MB

| 区域 | 起始地址 | 大小 | 用途 |
|------|---------|------|------|
| CP Bootstrap | 0x30000000 | 256 KB | 启动代码 |
| AP Application | 0x30040000 | 1 MB | AP 核固件 |
| ROMFS | 0x30100000 | 7 MB | 资源文件 |
| CP Firmware | 0x30800000 | 8 MB | CP 核固件 |
| FAT FS | 0xF00000 | 1 MB | 文件系统 |
| WiFi NVS | 0xFF0000 | 64 KB | WiFi 配置 |

## RAM 分配

### 内部 SRAM (320 KB)

```
0x20000000 ─────────────────────────
            │ WiFi RAM (96 KB)      │
0x20020000 ─────────────────────────
            │ CP SRAM (160 KB)      │
0x20040000 ─────────────────────────
            │ IPC 共享 (8 KB)       │
            │ LUNA 代码/数据        │
0x20048000 ─────────────────────────
            │ AP SRAM (62 KB)       │
0x20058800 ─────────────────────────
            │ 算法 RAM (350 KB)     │
0x200B0000 ─────────────────────────
            │ LUNA 专属 (64 KB)     │
0x200C0000 ─────────────────────────
            │ BT RAM (24 KB)        │
```

### PSRAM (16 MB)

```
0x28000000 ─────────────────────────
            │ AP PSRAM (8 MB)       │
            │   - 堆: 6 MB          │
            │   - LVGL 堆: 1 MB     │
0x28800000 ─────────────────────────
            │ CP PSRAM (8 MB)       │
0x30000000 ─────────────────────────
```

## 堆配置

| 堆 | 大小 | 配置项 |
|----|------|--------|
| SRAM Heap | 23.5 KB | CONFIG_HEAP_SIZE=0x5e00 |
| PSRAM Heap | 8.0 MB | CONFIG_PSRAM_HEAP_SIZE=0x800000 |
| LVGL Heap | 1.0 MB | CONFIG_LVGL_HEAP_SIZE=0x100000 |

## KV 存储

使用 EasyFlash 实现键值存储：

**常用 KV 键**：

| Key | 用途 | 类型 |
|-----|------|------|
| user.pid | 产品 ID | string |
| user.sid | 密钥 ID | string |
| user.volume | 音量 | int (0-100) |
| user.brightness | 亮度 | int (0-100) |
| user.wakeup_mode | 唤醒模式 | int |
| user.full_duplex | 全双工 | bool |
| user.device.id | 设备 ID | string |

**使用示例**：
```c
// 读取
char pid[64];
lisa_kv_get_string("user.pid", pid, sizeof(pid));

int volume;
lisa_kv_get_int("user.volume", &volume);

// 写入
lisa_kv_set_string("user.pid", "my_product_id");
lisa_kv_set_int("user.volume", 80);

// 工厂重置
lisa_kv_clear();
```
