# USB CDC 通讯协议规范

版本：1.0
日期：2025-12-16
适用设备：扫描笔设备

---

## 目录

- [1. 协议概述](#1-协议概述)
- [2. 连接参数](#2-连接参数)
- [3. 数据包格式](#3-数据包格式)
- [4. 命令格式](#4-命令格式)
- [5. 响应格式](#5-响应格式)
- [6. 命令详细说明](#6-命令详细说明)
- [7. 图像传输协议](#7-图像传输协议)
- [8. 示例代码](#8-示例代码)
- [9. 错误处理](#9-错误处理)
- [10. 时序说明](#10-时序说明)

---

## 1. 协议概述

本协议定义了主机与扫描笔设备通过USB CDC (Communication Device Class) 进行通讯的规范。协议支持以下功能：

- 设备参数配置（扫描模式、亮度等）
- 图像数据传输
- 坐标调整与读取
- 参数保存到非易失性存储

### 1.1 通讯模式

- **传输方式**：USB CDC串口
- **数据流向**：双向异步通讯
- **字节序**：小端序（Little-Endian）
- **数据编码**：二进制

---

## 2. 连接参数

### 2.1 串口配置

| 参数 | 值 | 说明 |
|------|-----|------|
| 波特率 | 3000000 | 3 Mbps |
| 数据位 | 8 | 8位数据 |
| 停止位 | 1 | 1位停止位 |
| 校验位 | None | 无校验 |
| 流控制 | None | 无流控 |

### 2.2 设备识别

设备通过USB CDC ACM接口枚举，VID/PID由具体设备定义。在Linux系统中通常显示为 `/dev/ttyACMx`，Windows下为 `COMx`。

---

## 3. 数据包格式

### 3.1 命令包格式

命令包由设备发送到主机，格式简洁：

```
+--------+--------+--------+--------+
| CMD_ID | PARAM1 | PARAM2 | ...    |
+--------+--------+--------+--------+
  1 byte   0-N bytes (根据命令而定)
```

- **CMD_ID**：命令标识符（1字节）
- **PARAM**：命令参数（长度根据命令类型而定）

### 3.2 图像数据包格式

图像数据包从设备发送到主机：

```
+--------+--------+--------+--------+--------+--------+
| MAGIC (4 bytes)  | SIZE (4 bytes)   | BMP DATA        |
+--------+--------+--------+--------+--------+--------+
  0x494D4743         图像大小(字节)      BMP图像数据
  ("IMGC")           Little-Endian
```

- **MAGIC**：魔术字 `0x494D4743` ("IMGC"，小端序)
- **SIZE**：BMP图像数据大小（4字节，小端序）
- **BMP DATA**：完整的BMP格式图像数据

---

## 4. 命令格式

### 4.1 命令列表

| 命令码 | 命令名称 | 参数长度 | 功能描述 |
|--------|----------|----------|----------|
| 0xA1 | SET_MODE | 1 byte | 设置扫描模式 |
| 0xA2 | SET_BRIGHTNESS | 1 byte | 设置图像亮度 |
| 0xA3 | ADJUST_COORD | 1 byte | 调整图像坐标 |
| 0xA4 | GET_COORD | 0 byte | 获取当前坐标 |
| 0xA5 | SET_COORD | 4 bytes | 设置绝对坐标 |
| 0xA6 | SAVE_PARAMS | 0 byte | 保存参数到闪存 |
| 0xA7 | GET_BRIGHTNESS | 0 byte | 获取当前亮度 |

---

## 5. 响应格式

### 5.1 响应列表

| 响应码 | 响应名称 | 数据长度 | 功能描述 |
|--------|----------|----------|----------|
| 0xC1 | RESP_COORD | 5 bytes | 坐标响应 |
| 0xC2 | RESP_SAVE_RESULT | 2 bytes | 保存结果响应 |
| 0xC3 | RESP_BRIGHTNESS | 2 bytes | 亮度响应 |

### 5.2 响应数据格式

#### 5.2.1 坐标响应 (0xC1)

```
+--------+--------+--------+--------+--------+
| 0xC1   | X_LOW  | X_HIGH | Y_LOW  | Y_HIGH |
+--------+--------+--------+--------+--------+
  1 byte   1 byte   1 byte   1 byte   1 byte
```

- **X坐标**：有符号16位整数（范围：-32768 ~ 32767）
  - X = (X_HIGH << 8) | X_LOW（小端序）
- **Y坐标**：有符号16位整数（范围：-32768 ~ 32767）
  - Y = (Y_HIGH << 8) | Y_LOW（小端序）

#### 5.2.2 保存结果响应 (0xC2)

```
+--------+--------+
| 0xC2   | RESULT |
+--------+--------+
  1 byte   1 byte
```

- **RESULT**：保存结果
  - `0x00` - 保存成功
  - `0x01` - 保存失败

#### 5.2.3 亮度响应 (0xC3)

```
+--------+--------+
| 0xC3   | VALUE  |
+--------+--------+
  1 byte   1 byte
```

- **VALUE**：亮度值（范围：0 ~ 100）

---

## 6. 命令详细说明

### 6.1 设置扫描模式 (0xA1)

**功能**：设置设备的扫描工作模式

**命令格式**：
```
+------+------+
| 0xA1 | MODE |
+------+------+
```

**参数说明**：

| MODE值 | 模式名称 | 说明 |
|--------|----------|------|
| 0x00 | SINGLELINE | 单行模式，退出校准状态 |
| 0x01 | MULTILINE | 多行模式，退出校准状态 |
| 0x04 | DEBUG | 调试模式，进入校准状态 |
| 0x06 | ADJUST | 调整模式，进入校准状态 |

**响应**：无直接响应

**示例**：
```python
# 进入调整模式
command = bytes([0xA1, 0x06])
serial_port.write(command)
```

---

### 6.2 设置图像亮度 (0xA2)

**功能**：设置图像采集的亮度参数

**命令格式**：
```
+------+------------+
| 0xA2 | BRIGHTNESS |
+------+------------+
```

**参数说明**：
- **BRIGHTNESS**：亮度值（1字节，范围：0 ~ 100）
  - 0 = 最暗
  - 100 = 最亮

**响应**：无直接响应

**示例**：
```python
# 设置亮度为75%
brightness = 75
command = bytes([0xA2, brightness])
serial_port.write(command)
```

---

### 6.3 调整图像坐标 (0xA3)

**功能**：按指定方向微调图像采集坐标（步进调整）

**命令格式**：
```
+------+-----------+
| 0xA3 | DIRECTION |
+------+-----------+
```

**参数说明**：

| DIRECTION值 | 方向 | 说明 |
|-------------|------|------|
| 0x00 | Y_UP | Y坐标增加 |
| 0x01 | Y_DOWN | Y坐标减少 |
| 0x02 | X_LEFT | X坐标减少 |
| 0x03 | X_RIGHT | X坐标增加 |

**响应**：设备会自动发送坐标响应 (0xC1)

**示例**：
```python
# 向上调整Y坐标
command = bytes([0xA3, 0x00])
serial_port.write(command)

# 接收坐标响应
response = serial_port.read(5)
if response[0] == 0xC1:
    x = struct.unpack('<h', response[1:3])[0]
    y = struct.unpack('<h', response[3:5])[0]
    print(f"New coordinates: X={x}, Y={y}")
```

---

### 6.4 获取当前坐标 (0xA4)

**功能**：查询设备当前的图像采集坐标

**命令格式**：
```
+------+
| 0xA4 |
+------+
```

**参数说明**：无参数

**响应**：设备发送坐标响应 (0xC1)

**示例**：
```python
# 查询坐标
command = bytes([0xA4])
serial_port.write(command)

# 接收坐标响应
response = serial_port.read(5)
if response[0] == 0xC1:
    x = struct.unpack('<h', response[1:3])[0]
    y = struct.unpack('<h', response[3:5])[0]
    print(f"Current coordinates: X={x}, Y={y}")
```

---

### 6.5 设置绝对坐标 (0xA5)

**功能**：直接设置图像采集的绝对坐标值

**命令格式**：
```
+------+-------+-------+-------+-------+
| 0xA5 | X_LOW | X_HIGH| Y_LOW | Y_HIGH|
+------+-------+-------+-------+-------+
```

**参数说明**：
- **X坐标**：有符号16位整数（-32768 ~ 32767）
  - X_LOW：X坐标低字节
  - X_HIGH：X坐标高字节
- **Y坐标**：有符号16位整数（-32768 ~ 32767）
  - Y_LOW：Y坐标低字节
  - Y_HIGH：Y坐标高字节

**响应**：无直接响应（可发送0xA4查询确认）

**示例**：
```python
import struct

# 设置坐标为 X=100, Y=-50
x = 100
y = -50

x_bytes = struct.pack('<h', x)  # 小端序打包
y_bytes = struct.pack('<h', y)

command = bytes([0xA5]) + x_bytes + y_bytes
serial_port.write(command)
```

---

### 6.6 保存参数到闪存 (0xA6)

**功能**：将当前的所有参数（亮度、坐标等）保存到设备的非易失性存储器

**命令格式**：
```
+------+
| 0xA6 |
+------+
```

**参数说明**：无参数

**响应**：设备发送保存结果响应 (0xC2)

**示例**：
```python
# 发送保存命令
command = bytes([0xA6])
serial_port.write(command)

# 接收保存结果
response = serial_port.read(2)
if response[0] == 0xC2:
    if response[1] == 0x00:
        print("Parameters saved successfully")
    else:
        print("Failed to save parameters")
```

---

### 6.7 获取当前亮度 (0xA7)

**功能**：查询设备当前的亮度设置

**命令格式**：
```
+------+
| 0xA7 |
+------+
```

**参数说明**：无参数

**响应**：设备发送亮度响应 (0xC3)

**示例**：
```python
# 查询亮度
command = bytes([0xA7])
serial_port.write(command)

# 接收亮度响应
response = serial_port.read(2)
if response[0] == 0xC3:
    brightness = response[1]
    print(f"Current brightness: {brightness}%")
```

---

## 7. 图像传输协议

### 7.1 图像数据格式

设备以BMP格式发送图像数据，包含完整的BMP文件头和像素数据。

**BMP格式**：
- 颜色深度：8位灰度
- 调色板：256色灰度调色板
- 像素排列：从下到上，从左到右（标准BMP格式）
- 行对齐：每行像素数据对齐到4字节边界

### 7.2 图像包结构

```
+------------------+------------------+------------------+
| 包头（8字节）      | BMP数据           |                  |
+------------------+------------------+------------------+
| MAGIC | SIZE     | BMP Header       | Pixel Data       |
| 4B    | 4B       | 54B + Palette    | Variable         |
+------------------+------------------+------------------+
```

### 7.3 接收图像的流程

1. **检测魔术字**：循环读取字节，查找魔术字 `0x494D4743` ("IMGC")
2. **读取大小**：读取4字节图像大小（小端序）
3. **接收数据**：根据大小读取完整的BMP数据
4. **验证数据**：检查BMP头部和数据完整性
5. **保存/显示**：处理图像数据

### 7.4 图像接收示例

```python
import struct

def receive_image(serial_port):
    # 1. 查找魔术字
    MAGIC = 0x494D4743
    buffer = bytearray()

    while True:
        byte = serial_port.read(1)
        if not byte:
            continue

        buffer.append(byte[0])
        if len(buffer) > 4:
            buffer.pop(0)

        if len(buffer) == 4:
            magic = struct.unpack('<I', bytes(buffer))[0]
            if magic == MAGIC:
                break

    # 2. 读取图像大小
    size_bytes = serial_port.read(4)
    size = struct.unpack('<I', size_bytes)[0]

    # 3. 接收BMP数据
    bmp_data = bytearray()
    remaining = size

    while remaining > 0:
        chunk = serial_port.read(min(remaining, 4096))
        if not chunk:
            break
        bmp_data.extend(chunk)
        remaining -= len(chunk)

    # 4. 验证完整性
    if len(bmp_data) != size:
        raise Exception(f"Incomplete data: expected {size}, got {len(bmp_data)}")

    return bytes(bmp_data)
```

---

## 8. 示例代码

### 8.1 Python完整示例

```python
#!/usr/bin/env python3
import serial
import struct
import time

class ScanDevice:
    """扫描设备通讯类"""

    # 命令定义
    CMD_SET_MODE = 0xA1
    CMD_SET_BRIGHTNESS = 0xA2
    CMD_ADJUST_COORD = 0xA3
    CMD_GET_COORD = 0xA4
    CMD_SET_COORD = 0xA5
    CMD_SAVE_PARAMS = 0xA6
    CMD_GET_BRIGHTNESS = 0xA7

    # 响应定义
    RESP_COORD = 0xC1
    RESP_SAVE_RESULT = 0xC2
    RESP_BRIGHTNESS = 0xC3

    # 模式定义
    MODE_SINGLELINE = 0x00
    MODE_MULTILINE = 0x01
    MODE_DEBUG = 0x04
    MODE_ADJUST = 0x06

    def __init__(self, port, baudrate=3000000):
        """初始化设备连接"""
        self.serial = serial.Serial(
            port=port,
            baudrate=baudrate,
            timeout=1
        )

    def set_mode(self, mode):
        """设置扫描模式"""
        cmd = bytes([self.CMD_SET_MODE, mode])
        self.serial.write(cmd)

    def set_brightness(self, brightness):
        """设置亮度 (0-100)"""
        brightness = max(0, min(100, brightness))
        cmd = bytes([self.CMD_SET_BRIGHTNESS, brightness])
        self.serial.write(cmd)

    def get_brightness(self):
        """获取当前亮度"""
        cmd = bytes([self.CMD_GET_BRIGHTNESS])
        self.serial.write(cmd)

        # 等待响应
        response = self.serial.read(2)
        if len(response) == 2 and response[0] == self.RESP_BRIGHTNESS:
            return response[1]
        return None

    def get_coordinates(self):
        """获取当前坐标"""
        cmd = bytes([self.CMD_GET_COORD])
        self.serial.write(cmd)

        # 等待响应
        response = self.serial.read(5)
        if len(response) == 5 and response[0] == self.RESP_COORD:
            x = struct.unpack('<h', response[1:3])[0]
            y = struct.unpack('<h', response[3:5])[0]
            return (x, y)
        return None

    def set_coordinates(self, x, y):
        """设置绝对坐标"""
        x_bytes = struct.pack('<h', x)
        y_bytes = struct.pack('<h', y)
        cmd = bytes([self.CMD_SET_COORD]) + x_bytes + y_bytes
        self.serial.write(cmd)

    def adjust_coordinate(self, direction):
        """调整坐标
        direction: 0=Y_UP, 1=Y_DOWN, 2=X_LEFT, 3=X_RIGHT
        """
        cmd = bytes([self.CMD_ADJUST_COORD, direction])
        self.serial.write(cmd)

        # 等待坐标响应
        time.sleep(0.1)
        response = self.serial.read(5)
        if len(response) == 5 and response[0] == self.RESP_COORD:
            x = struct.unpack('<h', response[1:3])[0]
            y = struct.unpack('<h', response[3:5])[0]
            return (x, y)
        return None

    def save_parameters(self):
        """保存参数到闪存"""
        cmd = bytes([self.CMD_SAVE_PARAMS])
        self.serial.write(cmd)

        # 等待保存结果
        response = self.serial.read(2)
        if len(response) == 2 and response[0] == self.RESP_SAVE_RESULT:
            return response[1] == 0x00  # 0x00表示成功
        return False

    def receive_image(self):
        """接收图像数据"""
        MAGIC = 0x494D4743

        # 查找魔术字
        buffer = bytearray()
        for _ in range(10000):  # 最多搜索10000字节
            byte = self.serial.read(1)
            if not byte:
                continue

            buffer.append(byte[0])
            if len(buffer) > 4:
                buffer.pop(0)

            if len(buffer) == 4:
                magic = struct.unpack('<I', bytes(buffer))[0]
                if magic == MAGIC:
                    break
        else:
            raise Exception("Image magic not found")

        # 读取大小
        size_bytes = self.serial.read(4)
        if len(size_bytes) != 4:
            raise Exception("Failed to read image size")

        size = struct.unpack('<I', size_bytes)[0]

        # 读取BMP数据
        bmp_data = bytearray()
        remaining = size

        while remaining > 0:
            chunk = self.serial.read(min(remaining, 4096))
            if not chunk:
                raise Exception("Timeout receiving image data")
            bmp_data.extend(chunk)
            remaining -= len(chunk)

        return bytes(bmp_data)

    def close(self):
        """关闭连接"""
        if self.serial and self.serial.is_open:
            self.serial.close()


# 使用示例
if __name__ == "__main__":
    # 连接设备
    device = ScanDevice("/dev/ttyACM0")

    try:
        # 进入调整模式
        device.set_mode(device.MODE_ADJUST)
        print("Entered adjust mode")

        # 获取当前亮度
        brightness = device.get_brightness()
        print(f"Current brightness: {brightness}%")

        # 设置亮度
        device.set_brightness(80)
        print("Set brightness to 80%")

        # 获取坐标
        coords = device.get_coordinates()
        if coords:
            print(f"Current coordinates: X={coords[0]}, Y={coords[1]}")

        # 调整坐标
        new_coords = device.adjust_coordinate(0)  # Y_UP
        if new_coords:
            print(f"Adjusted coordinates: X={new_coords[0]}, Y={new_coords[1]}")

        # 保存参数
        if device.save_parameters():
            print("Parameters saved successfully")
        else:
            print("Failed to save parameters")

        # 接收图像
        print("Waiting for image...")
        bmp_data = device.receive_image()

        # 保存图像
        with open("captured_image.bmp", "wb") as f:
            f.write(bmp_data)
        print(f"Image saved: {len(bmp_data)} bytes")

    finally:
        device.close()
```

### 8.2 C语言示例

```c
#include <stdio.h>
#include <stdint.h>
#include <string.h>

// 命令定义
#define CMD_SET_MODE        0xA1
#define CMD_SET_BRIGHTNESS  0xA2
#define CMD_ADJUST_COORD    0xA3
#define CMD_GET_COORD       0xA4
#define CMD_SET_COORD       0xA5
#define CMD_SAVE_PARAMS     0xA6
#define CMD_GET_BRIGHTNESS  0xA7

// 响应定义
#define RESP_COORD          0xC1
#define RESP_SAVE_RESULT    0xC2
#define RESP_BRIGHTNESS     0xC3

// 设置亮度
void set_brightness(int fd, uint8_t brightness) {
    uint8_t cmd[2] = {CMD_SET_BRIGHTNESS, brightness};
    write(fd, cmd, sizeof(cmd));
}

// 获取坐标
int get_coordinates(int fd, int16_t *x, int16_t *y) {
    uint8_t cmd = CMD_GET_COORD;
    uint8_t response[5];

    write(fd, &cmd, 1);

    if (read(fd, response, 5) == 5 && response[0] == RESP_COORD) {
        *x = (int16_t)(response[1] | (response[2] << 8));
        *y = (int16_t)(response[3] | (response[4] << 8));
        return 1;
    }

    return 0;
}

// 设置坐标
void set_coordinates(int fd, int16_t x, int16_t y) {
    uint8_t cmd[5];
    cmd[0] = CMD_SET_COORD;
    cmd[1] = x & 0xFF;
    cmd[2] = (x >> 8) & 0xFF;
    cmd[3] = y & 0xFF;
    cmd[4] = (y >> 8) & 0xFF;

    write(fd, cmd, sizeof(cmd));
}

// 保存参数
int save_parameters(int fd) {
    uint8_t cmd = CMD_SAVE_PARAMS;
    uint8_t response[2];

    write(fd, &cmd, 1);

    if (read(fd, response, 2) == 2 && response[0] == RESP_SAVE_RESULT) {
        return response[1] == 0x00;
    }

    return 0;
}
```

---

## 9. 错误处理

### 9.1 常见错误及处理

| 错误类型 | 可能原因 | 处理方法 |
|----------|----------|----------|
| 无法打开串口 | 设备未连接/权限不足 | 检查设备连接，添加用户到dialout组 |
| 超时无响应 | 设备忙/命令不支持 | 增加超时时间，检查命令格式 |
| 数据不完整 | 传输中断/缓冲区溢出 | 重新请求数据，增加缓冲区 |
| 魔术字错误 | 数据未对齐/传输错误 | 重新同步，清空缓冲区 |
| 保存失败 | 闪存写入失败 | 检查设备状态，重试操作 |

### 9.2 超时建议

| 操作类型 | 建议超时 |
|----------|----------|
| 命令发送 | 100ms |
| 响应接收 | 500ms |
| 图像接收 | 5s（根据图像大小） |
| 参数保存 | 3s |

### 9.3 重试策略

- **命令发送**：失败后延迟50ms重试，最多3次
- **图像接收**：超时后重新同步魔术字
- **参数保存**：失败后等待1秒重试，最多2次

---

## 10. 时序说明

### 10.1 参数设置时序

```
主机                    设备
  |                      |
  |--- SET_BRIGHTNESS -->|
  |                      | (设置亮度)
  |                      |
  |--- GET_BRIGHTNESS -->|
  |                      |
  |<-- RESP_BRIGHTNESS --|
  |                      |
```

### 10.2 坐标调整时序

```
主机                    设备
  |                      |
  |--- ADJUST_COORD ---->|
  |                      | (调整坐标)
  |<-- RESP_COORD -------|
  |                      |
```

### 10.3 参数保存时序

```
主机                    设备
  |                      |
  |--- SAVE_PARAMS ----->|
  |                      | (写入闪存)
  |                      | (可能需要1-2秒)
  |<-- RESP_SAVE_RESULT -|
  |                      |
```

### 10.4 图像接收时序

```
主机                    设备
  |                      |
  |--- SET_MODE(ADJUST)->| (进入调试模式)
  |                      |
  |                      | (设备开始采集图像)
  |                      |
  |<------ MAGIC --------|
  |<------ SIZE ---------|
  |<------ BMP DATA -----|
  |                      |
  | (继续接收更多图像)    |
  |<------ MAGIC --------|
  |<------ SIZE ---------|
  |<------ BMP DATA -----|
  |                      |
```

---

## 附录 A：常量定义汇总

### A.1 命令码

```python
CMD_SET_MODE        = 0xA1
CMD_SET_BRIGHTNESS  = 0xA2
CMD_ADJUST_COORD    = 0xA3
CMD_GET_COORD       = 0xA4
CMD_SET_COORD       = 0xA5
CMD_SAVE_PARAMS     = 0xA6
CMD_GET_BRIGHTNESS  = 0xA7
```

### A.2 响应码

```python
RESP_COORD          = 0xC1
RESP_SAVE_RESULT    = 0xC2
RESP_BRIGHTNESS     = 0xC3
```

### A.3 扫描模式

```python
MODE_SINGLELINE     = 0x00
MODE_MULTILINE      = 0x01
MODE_DEBUG          = 0x04
MODE_ADJUST         = 0x06
```

### A.4 坐标方向

```python
COORD_Y_UP          = 0x00
COORD_Y_DOWN        = 0x01
COORD_X_LEFT        = 0x02
COORD_X_RIGHT       = 0x03
```

### A.5 保存结果

```python
SAVE_SUCCESS        = 0x00
SAVE_FAIL           = 0x01
```

---

## 附录 B：测试检查清单

### B.1 连接测试

- [ ] 设备正确枚举为CDC设备
- [ ] 串口可以正常打开
- [ ] 波特率设置正确（3000000）

### B.2 命令测试

- [ ] 设置扫描模式成功
- [ ] 设置亮度并验证
- [ ] 获取坐标响应正确
- [ ] 设置坐标并验证
- [ ] 调整坐标响应正确
- [ ] 保存参数成功

### B.3 图像测试

- [ ] 能接收到完整图像
- [ ] 图像魔术字正确
- [ ] 图像大小与实际一致
- [ ] BMP格式正确可打开

### B.4 异常测试

- [ ] 设备断开能正确检测
- [ ] 超时能正确处理
- [ ] 无效命令能被忽略
- [ ] 重连能正常工作

---

## 附录 C：FAQ

**Q1: 为什么使用3Mbps波特率？**
A: 为了快速传输图像数据。典型640x480灰度图约300KB，在3Mbps下传输约1秒。

**Q2: 坐标的单位是什么？**
A: 坐标单位由设备定义，通常为像素或物理距离单位。具体含义请参考设备文档。

**Q3: 保存参数会保存哪些内容？**
A: 通常包括亮度、坐标等用户可配置的参数。具体内容由设备固件决定。

**Q4: 设备会主动发送数据吗？**
A: 是的。在调试/调整模式下，设备会主动发送图像数据。坐标调整后也会主动发送坐标响应。

**Q5: 如何处理图像接收超时？**
A: 清空接收缓冲区，重新同步魔术字。如果持续超时，检查USB连接和设备状态。

---

## 版本历史

| 版本 | 日期 | 修改内容 |
|------|------|----------|
| 1.0 | 2025-12-16 | 初始版本 |

---

**文档结束**
