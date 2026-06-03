# EBus Zig Package

This package exposes the public `modules/ebus/include/ebus/ebus.h` API for Zig targets.

CMake registration is owned by `modules/ebus/CMakeLists.txt` through `listenai_zig_register_module(NAME ebus ...)` when the SDK Zig helper is available. Apps and tests can then use:

```cmake
listenai_maybe_enable_zig_target(${PROJECT_NAME}
    USE_REGISTERED_MODULES ebus
)
```

Zig code imports it as:

```zig
const ebus = @import("ebus");
```
