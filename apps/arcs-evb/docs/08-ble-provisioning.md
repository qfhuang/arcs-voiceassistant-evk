# BLE 配网流程

## 服务定义

BLE 配网使用 NETCFG_BLE 服务：

| UUID | 类型 | 说明 |
|------|------|------|
| 0xe402 | Service | 配网服务 |
| 0xe403 | Characteristic | 数据传输（可写+通知） |
| 0xe404 | Characteristic | 状态（只读） |

## 协议定义

### 操作码
```c
NETCFG_BLE_OP_START = 0xA001  // 开始配置
NETCFG_BLE_OP_SSID  = 0xA002  // SSID 数据
NETCFG_BLE_OP_PWD   = 0xA003  // 密码数据
NETCFG_BLE_OP_DONE  = 0xA00F  // 配置完成
NETCFG_BLE_AUTH_INFO = 0xA012 // 获取设备信息
```

### 状态码
```c
NETCFG_BLE_READY      = 0x0100  // 准备就绪
NETCFG_BLE_INPROCESS           // 配置中
NETCFG_BLE_SUCCESS             // 配置成功
NETCFG_BLE_ERR                 // 错误
```

### 数据帧格式
```c
// 命令头
struct {
    uint16_t prefix_id;  // 0x03e4
    uint16_t opcode;     // 操作码
    uint16_t len;        // 数据长度
};

// 分包数据
struct {
    uint8_t raw_index;   // 当前包序号
    uint8_t raw_count;   // 总包数
    uint8_t raw_length;  // 本包数据长度
    uint8_t data[];      // 数据
};
```

## 配网流程

```
┌─────────┐                    ┌─────────┐
│  手机   │                    │  设备   │
└────┬────┘                    └────┬────┘
     │   1. 扫描发现设备             │
     │ ◄────────────────────────────┤ BLE 广播
     │                               │
     │   2. 连接                     │
     ├──────────────────────────────►│
     │                               │
     │   3. OP_START (0xA001)        │
     ├──────────────────────────────►│
     │                               │ 状态: INPROCESS
     │                               │
     │   4. OP_SSID (0xA002)         │
     ├──────────────────────────────►│ (可能分多包)
     │                               │
     │   5. OP_PWD (0xA003)          │
     ├──────────────────────────────►│ (可能分多包)
     │                               │ 状态: CERT_READY
     │                               │
     │   6. OP_DONE (0xA00F)         │
     ├──────────────────────────────►│
     │                               │ 连接 WiFi
     │   7. 通知: SUCCESS            │
     │ ◄────────────────────────────┤
     │                               │ 播放提示音
     │   8. 断开 BLE                 │
     │ ◄────────────────────────────┤
```

## 广播配置

```c
// 广播间隔
#define BLE_ADV_MIN  160  // 100ms (160 × 0.625ms)
#define BLE_ADV_MAX  320  // 200ms

// 启动广播
app_ble_adv_start(0, 1);

// 停止广播
app_ble_adv_stop(0);
```

## 获取设备信息

发送 `NETCFG_BLE_AUTH_INFO` (0xA012) 可获取设备认证信息：

```json
{
  "code": 0,
  "product_id": "xxx",
  "device_id": "xxx"
}
```
