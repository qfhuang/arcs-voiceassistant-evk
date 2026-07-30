Thinker ResNet18 与 RTSP 双核示例
================================

功能说明
--------

本示例面向 ``arcs_mini``，演示在同一固件中同时运行 RTSP 音视频推流和
LNN/Thinker 图像推理：

- AP Core 初始化 Thinker 和 ResNet18 模型，执行推理并返回结果。
- CP Core 运行摄像头、硬件 JPEG、音频、Wi-Fi、RTSP 和 LNN 预处理。
- 摄像头只由 CP 初始化一次。每个 YUYV 原始帧先按配置间隔抽帧送 LNN，
  再编码为 JPEG 供 RTSP 使用。
- AP/CP 通过 mailbox channel 6 通知，通过共享 IPC RAM 交换 tensor 和结果。

仓库中尚未包含客户坐姿检测模型，因此本示例默认使用现有 ResNet18 模型验证
双核合并链路。接入坐姿检测时，需要替换 AP 模型执行代码、模型文件、输入输出
定义及 CP 预处理，RTSP 和 IPC 框架可以保持不变。

运行架构
--------

.. code-block:: text

   AP Core
     Thinker runtime -> ResNet18 inference -> result in shared IPC
          ^                                      |
          | mailbox request                      | mailbox status
          |                                      v
   CP Core
     Camera YUYV -> LNN preprocess -> shared tensor
          |
          +------> hardware JPEG -> RTSP/RTP over Wi-Fi
          +------> audio capture -> G.711 u-law -> RTSP/RTP

当前 demo 在 RTSP 客户端进入 PLAY 后开始抓帧，因此推理与推流同步运行。若产品
要求没有 RTSP 客户端时也持续检测，应把摄像头抓帧改为独立 producer task，RTSP
消费最新 JPEG 帧。

内存与 Flash 布局
-----------------

.. code-block:: text

   CP WFRAM:  0x20000000 .. 0x20010000
   AP SRAM:   0x20010000 .. 0x20023000
   CP SRAM:   0x20023000 .. 0x20040000
   AP PSRAM:  0x28000000 .. 0x28700000
   CP PSRAM:  0x28800000 .. 0x29000000
   IPC RAM:   0x2004D000 .. 0x20050000
   APRAM:     0x20051000 .. 0x200B0000

   AP image:  flash offset 0x000000, maximum 2 MiB
   CP image:  flash offset 0x200000, maximum 3 MiB
   Model:     flash offset 0x500000

AP 是启动核，初始化共享状态后从 ``0x30200000`` 启动 CP。必须烧录
``merged.bin``，不能只烧录 CP 镜像。

CP Wi-Fi RAM 配置为 64 KiB，AP 通用 heap 配置为 16 KiB，使 WFRAM、AP SRAM
和 CP SRAM 在 ``0x20010000``、``0x20023000`` 两个边界首尾相接。Thinker 的
模型工作区使用独立的 PSRAM 和 APRAM 内存池，不占用这块通用 heap。

配置
----

Wi-Fi 和推理抽帧间隔通过 Kconfig 配置：

.. code-block:: text

   CONFIG_LNN_RTSP_WIFI_SSID="your-ssid"
   CONFIG_LNN_RTSP_WIFI_PASSWORD="your-password"
   CONFIG_LNN_RTSP_INFERENCE_INTERVAL=10

默认每 10 个已捕获视频帧提交一次推理。AP 忙时 CP 会跳过本次请求，不阻塞
JPEG 和 RTSP。

构建与烧录
----------

本示例及其 Thinker/LNN 公共库和 ResNet18 模型均位于当前工程内置 SDK 中，
可以直接使用工程根目录的 ``build.sh`` 构建。

.. code-block:: shell

   cd /media/mhqin/scanpen/programs/arcs-voiceassistant-evk
   ./build.sh -C \
       -S arcs-sdk/labs/lnn/thinker_resnet18_rtsp \
       -B build/thinker_resnet18_rtsp \
       -DBOARD=arcs_mini

   cskburn -C arcs -s /dev/ttyACM0 -b 3000000 \
       0x0 build/thinker_resnet18_rtsp/merged.bin

RTSP 地址为 ``rtsp://<device-ip>:8554``。串口中可观察 AP 的 ``[AP]`` 日志、
CP 的 RTSP 性能日志以及 ``inference result`` 推理结果。

替换坐姿模型
------------

1. 替换 ``remote/src/resnet18_real_ap.c`` 中的模型初始化和执行逻辑。
2. 更新 ``include/lnn_resnet18_real_ipc.h`` 中的输入大小和结果结构。
3. 更新 ``src/lnn_rtsp_client.c`` 中的 YUYV 预处理、量化和抽帧策略。
4. 修改顶层 ``CMakeLists.txt`` 的 ``MODEL_BIN`` 以及
   ``remote/prj.conf`` 中的模型地址、大小和 Thinker 内存池。
5. 重新核对 AP/CP PSRAM、内部 SRAM、IPC RAM、模型 Flash 区间和最终镜像大小。

验证状态
--------

该示例已通过 ``arcs_mini`` AP、CP 和 ``merged.bin`` 的完整编译及链接器内存
重叠检查。CP 内部 SRAM 使用率较高，需要继续进行真机 Wi-Fi 首连、长时间 RTSP、
推理并发、音视频连续性和断线重连压力测试。
