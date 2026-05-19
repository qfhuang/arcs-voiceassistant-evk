# ARCS-EVB 双麦 lite 资源说明

本目录用于保存双麦低算力 lite DOA 算法版本的预置烧录资源，与 `apps/arcs-evb/res/dual-mic/` 的标准双麦资源分离。

## 内容

| 文件 | 说明 |
|------|------|
| `boot.bin` | 引导固件 |
| `ap.bin` | remote-ap lite 固件 |
| `cp.bin` | CP 固件 |
| `tone.bin` | 本地提示音 |
| `algo/model-lite.bin` | 双麦 lite DOA 模型资源（1533632 bytes） |
| `algo/wrap-lite.json` | 双麦 lite wrap 配置 |
| `partitions.yaml` | 双麦 lite 分区表 |
| `ota_package.json` | OTA/分区打包描述 |

## 烧录地址

烧录地址以 `partitions.yaml` 为准。当前 lite 资源关键分区：

| 分区 | offset | file |
|------|--------|------|
| `ap` | `0x040000` | `ap.bin` |
| `cp` | `0x100000` | `cp.bin` |
| `tone` | `0x5B0000` | `tone.bin` |
| `algo_model` | `0x6B0000` | `algo/model-lite.bin` |
| `algo_wrap` | `0x980000` | `algo/wrap-lite.json` |

ADB 烧录示例：

```bash
adb shell recovery
adb push "apps/arcs-evb/res/dual-mic-lite/ap.bin" "/RAW/NAND/0x040000"
adb push "apps/arcs-evb/res/dual-mic-lite/cp.bin" "/RAW/NAND/0x100000"
adb push "apps/arcs-evb/res/dual-mic-lite/tone.bin" "/RAW/NAND/0x5B0000"
adb push "apps/arcs-evb/res/dual-mic-lite/algo/model-lite.bin" "/RAW/NAND/0x6B0000"
adb push "apps/arcs-evb/res/dual-mic-lite/algo/wrap-lite.json" "/RAW/NAND/0x980000"
adb shell reboot hard
```
