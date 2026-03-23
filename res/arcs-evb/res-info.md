# EVB 单麦资源说明

## 分区详情（资源分散方式）

| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件，引导地址为1MB（0x100000），烧录地址为0x000000 |
| ap.bin          | 0x100000  | AP固件（单麦版本），由 `apps/remote-ap` 带 `-DCONFIG_FILES=arcs_evb.conf` 编译 |
| tone.bin        | 0x200000  | 本地提示音 |
| algo/algo.bin   | 0x300000  | 单麦算法模型（约1.4MB） |
| algo/wrap.json  | 0x5d0000  | 算法参数配置 |
| cp.bin          | 0x800000  | CP核应用固件（`apps/arcs-evb` 编译产物：arcs-evb.bin） |

> 所有烧录地址均为基于 0x30000000 的偏移地址。

## 分区详情（ROMFS方式）

| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件，引导地址为1MB（0x100000），烧录地址为0x000000 |
| ap.bin          | 0x100000  | AP固件（单麦版本） |
| romfs.bin       | 0x200000  | ROMFS镜像（包含 algo.bin、wrap.json、tone.bin、config.ini） |
| cp.bin          | 0x800000  | CP核应用固件 |

## 编译说明

```bash
# 编译 AP（单麦）
./build.sh -S ./apps/remote-ap -C -DCONFIG_FILES=arcs_evb.conf
cp build/arcs.bin res/arcs-evb/ap.bin

# 编译 CP（单麦）
./build.sh -S ./apps/arcs-evb -C
```

## 完整烧录示例

### ADB 方式
```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb/ap.bin /RAW/NAND/100000
adb push res/arcs-evb/tone.bin /RAW/NAND/200000
adb push res/arcs-evb/algo/algo.bin /RAW/NAND/300000
adb push res/arcs-evb/algo/wrap.json /RAW/NAND/5d0000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

### ADB 方式（ROMFS）
```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb/ap.bin /RAW/NAND/100000
adb push res/arcs-evb/romfs.bin /RAW/NAND/200000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

### cskburn 方式
```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb/tone.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x300000 ./res/arcs-evb/algo/algo.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x5d0000 ./res/arcs-evb/algo/wrap.json
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```

### cskburn 方式（ROMFS）
```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb/romfs.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```
