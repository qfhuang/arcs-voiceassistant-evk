# 3.2 网络模块集成测试设计

**日期**: 2026-03-12（最后更新：2026-03-13）
**范围**: `apps/sunra-e-bike/tools/at_test.py`
**协议参考**: AT 命令集 §3.2（4G 网络模块）

---

## 背景

现有 `run_auto_tests()` 中的 MQTT/网络测试全为负向测试（无连接时的错误路径），未覆盖：

- WiFi 联网后的 `+NETSTATE` URC（状态变化主动上报）
- `AT+HTTPREQ` 真实 HTTP 请求 + `+HTTPRESP` URC
- MQTT 完整端到端回环：连接 → 订阅 → 发布 → 接收 `+MQTTRECV` URC → QoS=1 发布 + `+MQTTPUBACK` URC → 取消订阅 → 断开

目标：在现有 `run_auto_tests()` 末尾追加「网络集成测试」段，通过真实 WiFi 连接验证协议 §3.2 的正向路径。当前无 4G 模块，使用 WiFi 替代。

---

## 协议格式（从 at_cmd_net.c 确认）

| URC | 格式 |
|-----|------|
| `+NETSTATE` (state=0) | `\r\n+NETSTATE:0\r\n` |
| `+NETSTATE` (state≥1) | `\r\n+NETSTATE:state,rssi\r\n`（如 `+NETSTATE:2,0`）|
| `+HTTPRESP` | `\r\n+HTTPRESP:req_id,status,content_len\r\n` |
| `+MQTTSTATE` 成功 | `\r\n+MQTTSTATE:link_id,1\r\n` |
| `+MQTTSTATE` 断开 | `\r\n+MQTTSTATE:link_id,0\r\n` |
| `+MQTTSTATE` 错误 | `\r\n+MQTTSTATE:link_id,2,error_code\r\n` |
| `+MQTTRECV` | `\r\n+MQTTRECV:link_id,"topic",len,"message"\r\n` |
| `+MQTTPUBACK` | `\r\n+MQTTPUBACK:link_id,msg_id\r\n` |

**重要**：所有 URC 格式字符串必须包含尾部 `\r\n`，否则 ATTester 的 `_process_buf` 按 `\r\n` 分行时末行会滞留在 `_rx_buf` 中永不处理。（已修复：`at_cmd_net.c` 中 `+NETSTATE`/`+MQTTSTATE`/`+MQTTRECV`/`+MQTTPUBACK` 均已补尾部 `\r\n`）

WiFi IP 就绪时 state=2，检测条件为：响应行以 `+NETSTATE:2` 开头（兼容后续 `,rssi` 字段）。

---

## 前提确认

从 `at_cmd_net.c` ebus 事件处理确认：

- `on_wifi_ip_got` → `send_netstate_urc(2, 0)` — WiFi 获得 IP 时 state=2
- `on_wifi_disconnected` → `send_netstate_urc(3, 0)` — WiFi 断开时 state=3
- **`AT+NETSTATE?` 返回 `+NETSTATE:2,x` 即代表 WiFi 联网就绪**
- MQTT 在 lwIP socket 层实现，与底层网络接口（WiFi/4G）无关

**固件 Bug 修复（实现期间发现）**：
- `cat_uart_adapter.c` 的 `cat_uart_process_task` 原用 `portMAX_DELAY` 无限等待，导致 HTTP/MQTT 等异步 URC 永远无法刷出到 UART。已改为 `pdMS_TO_TICKS(50)` 轮询。

MQTT loopback：MQTT 3.1.1 规范要求 broker 向包含发布者自身的所有匹配订阅者投递消息，HiveMQ 遵循此规范，本实现未抑制 loopback，回环测试可靠。公网 broker 回环延迟约 10-30s。

---

## URC 路由时序说明

`_process_buf` 逻辑（`with self._lock` 内）：

```
+ 开头 + response_event 未 set → 追加到 _response_lines（命令响应数据）
+ 开头 + response_event 已 set → 追加到 _urc_queue + 调用 on_urc（异步 URC）
```

本设计利用的异步 URC（`+MQTTSTATE`、`+HTTPRESP`、`+MQTTRECV`、`+MQTTPUBACK`）通常在 `OK` **之后**异步发送：

- `AT+MQTTCONN` → 立即 `OK`（FreeRTOS 任务已创建），TCP 握手完成后才发 `+MQTTSTATE:0,1`
- `AT+HTTPREQ` → 立即 `OK`（任务已创建），HTTP 完成后才发 `+HTTPRESP`
- `AT+MQTTPUB` → 立即 `OK`，broker 回传后才发 `+MQTTRECV`

**快速路径**：局域网 broker 响应极快，URC 可能在 `OK` 之前到达并被归入 `_response_lines`。实现中先在 `send()` 返回的 lines 中查找 URC，未找到再调 `wait_urc`。

**`wait_urc` 必须在 `send()` 返回后调用**，此时 `_response_event` 已 set，后续到达的 URC 正确进入 `_urc_queue`。

---

## 架构变更

### 1. ATTester — 新增字段和方法

**新增 import（文件顶部）：**
```python
import subprocess
import uuid
from collections import deque
```

**`__init__` 新增字段：**
```python
self._urc_queue = deque(maxlen=64)
self._urc_event = threading.Event()
```

**修改 `_process_buf` 中 URC 分支**（保持在原有 `with self._lock:` 块内）：

```python
elif text.startswith("+"):
    self._urc_queue.append(text)
    self._urc_event.set()          # set() 在锁内调用是安全的（非阻塞）
    if self.on_urc:
        self.on_urc(ts(), text)
    if self.on_rx_line:
        self.on_rx_line(ts(), text, "urc")
```

**新增 `wait_urc`：**
```python
def wait_urc(self, prefix, timeout=10.0):
    deadline = time.time() + timeout
    while True:
        with self._lock:
            for i, line in enumerate(self._urc_queue):
                if line.startswith(prefix):
                    del self._urc_queue[i]
                    return line
        remaining = deadline - time.time()
        if remaining <= 0:
            return None
        self._urc_event.wait(timeout=min(0.1, remaining))
        self._urc_event.clear()
```

**新增 `flush_urc_queue`：**
```python
def flush_urc_queue(self):
    with self._lock:
        self._urc_queue.clear()
    self._urc_event.clear()
```

### 2. WiFi 建立 — `setup_wifi_via_adb`

```python
def setup_wifi_via_adb(tester, ssid, pwd, timeout=60, force_reconnect=False):
    """通过 ADB 连接 WiFi，轮询 AT+NETSTATE? 等待 IP 就绪。
    force_reconnect=True：强制执行 adb wifi connect（忽略当前状态）。
    返回 (True, "+NETSTATE:2,x") 或 (False, "原因说明")。
    """
    # 先查当前状态；已联网则跳过重连（除非 force_reconnect）
    if not force_reconnect:
        ok, lines, _ = tester.send("AT+NETSTATE?", timeout=2)
        already_up = ok and lines and lines[0].startswith("+NETSTATE:2")
    else:
        already_up = False

    if not already_up:
        try:
            result = subprocess.run(
                ["adb", "shell", "wifi", "connect", ssid, pwd],
                capture_output=True, timeout=20,
            )
            if result.returncode != 0:
                return False, f"adb 返回 {result.returncode}: {result.stderr.decode(errors='replace')}"
        except FileNotFoundError:
            return False, "adb 未找到，请确认 adb 在 PATH 中"
        except subprocess.TimeoutExpired:
            return False, "adb 命令超时"

    lines = []
    deadline = time.time() + timeout
    while time.time() < deadline:
        ok, lines, got = tester.send("AT+NETSTATE?", timeout=2)
        if ok and lines and lines[0].startswith("+NETSTATE:2"):
            return True, lines[0]
        time.sleep(2)
    last = lines[0] if lines else "无响应"
    return False, f"WiFi {timeout}s 内未就绪（最后状态: {last}）"
```

### 3. `run_auto_tests` 签名变更

```python
def run_auto_tests(tester, log_fn, wifi_ssid=None, wifi_pwd=None,
                   mqtt_broker=None, http_url=None):
```

默认值为 None，向后兼容现有调用方（GUI 的 `run_auto_tests(self.tester, log_fn)` 仍正常工作，网络集成测试自动跳过）。

### 4. `run_cli_auto` 签名变更

```python
def run_cli_auto(port, baud=921600, wifi_ssid=None, wifi_pwd=None,
                 mqtt_broker=None, http_url=None):
    ...
    results = run_auto_tests(tester, log_fn, wifi_ssid=wifi_ssid,
                             wifi_pwd=wifi_pwd, mqtt_broker=mqtt_broker,
                             http_url=http_url)
```

### 5. CLI argparse

```
--wifi-ssid SSID         WiFi SSID（不传则跳过网络集成测试）
--wifi-pwd  PWD          WiFi 密码
--mqtt-broker HOST       MQTT broker 地址（默认 broker.hivemq.com）
--http-url  URL          HTTP 测试 URL（默认 http://httpbin.org/get）
```

---

## 测试流程（内部函数 `_run_network_tests`）

```python
def _run_network_tests():
    # 清理可能残留的 MQTT 连接
    tester.send("AT+MQTTDISC=0", timeout=5)
    tester.flush_urc_queue()

    # [WiFi 建立]
    ok_wifi, msg = setup_wifi_via_adb(tester, wifi_ssid, wifi_pwd or "")
    if not ok_wifi:
        log_fn(f"SKIP 网络集成测试: {msg}", None, "")
        return
    check("WiFi 已就绪", True, msg)

    # [+NETSTATE URC 测试] — ADB 强制断开/重连，验证状态变化主动上报
    tester.flush_urc_queue()
    subprocess.run(["adb", "shell", "wifi", "disconnect"], capture_output=True, timeout=5)
    netstate_urc = tester.wait_urc("+NETSTATE:", timeout=10)
    check("+NETSTATE 断开 URC 收到", netstate_urc is not None, netstate_urc or "超时")
    if netstate_urc:
        check("+NETSTATE 状态为3(断开)", "+NETSTATE:3" in netstate_urc, netstate_urc)

    tester.flush_urc_queue()
    subprocess.run(["adb", "shell", "wifi", "connect", wifi_ssid, wifi_pwd or ""],
                   capture_output=True, timeout=5)
    netstate_urc = tester.wait_urc("+NETSTATE:2", timeout=30)
    check("+NETSTATE 重连 URC 收到", netstate_urc is not None, netstate_urc or "超时")

    # [HTTP 测试]
    tester.flush_urc_queue()
    _http_url = http_url or "http://httpbin.org/get"
    ok, http_lines, _ = tester.send(f'AT+HTTPREQ=0,0,"{_http_url}"', timeout=5)
    check("HTTPREQ 命令接受", ok)

    # 快速路径：局域网响应极快，URC 可能已在 _response_lines 中
    urc = next((l for l in http_lines if l.startswith("+HTTPRESP:")), None)
    if urc is None:
        urc = tester.wait_urc("+HTTPRESP:", timeout=90)
    check("HTTPRESP URC 收到", urc is not None, urc or "超时")
    if urc:
        parts = urc[len("+HTTPRESP:"):].split(",", 2)
        status = int(parts[1]) if len(parts) >= 2 and parts[1].lstrip("-").isdigit() else -1
        clen   = int(parts[2]) if len(parts) >= 3 and parts[2].lstrip("-").isdigit() else -1
        check("HTTP status=200", status == 200, f"status={status}")
        check("HTTP content_len>0", clen > 0, f"content_len={clen}")

    # [MQTT 集成测试]
    uid = uuid.uuid4().hex[:8]
    topic = f"test/sunra/{uid}"
    client_id = f"sunra-{uid}"

    tester.send('AT+MQTTCFG=0,"ssl","0"')
    tester.send('AT+MQTTCFG=0,"clean","1"')

    # 连接
    tester.flush_urc_queue()
    _mqtt_host = mqtt_broker or "broker.hivemq.com"
    ok, conn_lines, _ = tester.send(
        f'AT+MQTTCONN=0,"{_mqtt_host}",1883,"{client_id}"', timeout=5)
    check("MQTTCONN 命令接受", ok)
    if not ok:
        return

    # 快速路径：局域网 broker 可能在 OK 之前发来 MQTTSTATE URC
    urc = next((l for l in conn_lines if l.startswith("+MQTTSTATE:0,")), None)
    if urc is None:
        urc = tester.wait_urc("+MQTTSTATE:0,", timeout=90)
    conn_ok = urc is not None and urc.startswith("+MQTTSTATE:0,1")
    check("MQTTSTATE:0,1 已连接", conn_ok, urc or "超时")
    if not conn_ok:
        tester.send("AT+MQTTDISC=0", timeout=5)
        return

    # 订阅
    ok, _, _ = tester.send(f'AT+MQTTSUB=0,"{topic}",0', timeout=5)
    check("MQTTSUB OK", ok)
    if not ok:
        tester.send("AT+MQTTDISC=0")
        return

    # QoS=0 发布 + 接收回环
    tester.flush_urc_queue()
    payload = f"hello-{uid}"
    ok, pub_lines, _ = tester.send(f'AT+MQTTPUB=0,"{topic}",0,0,"{payload}"', timeout=5)
    check("MQTTPUB OK", ok)
    urc = next((l for l in pub_lines if l.startswith("+MQTTRECV:")), None)
    if urc is None:
        urc = tester.wait_urc("+MQTTRECV:", timeout=30)
    check("MQTTRECV URC 收到", urc is not None, urc or "超时")
    if urc:
        check("MQTTRECV topic 正确", topic in urc, urc)
        check("MQTTRECV payload 正确", payload in urc, urc)

    # QoS=1 发布 + +MQTTPUBACK URC
    tester.flush_urc_queue()
    payload_qos1 = f"qos1-{uid}"
    ok, pub1_lines, _ = tester.send(f'AT+MQTTPUB=0,"{topic}",1,0,"{payload_qos1}"', timeout=5)
    check("MQTTPUB QoS=1 OK", ok)
    puback_urc = next((l for l in pub1_lines if l.startswith("+MQTTPUBACK:")), None)
    if puback_urc is None:
        puback_urc = tester.wait_urc("+MQTTPUBACK:", timeout=30)
    check("+MQTTPUBACK URC 收到", puback_urc is not None, puback_urc or "超时")

    # 取消订阅（显式验证）
    ok, _, _ = tester.send(f'AT+MQTTUNSUB=0,"{topic}"', timeout=5)
    check("MQTTUNSUB OK", ok)

    # 断开
    tester.flush_urc_queue()
    tester.send("AT+MQTTDISC=0", timeout=5)
    urc = tester.wait_urc("+MQTTSTATE:0,0", timeout=5)
    if urc is not None:
        check("MQTTSTATE:0,0 已断开", True, urc)
    else:
        log_fn("MQTTDISC 断开 URC 超时（告警，不计分）", None, "")
```

---

## 错误处理汇总

| 场景 | 处理 |
|------|------|
| adb 未找到 / 返回错误 / 超时 | SKIP 整段，return，不计 FAIL |
| WiFi 60s 未就绪 | SKIP 整段，return，不计 FAIL |
| HTTPREQ 命令返回 ERROR | FAIL，继续后续 MQTT 测试 |
| HTTPRESP 90s 超时 | FAIL |
| HTTP status≠200 或 content_len≤0 | FAIL |
| MQTTCONN 命令返回 ERROR | FAIL，return（跳过 MQTT 后续） |
| MQTTCONN 90s 未收到 `+MQTTSTATE:0,1` | FAIL，return |
| MQTTSUB 失败 | FAIL，MQTTDISC 后 return |
| MQTTRECV 30s 超时 | FAIL |
| MQTTPUBACK 30s 超时 | FAIL |
| MQTTDISC URC 5s 超时 | 告警（不计 PASS/FAIL） |
| +NETSTATE URC 10s 超时 | FAIL |
| +NETSTATE 重连 URC 30s 超时 | FAIL |

---

## 验证结果

| 环境 | HTTP | MQTT broker | 结果 |
|------|------|-------------|------|
| 局域网（Xiaomi_listenai_2.4G） | `http://192.168.32.159:8080/` | `192.168.32.159:1883` | 120/120 ✓ |
| 公网（listenai.com WiFi） | `http://httpbin.org/get` | `broker.hivemq.com:1883` | 120/120 ✓ |

---

## 文件变更清单

| 文件 | 变更内容 |
|------|---------|
| `apps/sunra-e-bike/tools/at_test.py` | 新增 import；`ATTester` 加 `_urc_queue`/`_urc_event`/`wait_urc`/`flush_urc_queue`；修改 `_process_buf` URC 分支；新增 `setup_wifi_via_adb`；`run_auto_tests` 加 `wifi_ssid`/`wifi_pwd`/`mqtt_broker`/`http_url` 参数；`run_cli_auto` 同步传参；argparse 加四个 `--wifi-*`/`--mqtt-broker`/`--http-url` 参数 |
| `apps/sunra-e-bike/tools/test_at_tester.py` | 新增 ATTester 单元测试（URC 队列、wait_urc、flush、process_buf、setup_wifi_via_adb 失败路径） |
| `arcs-sdk/modules/cAT/port/cat_uart_adapter.c` | `portMAX_DELAY` → `pdMS_TO_TICKS(50)`，修复 URC 不刷出 bug |
| `apps/sunra-e-bike/at_service/at_cmd_net.c` | `+NETSTATE`/`+MQTTSTATE`/`+MQTTRECV`/`+MQTTPUBACK` URC 补尾部 `\r\n` |
