# tools/makefs — eMMC/FAT 镜像打包工具集

本目录提供一组独立的 Python 脚本，用于生成、合并、检视与裁剪 eMMC 固件镜像（MBR + FAT 分区）。无需 root / loop 挂载，基于 `mkfs.vfat` + `mtools`。

## 脚本一览

| 脚本 | 作用 |
|------|------|
| `make_disk_image.py` | **主入口**。生成完整的 MBR + custom + FAT 布局镜像（三种模式） |
| `merge_bins_to_img.py` | 把多个 bin 按指定偏移合并为一个整盘 img |
| `gen_disk_mbr.py` | 单独生成 512B MBR 扇区（可 CLI 也可作为库被 `make_disk_image` 调用） |
| `trim_fat_image_for_flash.py` | 从 FAT 镜像裁剪未使用的数据区，缩小烧录体积 |
| `print_disk_partitions.py` | 打印镜像的 MBR 分区表（含扩展分区 EBR 扫描） |

## 依赖

```bash
sudo apt install dosfstools mtools   # 提供 mkfs.vfat、mcopy
pip install pyyaml                    # 仅在使用 YAML 配置时需要
```

脚本默认在本目录执行；所有 `-c/--copy`、`--part` 路径均相对 `$PWD` 解析。

---

## 1. `make_disk_image.py` — 生成布局镜像

默认布局：

```
0x00000000 : 512B        MBR（分区表）
0x00000200 : (可选)       custom 原始数据区（partition1 之前的 gap）
0x40000000 : partition 1  FAT32，4 GiB
```

### 三种模式（互斥，默认 `--split`）

| 模式 | 产物 | 典型用途 |
|------|------|----------|
| `--split` | `emmc_mbr.bin` + `emmc_custom_data.bin` + `emmc_p1_fat32.bin` | 分偏移烧录（推荐） |
| `--disk` | 单个整盘 `emmc_full.img` | 主机侧 loop-mount 验证 |
| `--raw` | 仅 FAT 镜像（无 MBR/分区表） | 裸 FAT 用例（例如小容量配置盘） |

### 常用参数

| 参数 | 默认 | 说明 |
|------|------|------|
| `--custom-offset` | `0x200` | custom 数据偏移，必须 512B 对齐 |
| `--fat-offset` | `0x40000000` | FAT 分区偏移，必须 512B 对齐且 > custom-offset |
| `--fat-size-kib/mib/gib` | `--fat-size-mib 4096` | FAT 容量，优先级 KiB > GiB > MiB |
| `--fat-type` | `32` | `auto` / `16` / `32`（FAT16 在小容量时可能自动回退到 FAT12） |
| `--label` | `DISK_FAT32` | FAT 卷标 |
| `--custom-in` | — | 写入 custom 区的原始文件（仅 `split`/`disk`） |
| `-c/--copy` | — | 拷贝到 FAT 根目录的文件或目录，可重复 |
| `--flash-trim` | off | 生成 `<fat-out>.trim.bin`，用于加速烧录（仅 `split`/`raw`） |
| `--flash-keep-tail-mb` | `0` | 裁剪时额外保留尾部空间（MiB） |
| `--mbr-out` / `--custom-out` / `--fat-out` / `--disk-out` | `./image/*.bin` | 输出路径 |

### 示例

**split（分偏移烧录）**
```bash
python3 ./make_disk_image.py --split \
    --custom-in ../../image/emmc/emmc_algo.bin --custom-offset 0x800 \
    --fat-offset 0x20000000 --fat-size-mib 4096 --fat-type 32 \
    -c ../../../source/assets/ -c ../res/font/
```

**split + 裁剪**
```bash
python3 ./make_disk_image.py --split --flash-trim \
    --fat-offset 0x20000000 --fat-size-mib 4096 \
    -c ../../apps/scanpen/res/fatfs
```

**disk（整盘单文件）**
```bash
python3 ./make_disk_image.py --disk \
    --custom-in ../../image/emmc/emmc_algo.bin --custom-offset 0x800 \
    --fat-offset 0x20000000 --fat-size-mib 4096
```

**raw + 小容量（FAT12）**
```bash
python3 ./make_disk_image.py --raw \
    --fat-type 16 --fat-size-kib 1536 \
    --fat-out ./image/fat_1_5m.bin \
    --flash-trim --flash-out ./image/fat_1_5m.trim.bin \
    -c ./clock_fs
```

### 注意事项

- `--raw` 模式不支持 `--custom-in`。
- `--disk` 模式不支持 `--flash-trim`。
- `--flash-trim` 产物保留完整分区表但文件长度小于分区声明，**不可 loop-mount**，仅用于烧录。

---

## 2. `merge_bins_to_img.py` — 按偏移合并 bin

把多个二进制按指定偏移合并成一个 img，常用于把 `split` 产物再合成整盘镜像。

### 参数

| 参数 | 说明 |
|------|------|
| `--part <文件>@<偏移>` | 一段输入（可重复） |
| `--config <.json/.yaml>` | 从配置文件读取，命令行优先覆盖 |
| `-o/--out` | 输出路径 |
| `--size-bytes/kib/mib/gib` | 可选，强制输出总大小 |
| `--fill-byte` | 空洞填充值，默认 `0x00` |
| `--allow-overlap` / `--no-allow-overlap` | 是否允许区域重叠 |

### 示例

**命令行指定**
```bash
python3 ./merge_bins_to_img.py \
    --part ./image/emmc_mbr.bin@0x0 \
    --part ./image/emmc_custom_data.bin@0x800 \
    --part ./image/emmc_p1_fat32.bin@0x20000000 \
    --out ./image/emmc_merged.img
```

**JSON 配置**（见 `merge_parts.template.json`）
```bash
python3 ./merge_bins_to_img.py --config ./merge_parts.template.json
```

**YAML 配置**（见 `merge_parts.template.yaml`，需 `PyYAML`）
```yaml
out: ./image/emmc_merged.img
size_gib: 5
fill_byte: 0x00
allow_overlap: false
parts:
  - ./image/emmc_mbr.bin@0x0
  - file: ./image/emmc_custom_data.bin
    offset: 0x800
  - file: ./image/emmc_p1_fat32.bin
    offset: 0x20000000
```

---

## 3. `gen_disk_mbr.py` — 生成 MBR

生成只含 1 个分区表项的 512B MBR 扇区。`make_disk_image.py` 内部已自动调用；也可单独使用：

```bash
python3 ./gen_disk_mbr.py \
    --out ./image/emmc_mbr.bin \
    --part-start-lba 0x200000 --part-sectors 0x800000 \
    --type 0x0c
```

---

## 4. `trim_fat_image_for_flash.py` — 裁剪 FAT 镜像

从 `MBR+FAT` 或裸 FAT 镜像中裁掉尾部未使用的数据簇，保留的区域仍能挂载并读取所有文件。通常作为 `make_disk_image.py --flash-trim` 的子进程被调用，也可单独使用：

```bash
python3 ./trim_fat_image_for_flash.py \
    --in ./image/emmc_p1_fat32.bin \
    --out ./image/emmc_p1_fat32.trim.bin \
    --keep-tail-mib 0
```

⚠️ 裁剪后的文件长度小于分区声明，**不可在主机 loop-mount**，仅用于烧录。

---

## 5. `print_disk_partitions.py` — 查看镜像分区

```bash
python3 ./print_disk_partitions.py ./image/emmc_full.img
python3 ./print_disk_partitions.py --scan-extended ./image/emmc_full.img
```

---

## 验证：loop-mount 整盘镜像（Linux）

```bash
mkdir -p /tmp/fatmnt
loopdev=$(sudo losetup -Pf --show ./image/emmc_full.img)
sudo mount -o rw,uid=$(id -u),gid=$(id -g),umask=022 "${loopdev}p1" /tmp/fatmnt
ls -lh /tmp/fatmnt
sudo umount /tmp/fatmnt && sudo losetup -d "$loopdev"
```

## 典型流程

```
        +--------------------+
        |  make_disk_image   |  --split
        +----------+---------+
                   |
      +------------+------------+
      |            |            |
 mbr.bin   custom_data.bin  fat_p1.bin
      |            |            |
      |            |       [--flash-trim] -> fat_p1.trim.bin
      |            |            |
      +------------+------------+
                   |
         merge_bins_to_img  ->  emmc_full.img
                   |
         print_disk_partitions（校验）
```
