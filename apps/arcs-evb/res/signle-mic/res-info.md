| 名称            | 烧录地址     | 备注                                                         |
|:------------- |:-------- |:---------------------------------------------------------- |
| boot.bin        | 0x000000  | BOOT固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                      |
| ap.bin          | 0x40000   | AP固件,烧录到FLASH上,地址为基于0x30000000的偏移地址                        |
| romfs.bin       | 0x100000  | ROMFS镜像,内含单麦算法资源和本地提示音                                  |
| cp.bin          | 0x800000  | CP应用固件,由一键构建自动复制到当前目录                                   |

## 一键构建

```bash
./build.sh -S ./apps/arcs-evb -DBUILD_REMOTE=y -DCONFIG_APLICATION_PACK_IMAGES=y
```

执行完成后, 当前目录会更新以下文件:

- `boot.bin`
- `ap.bin`
- `romfs.bin`
- `cp.bin`
- `arcs-evb-all.bin`

## 完整烧录示例

boot 已通过串口烧录, 这里只烧录 AP、ROMFS 和 CP 分区:

```bash
adb shell recovery
adb push apps/arcs-evb/res/signle-mic/ap.bin /RAW/NAND/40000
adb push apps/arcs-evb/res/signle-mic/romfs.bin /RAW/NAND/100000
adb push apps/arcs-evb/res/signle-mic/cp.bin /RAW/NAND/800000
```

```bash
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x40000 ./apps/arcs-evb/res/signle-mic/ap.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x100000 ./apps/arcs-evb/res/signle-mic/romfs.bin
cskburn -C arcs -s /dev/ttyACM0 -b 3000000 0x800000 ./apps/arcs-evb/res/signle-mic/cp.bin
```
