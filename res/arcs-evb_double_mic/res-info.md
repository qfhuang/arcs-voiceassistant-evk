# EVB 双麦资源说明

## 分区详情（资源分散方式）

| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件，引导地址为1MB（0x100000），烧录地址为0x000000，单麦双麦通用 |
| ap.bin          | 0x100000  | AP固件（双麦版本），由 `apps/remote-ap` 默认编译 |
| tone.bin        | 0x200000  | 本地提示音 |
| algo/aopu.arcs.v1.0.0.bin | 0x300000  | 双麦算法模型（约2.8MB） |
| algo/wrap.json  | 0x5d0000  | 算法参数配置 |
| cp.bin          | 0x800000  | CP核应用固件（`apps/arcs-evb` 带 `-DCONFIG_FILES=arcs_evb.conf` 编译产物：arcs-evb.bin） |

> 所有烧录地址均为基于 0x30000000 的偏移地址。

## 分区详情（ROMFS方式）

| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件，引导地址为1MB（0x100000），烧录地址为0x000000，单麦双麦通用 |
| ap.bin          | 0x100000  | AP固件（双麦版本） |
| romfs.bin       | 0x200000  | ROMFS镜像（包含 aopu.arcs.v1.0.0.bin、wrap.json、tone.bin、config.ini） |
| cp.bin          | 0x800000  | CP核应用固件 |

## 配置说明（prj.conf）

### 双麦配置 (AP: 8MB, CP: 8MB)
```
CONFIG_BOARD_DUAL_MIC=y
CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC=y
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=0x30300000
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=2926656
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=0x305D0000
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=1008
CONFIG_DAC_ECHO_ENABLE=y
```

### 单麦配置 (AP: 3MB, CP: 5MB)
```
CONFIG_BOARD_SINGLE_MIC=y
CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC=y
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=0x30300000
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=1431296
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=0x305D0000
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=763
CONFIG_DAC_ECHO_ENABLE=n
```

## 编译说明

```bash
# 编译 AP（双麦，默认）
./build.sh -S ./apps/remote-ap -C
cp build/arcs.bin res/arcs-evb_double_mic/ap.bin

# 编译 CP（双麦）
./build.sh -S ./apps/arcs-evb -C -DCONFIG_FILES=arcs_evb.conf
```

## 完整烧录示例

### ADB 方式
```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb_double_mic/ap.bin /RAW/NAND/100000
adb push res/arcs-evb_double_mic/tone.bin /RAW/NAND/200000
adb push res/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin /RAW/NAND/300000
adb push res/arcs-evb_double_mic/algo/wrap.json /RAW/NAND/5d0000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

### ADB 方式（ROMFS）
```bash
adb shell recovery
adb push res/arcs-evb/boot.bin /RAW/NAND/0
adb push res/arcs-evb_double_mic/ap.bin /RAW/NAND/100000
adb push res/arcs-evb_double_mic/romfs.bin /RAW/NAND/200000
adb push build/arcs-evb.bin /RAW/NAND/800000
adb reboot
```

### cskburn 方式
```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb_double_mic/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb_double_mic/tone.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x300000 ./res/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x5d0000 ./res/arcs-evb_double_mic/algo/wrap.json
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```

### cskburn 方式（ROMFS）
```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x0 ./res/arcs-evb/boot.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb_double_mic/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb_double_mic/romfs.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin
```
