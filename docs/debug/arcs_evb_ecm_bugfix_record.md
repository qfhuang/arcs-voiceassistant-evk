# arcs-evb ECM Debug 收敛记录

## 1. 目标

将 `apps/arcs-evb` 的 4G 链路从原先的 `USB AT + lisa_modem` 数据面切换为：

- 控制面：`USB AT`
- 数据面：`USB ECM + lwIP + BSD socket`

同时把这轮排查里验证有效的修复保留下来，把临时 workaround 和 debug 接线清掉，形成可直接合入的最小修改集。

## 2. 最终保留的修改

### 2.1 ECM 模式切换与资源配置

保留文件：

- `apps/arcs-evb/Kconfig.net`
- `apps/arcs-evb/prj.conf`
- `arcs-sdk/soc/arcs/hal/chip/arcs/include/net/lwipopts.h`

作用：

- 将 4G 描述明确为 `EC801E USB ECM`
- 打开 `CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF`
- ECM 使能时单独覆盖 `PBUF_POOL_BUFSIZE=1700`

原因：

- CherryUSB ECM host 驱动要求 `PBUF_POOL_BUFSIZE > 1600`
- 不单独调大该值时，`usbh_lwip.c` 会直接编译报错

### 2.2 EC801E USB ECM 启动接管

保留文件：

- `src/system/modem_usb_at_init.c`

作用：

- 初始化 USB Host 与 lwIP core
- 通过 USB AT 检查并修正 `AT+QCFG="usbnet",1`
- 通过 USB AT 检查并修正 `AT+QCFG="nat",1`
- 通过 `AT+QNETDEVCTL=3,1,1` 拉起 ECM 数据通道
- 等待 `g_cdc_ecm_netif` 获得 IPv4
- 将 ECM 链路状态同步到 `netdev_lwip`
- 发布统一网络事件

本轮额外收敛：

- `netif ready` 判定不再死盯 `dhcp_supplied_address()`
- 改为 `netif up + link up + has IPv4`
- 增加 `30s` 掉线宽限，避免 ECM 短抖动时误发断网事件
- 增加 `ECM not ready: ...` 诊断日志，便于后续判断是假掉线还是真掉线

### 2.3 通用网络状态兼容

保留文件：

- `src/framework/pdk_msg.h`
- `src/category/comm/msgs/pdk_wifi_msg.c`

作用：

- 增加 `PDK_MSG_SYSTEM_NETWORK_DISCONNECTED`
- 让 ECM 链路变化可以复用现有的网络状态处理逻辑
- 保持 `wifi_connected` 这个历史字段在 ECM 模式下也能表达“通用网络已就绪/已断开”

### 2.4 只烧录 bin 时的云配置补偿

保留文件：

- `src/category/comm/app_datas.c`

背景：

- 当前实测烧录流程只更新 `arcs-evb.bin`
- `romfs` 资源不会同步更新

作用：

- 为 `host`
- `token_url`
- `port`
- `scheme`

提供默认值，避免运行时依赖未同步的 `config.ini`

### 2.5 ECM 下 HTTPS/HTTP/WS 报文污染根因修复

保留文件：

- `arcs-sdk/modules/chryusb/platform/lwip/usbh_lwip.c`

根因：

- ECM RX 路径把 USB 共享接收 buffer 以 `PBUF_REF` 方式直接交给 lwIP
- 后续 URB 会复用同一块 USB RX buffer
- 上层 TCP/TLS/WS 还没消费完旧数据时，payload 已被后续包覆盖

表现：

- token HTTP 偶发失败
- HTTPS 访问异常
- websocket / MCP / session 报文被污染

修复：

- 不再把共享 RX buffer 直接透传给 lwIP
- 改为分配 `PBUF_RAM`
- 先 copy 到独立 pbuf，再交给 lwIP

说明：

- 这是整轮排查中最关键的根因修复
- 没有这个修复，很多上层 workaround 都只是掩盖症状

### 2.6 4G ECM 弱网容忍度调优

保留文件：

- `arcs-sdk/components/lisa_websocket/lisa_websocket.c`
- `arcs-sdk/modules/httpclient/Kconfig`
- `arcs-sdk/modules/httpclient/src/API/HTTPClient.c`
- `apps/arcs-evb/prj.conf`

作用：

- websocket 心跳不再只盯 `pong`，任何入站帧都计为 RX activity
- websocket 发送循环增加接收 drain，减少“收到了数据但来不及处理”的误判
- `ping/pong timeout` 调整为 `15000ms`
- `ping/pong retry` 调整为 `8`
- 旧 `HTTPClient` 的单次 `recv()` 超时改为可配置
- `arcs-evb` 上把 `HTTPClient recv timeout` 调整为 `3000ms`

对应问题：

- ECM/4G 链路抖动下 websocket 容易误报 `recv websocket pong msg timeout`
- HTTP 音频下载场景容易出现 `recv timeout and retry`

### 2.7 语音上行时延与 TX 队列压力调优

保留文件：

- `src/server/lschat_server/pdk_cloud.c`

作用：

- 预缓存 PCM 从约 `1.5s` 收敛到 `500ms`
- ICO 音频不再攒到 `1200B` 才发
- 但也不采用“每 20ms 一个极小包立即发”的激进策略
- 最终改为约 `320B` 一批发送，兼顾首个 IAT 时延和 websocket TX 队列压力

对应问题：

- 说话到屏幕显示第一个 `iat` 字偏慢
- 调整过于激进时，本地 websocket TX 队列会被塞满，日志出现
  `queue has more data, ignore this frame`
- 队列拥塞后会继续触发 `send bin faild(ret=-1)`，最终导致 session 被提前 `finish`

### 2.8 QR Code 下载恢复直接走 HTTPS

保留文件：

- `apps-ui/apps/llm/models/model_qrcode.c`

作用：

- 去掉“把 HTTPS URL 强行改成 HTTP”的临时 workaround
- 保持二维码图片下载继续直接使用原始 URL
- 顺手补了一层 URL 长度检查，避免直接 `strcpy`

说明：

- 这个修改本质上是对临时绕行方案的清理
- 在 `usbh_lwip.c` 根因修复后，继续强行降级到 HTTP 就没有必要了

## 3. 已回退或不再保留的修改

以下内容属于排查期临时方案，已确认不应进入最终合入范围：

- `modules/lschat/src/conns/lsc_conn.c`
  - token 获取绕过 `lisa_http/httpclient` 改走 `coreHTTP`
- `modules/lschat/src/lsc_core.c`
  - 临时增加 `Connection: close`
- `arcs-sdk/components/lisa_http/lisa_http.c`
  - 排查期补丁，不是最终主链路修复
- `arcs-sdk/components/lisa_modem/at_client.c`
- `arcs-sdk/components/lisa_modem/at_uart.c`
  - 临时日志增强
- `apps/arcs-evb/romfs/image/zh-CN/config.ini`
  - 为了本地验证临时改资源，不适合作为最终依赖
- `apps/arcs-evb/pdk_player.c`
  - 断网提示音联动，不属于 ECM 修复主链路
- `src/shell/cmd/CMakeLists.txt`
  - `speed_test.c` 命令注册，仅用于调试

说明：

- `HTTPClient` 当前保留的只有“可配置 recv timeout”这组最小改动
- 之前为了排查加过的大量头解析/日志增强，不保留

## 4. 验证结论

关键日志参考：

- `logs/ecm_debug_5.txt`
  - `usbh_lwip.c` 修复前，HTTPS/WS 链路仍不稳定
- `logs/ecm_debug_6.txt`
  - 修复后，token / websocket / MCP 主链路基本恢复
- `logs/ecm_debug_7.txt`
  - 进一步暴露出 websocket 心跳误判、音频上行慢、TX 队列拥塞等问题

本轮收敛后的判断：

- HTTPS/WS 报文污染的根因是 `usbh_lwip.c`
- websocket 心跳误判需要保留 RX activity 逻辑修复
- 语音上行既要降低首包等待，也要控制发送频率，不能简单改成极小包立刻发

## 5. 建议合入范围

建议合入文件：

- `apps/arcs-evb/Kconfig.net`
- `apps/arcs-evb/prj.conf`
- `apps-ui/apps/llm/models/model_qrcode.c`
- `arcs-sdk/components/lisa_websocket/lisa_websocket.c`
- `arcs-sdk/modules/chryusb/platform/lwip/usbh_lwip.c`
- `arcs-sdk/modules/httpclient/Kconfig`
- `arcs-sdk/modules/httpclient/src/API/HTTPClient.c`
- `arcs-sdk/soc/arcs/hal/chip/arcs/include/net/lwipopts.h`
- `src/category/comm/app_datas.c`
- `src/category/comm/msgs/pdk_wifi_msg.c`
- `src/framework/pdk_msg.h`
- `src/server/lschat_server/pdk_cloud.c`
- `src/system/modem_usb_at_init.c`

## 6. 构建验证

验证命令：

- `CCACHE_DIR=/tmp/ccache CCACHE_TEMPDIR=/tmp/ccache-tmp ./build.sh -S ./apps/arcs-evb`

验证结果：

- 全量编译通过
- 成功链接 `arcs-evb`
- 成功生成 `build/arcs-evb.bin`

当前验证产物：

- `build/arcs-evb.bin`

