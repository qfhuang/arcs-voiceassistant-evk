# pytonetool 使用说明

`tools/pytonetool/` 目录下目前包含三个脚本：

- `request_tone_bin.py`：调用 `/v1/tts/tone-bin` 接口并下载 `tone.bin`
- `pack.py`：本地构建、打包、解包、定位 `tone.bin`
- `analyze_loudness.py`：分析两个音频文件的综合响度（LUFS）并输出结论

这些脚本适合三类场景：

- 需要从云端批量申请并下载新的 `tone.bin`
- 需要在本地把文本或音频文件打包成 `tone.bin`，或者反查 `tone.bin` 内部偏移对应的音频槽位
- 需要快速比较两个音频文件的听感响度是否接近

## 依赖

- Python 3.8+
- `analyze_loudness.py` 需要系统已安装 `ffmpeg`
- `pack.py` 解析 YAML 配置时需要 `PyYAML`

安装 `PyYAML`：

```bash
python3 -m pip install pyyaml
```

---

## 1. request_tone_bin.py

### 功能

向服务端发送文本列表，获取 `/v1/tts/tone-bin` 返回的下载地址，并把 `tone.bin` 下载到本地。

### 命令格式

```bash
python3 tools/pytonetool/request_tone_bin.py \
  --texts-file TEXTS.txt \
  [--token TOKEN] \
  [--package-type raw|romfs] \
  [--base-url URL] \
  [--output tone.bin] \
  [--timeout 60]
```

### 参数说明

| 参数 | 必选 | 说明 |
| --- | --- | --- |
| `--texts-file` | 是 | 文本输入文件；每行一条文本，空行会被忽略 |
| `--token` | 否 | 设备 JWT token；不传时会在终端里安全输入 |
| `--package-type` | 否 | `raw` 或 `romfs`，默认 `raw` |
| `--base-url` | 否 | 服务地址，默认 `http://api.listenai.com` |
| `--output` | 否 | 本地输出路径，默认 `tone.bin` |
| `--timeout` | 否 | HTTP 超时时间，单位秒，默认 `60` |

### 输入文件要求

- 文本文件使用 UTF-8 编码
- 每行一条文本
- 去掉空行后，文本数量必须在 `1~200` 之间

示例 `texts.txt`：

```text
欢迎使用语音助手
网络连接成功
网络连接失败
```

### 使用示例

#### 1) 交互输入 token，下载 raw 格式的 tone.bin

```bash
python3 tools/pytonetool/request_tone_bin.py \
  --texts-file ./texts.txt \
  --output ./tone.bin
```

执行后脚本会提示：

```text
Device JWT token:
```

#### 2) 显式传 token

```bash
python3 tools/pytonetool/request_tone_bin.py \
  --texts-file ./texts.txt \
  --token "$DEVICE_JWT" \
  --output ./tone.bin
```

#### 3) 请求 romfs 包格式

```bash
python3 tools/pytonetool/request_tone_bin.py \
  --texts-file ./texts.txt \
  --token "$DEVICE_JWT" \
  --package-type romfs \
  --output ./tone_romfs.bin
```

### 成功输出

成功时会打印：

- 服务返回的 `id`
- 服务返回的 `message`（如果有）
- 下载 URL
- 实际下载大小
- 实际 MD5
- 本地保存路径

输出示例：

```text
id: 12345
message: success
url: http://xxx/tone.bin
size: 972210
md5: 7f4a4d...
saved: /abs/path/to/tone.bin
```

### 脚本内校验

下载完成后，脚本会自动校验：

- 返回的 `size`
- 返回的 `md5`

校验失败时会删除本地不完整的输出文件。

---

## 2. pack.py

### 功能

`pack.py` 支持五类操作：

- `build`：从文本/YAML 配置构建 `tone.bin`
- `header`：从 `tts.txt` 生成旧格式 `tone.h`
- `pack`：把现成音频文件直接打包成 `tone.bin`
- `unpack`：把 `tone.bin` 解包成单个音频文件
- `locate`：根据地址和基地址反查命中的音频槽位

### tone.bin 格式

`tone.bin` 的二进制布局如下：

```text
+------------------+
| total_cnt (2B)   |  uint16_t，音频总数
+------------------+
| len[0] (4B)      |
| len[1] (4B)      |
| ...              |
| len[n-1] (4B)    |  uint32_t × total_cnt
+------------------+
| audio_data[0]    |
| audio_data[1]    |
| ...              |
| audio_data[n-1]  |
+------------------+
```

也就是说：

- 头部保存条目总数和每个音频长度
- 实际音频数据按顺序拼接
- 长度为 `0` 的条目表示空槽位

---

## 2.1 `build`：从配置构建 tone.bin

### 命令格式

```bash
python3 tools/pytonetool/pack.py build \
  --config CONFIG \
  --token TOKEN \
  [--output tone.bin] \
  [--header tone.h] \
  [--vcn NAME] \
  [--speed 50] \
  [--volume 50] \
  [--cache CACHE_DIR] \
  [--save-audio SAVE_DIR] \
  [--lang zh]
```

### 参数说明

| 参数 | 必选 | 说明 |
| --- | --- | --- |
| `--config`, `-c` | 是 | 配置文件，支持 `.txt` / `.yaml` / `.yml` |
| `--token`, `-t` | 是 | TTS API token |
| `--output`, `-o` | 否 | 输出文件路径，默认 `tone.bin` |
| `--header`, `-H` | 否 | 生成头文件，例如 `tone.h` |
| `--vcn` | 否 | 覆盖配置中的音色 |
| `--speed` | 否 | 覆盖配置中的语速 |
| `--volume` | 否 | 覆盖配置中的音量 |
| `--cache` | 否 | TTS 缓存目录；命中缓存时不再请求接口 |
| `--save-audio`, `-s` | 否 | 把每个条目的最终音频单独保存出来 |
| `--lang`, `-l` | 否 | 多语言 YAML 时，仅构建指定语言 |

### 文本配置格式

文本配置每行一条：

- 普通文本：走 TTS 合成
- `@文件名`：直接引用已有音频文件
- `-`：空槽位

示例 `tones.txt`：

```text
欢迎使用语音助手
@beep.mp3
-
网络连接成功
```

构建示例：

```bash
python3 tools/pytonetool/pack.py build \
  -c ./tones.txt \
  -t "$TTS_TOKEN" \
  -o ./tone.bin \
  -H ./tone.h \
  --cache ./.tone_cache \
  --save-audio ./out_audio
```

### 单语言 YAML 配置格式

示例 `tones.yaml`：

```yaml
tts:
  vcn: x2_chongchong
  speed: 50
  volume: 50
tones:
  - id: TONE_BOOT
    desc: 开机提示音
    text: 欢迎使用语音助手
  - id: TONE_BEEP
    file: beep.mp3
  - id: TONE_EMPTY
    empty: true
```

构建示例：

```bash
python3 tools/pytonetool/pack.py build \
  -c ./tones.yaml \
  -t "$TTS_TOKEN" \
  -o ./tone.bin \
  -H ./tone.h
```

### 多语言 YAML 配置格式

示例 `tones_multi.yaml`：

```yaml
languages: [zh, en]
tts:
  zh:
    vcn: x2_chongchong
    speed: 50
    volume: 50
  en:
    vcn: x2_english
    speed: 50
    volume: 50
tones:
  - id: TONE_HELLO
    desc: 问候语
    zh: { text: "你好" }
    en: { text: "Hello" }
  - id: TONE_BEEP
    file: beep.mp3
  - id: TONE_EMPTY
    empty: true
```

一次构建所有语言：

```bash
python3 tools/pytonetool/pack.py build \
  -c ./tones_multi.yaml \
  -t "$TTS_TOKEN" \
  -o './out/{lang}/tone.bin' \
  -H ./out/tone.h
```

只构建中文：

```bash
python3 tools/pytonetool/pack.py build \
  -c ./tones_multi.yaml \
  -t "$TTS_TOKEN" \
  -o './out/{lang}/tone.bin' \
  -H ./out/tone.h \
  -l zh
```

### `build` 产物说明

- `tone.bin`：最终提示音二进制
- `tone.h`：条目枚举头文件
- `--save-audio` 指定目录：每个槽位的单独音频文件

如果配置里定义了 `id`，保存出来的文件名会带上索引和 `id`，例如：

```text
000_TONE_BOOT.mp3
001_TONE_BEEP.mp3
```

---

## 2.2 `header`：从 `tts.txt` 生成旧格式 tone.h

`header` 用于兼容旧工程里的 `tone.h` 头文件格式，例如：

```c
#ifndef __LISTENAI_TONE_PACKAGE_H__
#define __LISTENAI_TONE_PACKAGE_H__

enum {
TONE_ID_0 = 0,// 000_在的.mp3
};
#endif
```

### 命令格式

```bash
python3 tools/pytonetool/pack.py header \
  --texts apps/aopu-yuba/tts.txt \
  --output apps/aopu-yuba/tone/tone.h \
  [--tone-bin ./tone.bin]
```

### 参数说明

| 参数 | 必选 | 说明 |
| --- | --- | --- |
| `--texts` | 是 | 输入文本文件，格式与 `tts.txt` 一致 |
| `--output`, `-o` | 是 | 输出 `tone.h` 路径 |
| `--tone-bin` | 否 | 可选的 `tone.bin` 路径，仅用于校验条目数量是否一致 |

### 行为说明

- 忽略空行
- 忽略以 `#` 开头的注释行
- 其余每一行按顺序生成 `TONE_ID_0`、`TONE_ID_1` ...
- 注释格式固定为 `// NNN_文本.mp3`
- 如果传了 `--tone-bin` 且数量不一致，脚本直接报错退出，不生成 `tone.h`

### 使用示例

只根据文本生成头文件：

```bash
python3 tools/pytonetool/pack.py header \
  --texts apps/aopu-yuba/tts.txt \
  --output apps/aopu-yuba/tone/tone.h
```

生成前顺带校验 `tone.bin` 条目数：

```bash
python3 tools/pytonetool/pack.py header \
  --texts apps/aopu-yuba/tts.txt \
  --output apps/aopu-yuba/tone/tone.h \
  --tone-bin ./tone.bin
```

---

## 2.3 `pack`：打包现有音频文件

`pack` 是兼容旧流程的“直接打包”模式，不做 TTS。

### 方式一：从目录自动打包

```bash
python3 tools/pytonetool/pack.py pack \
  -i ./ring \
  -o ./tone.bin \
  -e .mp3
```

脚本会读取目录下所有匹配扩展名的文件，按文件名排序后打包。

### 方式二：从旧格式配置文件打包

旧格式配置文件每行格式为：

```text
文件名,描述
```

示例：

```text
000_boot.mp3,开机提示音
001_ok.mp3,成功提示音
,保留空槽位
```

打包命令：

```bash
python3 tools/pytonetool/pack.py pack \
  -i ./legacy_pack.txt \
  -o ./tone.bin
```

---

## 2.4 `unpack`：解包 tone.bin

### 命令格式

```bash
python3 tools/pytonetool/pack.py unpack \
  -i ./tone.bin \
  -o ./unpacked \
  -e .mp3 \
  [-c ./rebuild.yaml]
```

### 参数说明

| 参数 | 必选 | 说明 |
| --- | --- | --- |
| `--input`, `-i` | 是 | 输入 `tone.bin` |
| `--output`, `-o` | 否 | 输出目录，默认当前目录 |
| `--ext`, `-e` | 否 | 解包后文件扩展名，默认 `.mp3` |
| `--config`, `-c` | 否 | 额外生成一个可重建的配置文件 |

### 使用示例

```bash
python3 tools/pytonetool/pack.py unpack \
  -i ./tone.bin \
  -o ./unpacked \
  -e .mp3 \
  -c ./rebuild.yaml
```

输出结果：

- 非空槽位会生成 `000.mp3`、`001.mp3` 这样的文件
- 空槽位会保留为空，不会生成音频文件
- 如果 `-c` 指向 `.yaml/.yml`，会生成 YAML 配置
- 其它后缀会生成文本配置

---

## 2.5 `locate`：根据地址反查 tone 槽位

### 命令格式

```bash
python3 tools/pytonetool/pack.py locate \
  -i ./tone.bin \
  --base BASE_ADDR \
  --addr TARGET_ADDR
```

### 功能说明

`locate` 用来回答这样的问题：

> 已知 `tone.bin` 的基地址是 `0x30100000`，日志里出现了某个音频地址，怎么知道它落在第几个音频槽位？

脚本内部会计算：

```text
offset = TARGET_ADDR - BASE_ADDR
```

再根据 `tone.bin` 的长度表判断这个偏移属于哪个槽位。

### 参数说明

| 参数 | 必选 | 说明 |
| --- | --- | --- |
| `--input`, `-i` | 是 | 输入 `tone.bin` |
| `--base` | 是 | `tone.bin` 的绝对基地址，支持十进制和 `0x` 十六进制 |
| `--addr` | 是 | 要定位的目标地址，支持十进制和 `0x` 十六进制 |

### 使用示例

#### 1) 十六进制输入

```bash
python3 tools/pytonetool/pack.py locate \
  -i ./tone.bin \
  --base 0x30100000 \
  --addr 0x30112345
```

#### 2) 十进制输入

```bash
python3 tools/pytonetool/pack.py locate \
  -i ./tone.bin \
  --base 806354944 \
  --addr 806428485
```

### 输出示例

```text
Tone layout:
  total_cnt:    3
  header_size:  0xE (14)
  file_size:    0x16 (22)
  slot_lengths:
    [000] 0x3 (3)
    [001] 0x0 (0)
    [002] 0x5 (5)  <- match
Matched tone entry:
  address:      0x1012 (4114)
  base:         0x1000 (4096)
  offset:       0x12 (18)
  index:        2
  entry_start:  0x11 (17)
  entry_end:    0x16 (22)
  entry_length: 0x5 (5)
  entry_offset: 0x1 (1)
```

### 常见问题

#### 1) `Offset ... exceeds tone.bin size ...`

通常表示 `--base` 写错了。最常见的问题是：

- 少写了一个 `0`
- 把分区偏移地址误写成绝对地址

例如：

- `tone.bin` 在 flash 偏移 `0x00100000`
- flash 基址是 `0x30000000`
- 那么 `tone.bin` 的绝对基地址应该是 `0x30100000`

不是 `0x3010000`

#### 2) `Offset ... is in tone.bin header`

表示地址落在 `tone.bin` 头部区域，而不是某个音频数据区。头部包含：

- 音频总数
- 每个槽位的长度表

#### 3) 空槽位为什么不会命中

因为空槽位的长度为 `0`，没有真实音频数据区间，因此不会有地址映射到它。

---

## 3. analyze_loudness.py

### 功能

对两个音频文件执行 `ffmpeg loudnorm` 分析，输出：

- 每个文件的 `Integrated LUFS`
- 每个文件的 `LRA`
- 每个文件的 `True Peak`
- 两者的响度差值
- 一段可读的分析结论

脚本不会给出硬性的“通过/不通过”判定，而是告诉你两个文件在听感上是否接近，以及哪一个更响。

### 命令格式

```bash
python3 tools/pytonetool/analyze_loudness.py FILE_A FILE_B
```

### 使用示例

```bash
python3 tools/pytonetool/analyze_loudness.py ./a.wav ./b.wav
```

示例输出：

```text
文件 A: /path/to/a.wav
  Integrated LUFS: -21.05 LUFS
  LRA: 0.00 LU
  True Peak: -18.06 dBTP

文件 B: /path/to/b.wav
  Integrated LUFS: -18.02 LUFS
  LRA: 0.10 LU
  True Peak: -15.01 dBTP

差值 (B - A): +3.03 LU
结论: 文件 B 比 文件 A 更响，差约 3.03 LU，听感差异比较明显。
```

### 依赖说明

- 需要系统能直接执行 `ffmpeg`
- 支持任意 `ffmpeg` 能解码的音频格式

---

## 4. 推荐使用场景

### 场景一：云端申请并下载 tone.bin

```bash
python3 tools/pytonetool/request_tone_bin.py \
  --texts-file ./texts.txt \
  --token "$DEVICE_JWT" \
  --output ./tone.bin
```

### 场景二：本地从 YAML 构建 tone.bin 和 tone.h

```bash
python3 tools/pytonetool/pack.py build \
  -c ./tones.yaml \
  -t "$TTS_TOKEN" \
  -o ./tone.bin \
  -H ./tone.h
```

### 场景三：现场拿到地址，快速定位是第几个提示音

```bash
python3 tools/pytonetool/pack.py locate \
  -i ./tone.bin \
  --base 0x30100000 \
  --addr 0x3011ABCD
```

---

## 5. 目录建议

一个比较顺手的本地目录组织方式如下：

```text
tools/pytonetool/
├── analyze_loudness.py
├── request_tone_bin.py
├── pack.py
├── README.md
├── tones.yaml
├── texts.txt
├── tone.bin
├── tone.h
└── out_audio/
```

如果需要长期复用，建议把：

- 文本配置
- YAML 配置
- 缓存目录
- 生成产物目录

分开管理，避免误覆盖。
