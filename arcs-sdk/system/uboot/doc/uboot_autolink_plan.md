# uboot 自动链接简化方案

## Context

ARCS SDK 中 uboot 需要在 `system/uboot/src/CMakeLists.txt` 中手动写一堆 `target_link_libraries`：

```cmake
target_link_libraries(boot_app PUBLIC arcs-hal freertos heap)
if(DEFINED CONFIG_LSFS)
    target_link_libraries(boot_app PUBLIC lsfs)
endif()
if(DEFINED CONFIG_DISK_DRIVER)
    target_link_libraries(boot_app PUBLIC disk)
endif()
# ... 更多条件链接 ...
```

而普通 sample 只需要 `listenai_add_executable(app)` 就能自动链接所有依赖。

目标：让 uboot 也能实现自动链接，消除这些手动的 `target_link_libraries` 调用。

## 问题根源分析

### 1. 自动链接机制的工作原理

SDK 的自动链接基于延迟链接机制：

```cmake
# cmake/extensions.cmake:338-369
macro(listenai_add_executable name)
    # 1. 扫描并添加所有模块
    get_property(LISTENAI_MODULES_PROPERTY GLOBAL PROPERTY LISTENAI_MODULES)
    foreach(module IN LISTS LISTENAI_MODULES_PROPERTY)
        add_subdirectory(${module} ${CMAKE_BINARY_DIR}/modules/${module})
    endforeach()

    # 2. 延迟链接到配置阶段末尾
    cmake_language(DEFER CALL listenai_link_all_modules ${name})
endmacro()

# cmake/extensions.cmake:272-302
macro(listenai_link_all_modules target_name)
    get_property(LISTENAI_LIBS_PROPERTY GLOBAL PROPERTY LISTENAI_LIBS)
    # 自动链接所有已注册的库到可执行文件
    target_link_libraries(${target_name} PRIVATE ${LISTENAI_LIBS_PROPERTY})
endmacro()
```

关键点：
- 自动链接只对**可执行文件**生效（通过 `listenai_add_executable` 创建的目标）
- 中间库（通过 `listenai_library_named` 创建的目标）需要手动链接依赖

### 2. uboot 为什么需要手动链接

#### 问题 1：boot_app 是中间库，不是可执行文件

```cmake
# system/uboot/src/CMakeLists.txt:3
listenai_library_named(boot_app)  # ← 这是一个库，不是可执行文件

# system/uboot/src/CMakeLists.txt:163-184
target_link_libraries(boot_app PUBLIC arcs-hal freertos heap)  # ← 必须手动链接
```

虽然 `system/uboot/CMakeLists.txt:55` 调用了 `listenai_add_executable(boot)`，但：
- `boot` 可执行文件会自动链接所有模块
- 但 `boot_app` 库是在 `src/CMakeLists.txt` 中定义的，它需要自己的依赖
- `listenai_link_all_modules` 不会为中间库自动链接

#### 问题 2：条件性依赖

```cmake
# system/uboot/src/CMakeLists.txt:165-184
if(DEFINED CONFIG_LSFS)
    target_link_libraries(boot_app PUBLIC lsfs)
endif()
if(DEFINED CONFIG_DISK_DRIVER)
    target_link_libraries(boot_app PUBLIC disk)
endif()
```

这些依赖是条件性的，取决于 Kconfig 配置。

### 3. 核心矛盾

| 维度 | 普通 sample | uboot |
|------|------------|-------|
| 目标类型 | 可执行文件 | 库 + 可执行文件 |
| 自动链接 | 对可执行文件生效 | boot_app 是库，不生效 |
| 依赖性质 | 全量依赖 | 条件性依赖 |

结论：uboot 需要手动链接的根本原因是 `boot_app` 是一个中间库，而自动链接机制只对可执行文件生效。

## 推荐方案：创建 listenai_library_executable 专用宏

为 uboot 这种"库 + 可执行文件"的场景创建专用宏，不影响现有代码。

### 实现位置

`cmake/extensions.cmake`

### 实现代码

```cmake
# 创建一个库，并在配置阶段末尾自动链接所有依赖
# 用法：listenai_library_executable(name)
# 适用于需要自动链接的中间库（如 boot_app）
macro(listenai_library_executable _name)
    add_library(${_name} STATIC "")
    set(LISTENAI_CURRENT_LIBRARY ${_name})
    listenai_append_cmake_library(${_name})
    target_link_libraries(${_name} PUBLIC listenai_interface)

    # 延迟链接所有依赖
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.19")
        cmake_language(DEFER CALL listenai_link_library_auto ${_name})
    endif()
endmacro()

# 库的自动链接函数
macro(listenai_link_library_auto library_name)
    get_property(LISTENAI_LIBS_PROPERTY GLOBAL PROPERTY LISTENAI_LIBS)
    list(REMOVE_DUPLICATES LISTENAI_LIBS_PROPERTY)
    list(REMOVE_ITEM LISTENAI_LIBS_PROPERTY ${library_name})

    get_target_property(_existing_libs ${library_name} LINK_LIBRARIES)
    if(_existing_libs)
        list(REMOVE_ITEM LISTENAI_LIBS_PROPERTY ${_existing_libs})
    endif()

    list(REMOVE_ITEM LISTENAI_LIBS_PROPERTY listenai_interface)

    set(EXCLUDE_LIB_NAME "m")
    foreach(lib ${LISTENAI_LIBS_PROPERTY})
        if(lib MATCHES "lib${EXCLUDE_LIB_NAME}\\.(a|so)$" OR lib STREQUAL "${EXCLUDE_LIB_NAME}")
            list(REMOVE_ITEM LISTENAI_LIBS_PROPERTY ${lib})
        endif()
    endforeach()

    if(LISTENAI_LIBS_PROPERTY)
        message(STATUS "Auto-linking ${library_name} with: ${LISTENAI_LIBS_PROPERTY}")
        target_link_libraries(${library_name} PUBLIC ${LISTENAI_LIBS_PROPERTY})
    endif()
endmacro()
```

### 使用方式

```cmake
# system/uboot/src/CMakeLists.txt（修改后）
listenai_library_executable(boot_app)  # ← 使用新宏替代 listenai_library_named

# ... 添加源文件 ...

# 删除 163-184 行的所有 target_link_libraries 调用
```

### 为什么不在 listenai_library_named 中默认启用自动链接

- 会导致所有库过度链接（链接不需要的依赖）
- 可能引入循环依赖问题
- 增加编译时间和二进制大小
- 破坏现有代码的精心设计的依赖关系
- SDK 中大部分库都只需要部分依赖，不需要全量链接

## 关键文件

| 文件 | 修改内容 |
|------|---------|
| `cmake/extensions.cmake` | 添加 `listenai_library_executable()` 和 `listenai_link_library_auto()` 宏 |
| `system/uboot/src/CMakeLists.txt` | 将 `listenai_library_named(boot_app)` 改为 `listenai_library_executable(boot_app)`，删除 163-184 行的手动链接代码 |

## 验证方案

使用 `/arcs-dev-tools` 技能进行完整的编译、烧录、运行验证。

### 1. 验证 uboot 自动链接

```bash
# 使用 arcs-dev-tools 编译 boot sample
/arcs-dev-tools compile samples/subsys/uboot/app_enter_boot_recovery

# 检查 boot_app 库是否正确链接了依赖
riscv64-unknown-elf-nm build/boot/boot | grep -E "arcs_hal|freertos|heap|lsfs|disk"
```

### 2. 烧录并验证功能

```bash
/arcs-dev-tools flash build/arcs.bin
/arcs-dev-tools log
# 预期：Boot 正常启动 → 跳转到应用 → 应用启动
```

### 3. 回归测试

```bash
# 普通 sample
/arcs-dev-tools compile samples/helloworld
/arcs-dev-tools flash build/arcs.bin
/arcs-dev-tools log

# 另一个 boot sample
/arcs-dev-tools compile samples/subsys/uboot_ota/flash_real_flow
/arcs-dev-tools flash build/boot_ota_flash_real_flow.bin
/arcs-dev-tools log
```

## 风险评估

| 风险 | 等级 | 缓解措施 |
|------|------|---------|
| 破坏现有代码 | 低 | 使用新宏，不修改现有 `listenai_library_named` |
| 链接不必要的库 | 中 | 通过排除列表过滤（如 libm） |
| 性能影响 | 低 | 只影响链接时间，运行时无影响 |
| 维护成本 | 低 | 代码量小，逻辑清晰 |
