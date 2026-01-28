| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                      |
| ap.bin          | 0x40000  | AP固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| tone.bin        | 0x100000  | 本地提示音,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| algo/algo.bin        | 0x200000  | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址 |
| algo/wrap.json        | 0x4d0000 | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址 |
| cp.bin        | 0x800000 | 应用固件,烧录到FLASH上,地址为基于0x30000000的偏移地址 |



## 完整烧录示例：
boot已通过串口烧录,这里烧录其他所有分区
```bash
adb shell recovery
adb push res/arcs-evb/ap.bin /RAW/NAND/40000
adb push res/arcs-evb/tone.bin /RAW/NAND/100000
adb push res/arcs-evb/algo/algo.bin /RAW/NAND/200000
adb push res/arcs-evb/algo/wrap.json /RAW/NAND/4d0000
adb push build/arcs-evb.bin /RAW/NAND/800000
```
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x40000 ./res/arcs-evb/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb/tone.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x200000 ./res/arcs-evb/algo/algo.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x4d0000 ./res/arcs-evb/algo/wrap.json
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin


## ROMFS方式分区详情

| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                      |
| ap.bin          | 0x40000  | AP固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| romfs.bin        | 0x100000  | romfs镜像,地址为基于0x30000000的偏移地址                        |
| cp.bin        | 0x800000 | 应用固件,烧录到FLASH上,地址为基于0x30000000的偏移地址 |


## 完整烧录示例：
boot已通过串口烧录,这里烧录其他所有分区
```bash
adb shell recovery
adb push res/arcs-evb/ap.bin /RAW/NAND/40000
adb push res/arcs-evb/romfs.bin /RAW/NAND/100000
adb push build/arcs-evb.bin /RAW/NAND/800000
```
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x40000 ./res/arcs-evb/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./res/arcs-evb/romfs.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./build/arcs-evb.bin