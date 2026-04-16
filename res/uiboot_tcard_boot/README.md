# UI Boot TF卡启动说明

该目录用于单独存放 TF 卡多应用启动场景使用的 `boot.bin`。

## 文件说明

- `boot.bin`：来自 `../ui_boot/build/boot.bin`，用于 EVB 上电后先进入 `ui_boot`

## 使用方式

1. 将 `boot.bin` 烧录到 Flash `0x0`
2. 将 `out/uiboot_evb_sdcard/multiapps/` 整个目录复制到 TF 卡根目录
3. 上电后由 `ui_boot` 从 TF 卡加载并显示可选应用

## 参考命令

```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/uiboot_tcard_boot/boot.bin
```

## 当前对应的 TF 卡包

- `out/uiboot_evb_sdcard/multiapps/ARCS EVB Single Mic`
- `out/uiboot_evb_sdcard/multiapps/ARCS EVB Dual Mic`
