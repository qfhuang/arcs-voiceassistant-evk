# bin_packer.py - 多分区 bin 文件打包工具

将多个 bin 文件按照配置文件中定义的 Flash 地址偏移，合并生成一个完整的 bin 文件，方便一次性烧录。

## 快速开始

```bash
# 第一步：从资源目录自动生成配置文件
python3 script/bin_packer.py --gen-config res/res_pack_a

# 第二步：执行打包（输出文件生成在配置文件同目录下）
python3 script/bin_packer.py res/res_pack_a/pack_config.json
```

## 命令行参数

```
python3 script/bin_packer.py [选项] [config.json]
```

| 参数 | 说明 |
|------|------|
| `config` | 配置文件路径 (JSON 格式) |
| `-o`, `--output` | 指定输出文件路径，覆盖配置中的 output 字段 |
| `-v`, `--verbose` | 显示每个分区的详细写入信息 |
| `--dry-run` | 仅预览分区表信息，不生成文件 |
| `--gen-config RES_DIR` | 从资源目录的 `res-info.md` 自动生成配置文件 |

## 使用示例

### 1. 自动生成配置文件

从资源目录中的 `res-info.md` 分区表自动提取配置：

```bash
python3 script/bin_packer.py --gen-config res/res_pack_a
```

输出：
```
配置文件已生成: res/res_pack_a/pack_config.json
包含 6 个分区:
  boot.bin                  @ 0x000000
  ap.bin                    @ 0x40000
  tone.bin                  @ 0x100000
  algo/model.bin            @ 0x200000
  algo/wrap.json            @ 0x4d0000
  cp.bin                    @ 0x800000
```

也可以指定配置文件输出路径：

```bash
python3 script/bin_packer.py --gen-config res/sunra-e-bike -o my_config.json
```

### 2. 执行打包

```bash
python3 script/bin_packer.py res/res_pack_a/pack_config.json
```

输出文件默认生成在**配置文件同目录**下（如 `res/res_pack_a/res_pack_a-all.bin`）。

指定输出路径：

```bash
python3 script/bin_packer.py res/res_pack_a/pack_config.json -o /tmp/firmware-all.bin
```

### 3. 预览模式

查看分区表信息但不生成文件：

```bash
python3 script/bin_packer.py res/res_pack_a/pack_config.json --dry-run
```

### 4. 详细模式

显示每个分区的写入偏移和大小：

```bash
python3 script/bin_packer.py res/res_pack_a/pack_config.json -v
```

## 配置文件格式

配置文件为 JSON 格式，示例：

```json
{
    "base_dir": ".",
    "output": "res_pack_a-all.bin",
    "fill": "0xFF",
    "partitions": [
        { "file": "boot.bin",       "address": "0x000000", "size": "0x040000", "desc": "BOOT固件" },
        { "file": "ap.bin",         "address": "0x040000", "size": "0x0C0000", "desc": "AP固件" },
        { "file": "tone.bin",       "address": "0x100000", "size": "0x100000", "desc": "提示音" },
        { "file": "algo/model.bin", "address": "0x200000", "size": "0x2D0000", "desc": "算法模型" },
        { "file": "algo/wrap.json", "address": "0x4d0000", "size": "0x330000", "desc": "算法配置" },
        { "file": "cp.bin",         "address": "0x800000", "size": "0x500000", "desc": "CP固件" }
    ]
}
```

### 字段说明

| 字段 | 必填 | 说明 |
|------|------|------|
| `base_dir` | 否 | 分区文件的基准目录，**相对于配置文件所在目录**，默认 `"."` |
| `output` | 否 | 输出文件名，**相对于配置文件所在目录**，默认 `"firmware-all.bin"` |
| `fill` | 否 | 空闲区域填充字节，支持十六进制，默认 `"0xFF"` |
| `partitions` | 是 | 分区数组 |

### 分区字段

| 字段 | 必填 | 说明 |
|------|------|------|
| `file` | 是 | 文件路径，相对于 `base_dir` |
| `address` | 是 | Flash 起始地址，支持十六进制（如 `"0x040000"`） |
| `size` | 否 | 分区容量，支持十六进制；用于显示 `Usage` 并校验文件是否超出分区 |
| `desc` | 否 | 分区描述，仅用于显示 |

## 路径解析规则

所有路径都**相对于配置文件所在目录**解析：

```
res/res_pack_a/
├── pack_config.json        ← 配置文件
├── boot.bin                ← base_dir="." 时, "boot.bin" 解析到这里
├── ap.bin
├── algo/
│   ├── model.bin           ← "algo/model.bin" 解析到这里
│   └── wrap.json
└── res_pack_a-all.bin      ← output="res_pack_a-all.bin" 输出到这里
```

如果 `base_dir` 设置为其他目录（如 `"../../build"`），则分区文件路径相对于该目录解析。

## 打包原理

```
地址空间:
0x000000 ┌──────────────┐
         │  boot.bin    │  155 KB
0x026D14 ├──────────────┤
         │  0xFF 填充    │  ← 空闲区域
0x040000 ├──────────────┤
         │  ap.bin      │  442 KB
0x0AE8BC ├──────────────┤
         │  0xFF 填充    │
0x100000 ├──────────────┤
         │  tone.bin    │  905 KB
         ├──────────────┤
         │  0xFF 填充    │
0x200000 ├──────────────┤
         │  algo.bin    │  2.77 MB
         ├──────────────┤
         │  0xFF 填充    │
0x4D0000 ├──────────────┤
         │  wrap.json   │  1 KB
         ├──────────────┤
         │  0xFF 填充    │
0x800000 ├──────────────┤
         │  cp.bin      │  1.93 MB
0x9EECB0 └──────────────┘
```

- 各分区按 `address` 定义的偏移写入
- 分区间的空闲区域填充 `0xFF`（Flash 擦除默认值）
- 输出文件从第一个分区地址开始，到最后一个分区末尾结束
- 打包前自动校验文件存在性和地址重叠

## 安全校验

工具在打包前会自动执行以下检查：

1. **文件存在性** — 所有分区文件必须存在
2. **分区容量** — 配置 `size` 时校验文件大小不能超过分区容量
3. **地址重叠** — 检测分区之间是否有地址空间重叠
4. **配置完整性** — 每个分区必须包含 `file` 和 `address` 字段

校验失败时打包会终止并输出错误详情。
