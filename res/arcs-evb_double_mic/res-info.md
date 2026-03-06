| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                      |
| ap.bin          | 0x40000  | AP固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| tone.bin        | 0x100000  | 本地提示音,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| algo/aopu.arcs.v1.0.0.bin        | 0x200000  | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址 |
| algo/wrap.json        | 0x4d0000 | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址 |
| cp.bin        | 0x800000 | 应用固件,烧录到FLASH上,地址为基于0x30000000的偏移地址 |

## 配置说明修改prj.conf
# 双麦配置 (AP: 8MB, CP: 8MB)
```
CONFIG_BOARD_DUAL_MIC=y
CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC=y
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=0x30200000
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=2926656
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=0x304D0000
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=1008
CONFIG_DAC_ECHO_ENABLE=y
```
# 单麦配置 (AP: 3MB, CP: 5MB)
```
# CONFIG_BOARD_SINGLE_MIC=y
# CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC=y
# CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=0x30200000
# CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=1431296
# CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=0x304D0000
# CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=763
# CONFIG_DAC_ECHO_ENABLE=n
```


## 完整烧录示例：
boot已通过串口烧录,这里烧录其他所有分区
```bash
adb shell recovery
adb push res/arcs-evb_double_mic/ap.bin /RAW/NAND/40000
adb push res/arcs-evb_double_mic/tone.bin /RAW/NAND/100000
adb push res/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin /RAW/NAND/200000
adb push res/arcs-evb_double_mic/algo/wrap.json /RAW/NAND/4d0000
adb push build/arcs-evb.bin /RAW/NAND/800000
```