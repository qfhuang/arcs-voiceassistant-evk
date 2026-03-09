| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                      |
| ap.bin          | 0x40000  | AP固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| tone.bin        | 0x100000  | 本地提示音,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| algo/aopu.arcs.v1.0.0.bin        | 0x200000  | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址 |
| algo/wrap.json        | 0x4d0000 | 算法资源,烧录到FLASH上,地址为基于0x30000000的偏移地址 |
| cp.bin        | 0x800000 | 应用固件,烧录到FLASH上,地址为基于0x30000000的偏移地址 |



## 完整烧录示例：
boot已通过串口烧录,这里烧录其他所有分区
```bash
adb shell recovery
adb push res/res_pack_a/ap.bin /RAW/NAND/40000
adb push res/res_pack_a/tone.bin /RAW/NAND/100000
adb push res/res_pack_a/algo/aopu.arcs.v1.0.0.bin /RAW/NAND/200000
adb push res/res_pack_a/algo/wrap.json /RAW/NAND/4d0000
adb push build/aiui.bin /RAW/NAND/800000
```