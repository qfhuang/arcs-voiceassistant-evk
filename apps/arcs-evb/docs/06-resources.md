# 资源文件说明

## tone.bin 提示音文件

### 文件格式

tone.bin 是一个二进制打包文件，存储多个音频资源：

```
tone.bin 结构:
┌─────────────────────────────────────┐
│ 音频个数 (uint16_t)                 │  2 字节
├─────────────────────────────────────┤
│ 音频长度数组 (uint32_t × N)         │  N × 4 字节
├─────────────────────────────────────┤
│ 音频数据 1                          │
├─────────────────────────────────────┤
│ 音频数据 2                          │
├─────────────────────────────────────┤
│ ...                                 │
├─────────────────────────────────────┤
│ 音频数据 N                          │
└─────────────────────────────────────┘
```

### 加载和使用

```c
#include "app_tone.h"
#include "tone.h"  // 由 tone_tool 生成

// 初始化（传入 Flash 地址）
app_tone_init(0x30100000);

// 获取音频 URL 并播放
char *url = app_tone_get_url(TONE_ID_0);
player_mgr_play(LOCAL, url, 0);
```

URL 格式为 `mem://addr=<offset>size=<length>`，播放器直接从 Flash 读取。

### 生成工具

工具位置：`tools/tone_tool/`

**使用步骤**：

1. 将音频文件放入 `ring/` 目录，使用数字前缀命名：
   ```
   000_greeting.mp3
   001_network_success.mp3
   002_network_fail.mp3
   ```

2. 运行打包脚本：
   ```bash
   cd tools/tone_tool
   ./run.sh
   ```

3. 输出文件：
   - `ring/tone.bin` - 烧录到 Flash
   - `ring/tone.h` - 包含 `TONE_ID_*` 枚举

## algo.bin 唤醒算法模型

### 文件说明

- `algo.bin` - 唤醒算法神经网络模型（CAE/ESR/MLP）
- `wrap.json` - 算法配置参数

按语言区分存储：
```
romfs/image/
├── zh-CN/
│   ├── algo.bin    # 中文唤醒模型
│   └── wrap.json
└── en-GB/
    ├── algo.bin    # 英文唤醒模型
    └── wrap.json
```

### 加载流程

```c
// 从 ROMFS 加载算法资源
struct romfs *romfs = NULL;
romfs_init(&romfs, 0x30100000, 0x700000);

// 获取资源地址
struct wakeup_algo_resources res;
romfs_info_get(romfs, "zh-CN/algo.bin", &res.mlp.addr, &res.mlp.size);
romfs_info_get(romfs, "zh-CN/wrap.json", &res.wrap.addr, &res.wrap.size);

// 初始化唤醒模块
app_wakeup_init(&res);
```

### 唤醒模块 API

```c
// 初始化和启动
acomp_wakeup_init();
acomp_wakeup_prepare();
acomp_wakeup_start();

// 设置灵敏度 (LEVEL_1 最敏感，LEVEL_6 最不敏感)
acomp_wakeup_set_threshold(ACOMP_WAKEUP_THRESHOLD_LEVEL_3);

// 添加唤醒回调
acomp_wakeup_add_callback(WAKEUP_CB_EVENT_ENGINE_RLT, callback, NULL);
```

## config.ini 配置文件

### 文件格式

```ini
[wakeup]
keyword=xiao ao tong xue
keyword=ni hao xiao ao
prompt=请通过"小奥同学"唤醒我

[cloud]
ws-host=101.44.160.56
auth-url=http://101.44.160.56/v1/auth/tokens
pid=产品ID
sid=密钥ID
one-shot=false
```

### INI 解析

使用 inih 库解析，位于 `src/middleware/inih/`：

```c
#include "ini.h"

static int config_handler(void *user, const char *section,
                          const char *name, const char *value)
{
    if (strcmp(section, "wakeup") == 0) {
        if (strcmp(name, "keyword") == 0) {
            // 处理唤醒词
        }
    }
    return 1;  // 成功返回非0
}

// 解析
ini_parse_string(config_data, config_handler, &config);
```

## ROMFS 文件系统

### 格式说明

ROMFS 是只读文件系统，用于存储固件资源：

- 16 字节对齐
- 支持目录、文件、符号链接
- 包含校验和验证

### API 接口

```c
// 初始化
int romfs_init(struct romfs **p_fs, const void *base_addr, uint32_t size);

// 获取文件数据指针
int romfs_info_get(struct romfs *fs, const char *path,
                   uint8_t **data, uint32_t *size);

// 查询
bool romfs_exists(struct romfs *fs, const char *path);
bool romfs_isdir(struct romfs *fs, const char *path);
bool romfs_isfile(struct romfs *fs, const char *path);

// 清理
int romfs_deinit(struct romfs **p_fs);
```

### 打包工具

```bash
# 打包
python3 tools/romfs.py pack -i ./image -o romfs.bin -n arcs-evb

# 查看内容
python3 tools/romfs.py list -i romfs.bin

# 解压
python3 tools/romfs.py extract -i romfs.bin -o ./output
```
