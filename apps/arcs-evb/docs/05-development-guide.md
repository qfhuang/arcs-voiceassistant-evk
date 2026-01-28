# 开发指南

## 添加新消息类型

1. **定义消息 ID** (`voice_msg.h`)：
```c
// 在对应的 Domain 中添加
#define VOICE_MSG_MY_CUSTOM_EVENT VOICE_MSG_ID(VOICE_DOMAIN_APPLICATION, 1)
```

2. **创建消息处理函数**：
```c
static void my_custom_handler(void *unused, uint32_t msg_id,
                              void *data, uint32_t len, void *user_data)
{
    // 处理消息
    LOGI("Received custom event");
}
```

3. **订阅消息**：
```c
int my_module_init(void) {
    voice_msg_sub(VOICE_MSG_MY_CUSTOM_EVENT, my_custom_handler, NULL);
    return 0;
}
SYS_INIT(my_module_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
```

4. **发布消息**：
```c
voice_msg_pub(VOICE_MSG_MY_CUSTOM_EVENT, data, len);
```

## 添加新服务模块

1. **创建服务文件** (`apps/arcs-evb/services/service_xxx.c`)：
```c
#define TAG "service.xxx"
#include "lisa_log.h"
#include "voice_msg.h"

static void xxx_msg_handler(void *unused, uint32_t msg_id,
                            void *data, uint32_t len, void *user_data)
{
    // 处理消息
}

int service_xxx_init(void)
{
    LOGI("Service XXX init");
    voice_msg_sub(VOICE_MSG_XXX, xxx_msg_handler, NULL);
    return 0;
}
```

2. **在 main.c 中初始化**：
```c
extern int service_xxx_init(void);

int main(int argc, char **argv) {
    // ...
    service_xxx_init();
    // ...
}
```

3. **更新 CMakeLists.txt**：
```cmake
target_sources(app PRIVATE
    services/service_xxx.c
)
```

## 添加新产品分类

1. **创建分类目录** (`src/category/myproduct/`)

2. **添加 CMakeLists.txt**：
```cmake
listenai_library()

target_sources(app PRIVATE
    my_feature.c
)
```

3. **更新父级 CMakeLists.txt**：
```cmake
if (CONFIG_CATEGORY_MYPRODUCT)
    add_subdirectory(myproduct)
endif()
```

4. **添加 Kconfig 配置**：
```kconfig
config CATEGORY_MYPRODUCT
    bool "My Product"
    help
      Enable My Product category.
```

## 调试技巧

### Shell 命令
项目内置 Shell 命令行，通过串口访问：
```
# 查看帮助
help

# WiFi 相关
wifi scan
wifi connect <ssid> <password>
```

### 日志系统
使用 EasyLogger 日志系统：
```c
#define TAG "my.module"
#include "lisa_log.h"

LOGD("Debug message");
LOGI("Info message");
LOGW("Warning message");
LOGE("Error message");
```

### 异步调用
使用 `voice_invoke` 在消息线程中异步执行代码：
```c
void my_worker(void *data, uint32_t len) {
    // 在消息线程中执行
}

// 异步调用
voice_invoke(my_worker, data, len);
```

## 常见问题

### Q: 消息未被处理？
- 检查消息 ID 是否正确
- 确认订阅函数已在 SYS_INIT 中注册
- 确认初始化顺序正确（消息系统优先级 30，其他模块 50+）

### Q: 系统启动卡住？
- 检查 SYS_INIT 注册的函数是否有阻塞
- 检查堆内存是否充足
- 检查看门狗是否超时

### Q: 如何添加新板型？
1. 在 `boards/` 下创建板型目录
2. 添加 `board.h`, `board.c`, `pinmux.c`, `Kconfig`
3. 构建时使用 `-DBOARD=my_board -DBOARD_SEARCH_PATH=./boards`
