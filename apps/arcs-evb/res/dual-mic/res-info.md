| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin      | 0x000000 | BOOT固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                      |
| ap.bin        | 0x40000  | AP固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| tone.bin      | 0x100000 | 本地提示音,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| algo/model.bin | 0x200000 | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| algo/wrap.json | 0x4d0000 | 算法资源配置,烧录到FLASH上,地址为基于0x30000000的偏移地址                    |
| cp.bin        | 0x800000 | CP应用固件,由一键构建自动复制到当前目录                                 |

## 一键构建

```bash
./build.sh -S ./apps/arcs-evb -DCONFIG_BOARD_DUAL_MIC=y -DBUILD_REMOTE=y
```

如需打包合并固件 (`arcs-evb-all.bin`), 可执行:

```bash
./build.sh -S ./apps/arcs-evb -DCONFIG_BOARD_DUAL_MIC=y -DBUILD_REMOTE=y -DCONFIG_APLICATION_PACK_IMAGES=y
```

双麦版本不使用 `romfs.bin`, 算法资源 (tone.bin, algo/) 作为独立分区直接打包进合并固件。

## 配置说明

```conf
CONFIG_BOARD_DUAL_MIC=y
CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC=y
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=0x30200000
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=2904064
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=0x304D0000
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=1008
CONFIG_DAC_ECHO_ENABLE=y
```

## 完整烧录示例

boot 已通过串口烧录, 这里只烧录 AP、资源和 CP 分区:

```bash
adb shell recovery
adb push apps/arcs-evb/res/dual-mic/ap.bin /RAW/NAND/40000
adb push apps/arcs-evb/res/dual-mic/tone.bin /RAW/NAND/100000
adb push apps/arcs-evb/res/dual-mic/algo/model.bin /RAW/NAND/200000
adb push apps/arcs-evb/res/dual-mic/algo/wrap.json /RAW/NAND/4d0000
adb push apps/arcs-evb/res/dual-mic/cp.bin /RAW/NAND/800000
```
