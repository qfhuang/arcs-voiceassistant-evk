#!/usr/bin/env python3
"""Public API contract checks for uboot API/boot-image decoupling."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def read(rel_path: str) -> str:
    return (ROOT / rel_path).read_text(encoding="utf-8")


def assert_contains(text: str, needle: str, message: str) -> None:
    if needle not in text:
        raise AssertionError(message)


def assert_not_contains(text: str, needle: str, message: str) -> None:
    if needle in text:
        raise AssertionError(message)


def assert_orsource_not_guarded_by_boot(content: str, message: str) -> None:
    lines = content.splitlines()
    for index, line in enumerate(lines):
        if 'orsource "uboot/Kconfig.public"' not in line:
            continue

        prev = index - 1
        while prev >= 0 and lines[prev].strip() == "":
            prev -= 1

        if prev >= 0 and lines[prev].strip() == "if BOOT":
            raise AssertionError(message)
        return

    raise AssertionError("system/Kconfig 缺少 uboot/Kconfig.public 的入口")


def check_system_cmake() -> None:
    content = read("system/CMakeLists.txt")
    assert_contains(
        content,
        "DEFINED CONFIG_BOOT_RECOVERY_API",
        "system/CMakeLists.txt 必须允许通过 CONFIG_BOOT_RECOVERY_API 接入 uboot/api",
    )
    assert_contains(
        content,
        "DEFINED CONFIG_BOOT_OTA_API",
        "system/CMakeLists.txt 必须允许通过 CONFIG_BOOT_OTA_API 接入 uboot/api",
    )
    assert_contains(
        content,
        "DEFINED CONFIG_BOOT_WDT_API",
        "system/CMakeLists.txt 必须允许通过 CONFIG_BOOT_WDT_API 接入 uboot/api",
    )
    assert_contains(
        content,
        "DEFINED CONFIG_BOOT_OTA_PACKAGE",
        "system/CMakeLists.txt 必须按 CONFIG_BOOT_OTA_PACKAGE 接入 uboot/api",
    )


def check_system_kconfig() -> None:
    content = read("system/Kconfig")
    assert_orsource_not_guarded_by_boot(
        content,
        "system/Kconfig 不应再把 uboot/Kconfig.public 入口放在 if BOOT 门控内",
    )


def check_kconfig_public() -> None:
    content = read("system/uboot/Kconfig.public")
    assert_contains(content, "config BOOT_RECOVERY_API", "缺少 public 开关 BOOT_RECOVERY_API")
    assert_contains(content, "config BOOT_OTA_API", "缺少 public 开关 BOOT_OTA_API")
    assert_contains(content, "config BOOT_WDT_API", "缺少 public 开关 BOOT_WDT_API")
    assert_not_contains(
        content,
        "config BOOT_OTA_API\n    bool \"Boot public OTA API\"\n    default n\n    select BOOT_OTA_PACKAGE",
        "BOOT_OTA_API 不应隐式耦合 BOOT_OTA_PACKAGE",
    )
    assert_contains(content, "menuconfig BOOT_OTA_PACKAGE", "缺少 BOOT_OTA_PACKAGE 总开关")
    assert_contains(
        content,
        "default BOOT_CONTROL_STORE_FLASH if BOOT_OTA_API",
        "BOOT_OTA_API 路径应默认 flash store，避免 APP 显式配置 backend",
    )
    assert_contains(
        content,
        "select LISA_FLASH",
        "BOOT_OTA_API 应内部吸收 flash backend 依赖，避免 APP 额外显式开启",
    )
    assert_contains(
        content,
        "BOOT_CONTROL_STORE_FLASH || BOOT_OTA_API",
        "BOOT_CONTROL_STORE_BASE_ADDR 需要在 BOOT_OTA_API 启用时可配置",
    )
    assert_contains(
        content,
        "default 0x3003E000 if BOOT_ADB_SYNC",
        "带 recovery + TF/ADB 的 boot 应默认把 control_store 放到 boot 尾部保留区",
    )


def check_boot_cmake() -> None:
    content = read("system/boot.cmake")
    assert_contains(
        content,
        "CONFIG_BOOT_CONTROL_STORE_BASE_ADDR",
        "system/boot.cmake 需要识别 control_store 地址是否落在 boot 保留区内",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_CONTROL_STORE_SIZE",
        "system/boot.cmake 需要在 boot 尾部额外预留 control_store 大小",
    )


def check_api_cmake() -> None:
    content = read("system/uboot/api/CMakeLists.txt")
    assert_contains(
        content,
        "CONFIG_BOOT_RECOVERY_API",
        "uboot/api/CMakeLists.txt 必须按 CONFIG_BOOT_RECOVERY_API 编译 recovery API",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_OTA_API",
        "uboot/api/CMakeLists.txt 必须按 CONFIG_BOOT_OTA_API 编译 OTA API",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_WDT_API",
        "uboot/api/CMakeLists.txt 必须按 CONFIG_BOOT_WDT_API 编译 WDT API",
    )
    assert_contains(
        content,
        "CONFIG_BOOT",
        "uboot/api/CMakeLists.txt 需要兼容旧路径 CONFIG_BOOT",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_OTA_PACKAGE",
        "uboot/api/CMakeLists.txt 必须兼容 CONFIG_BOOT_OTA_PACKAGE",
    )
    assert_not_contains(
        content,
        "listenai_library_sources_ifdef(\n    CONFIG_BOOT\n",
        "uboot/api/CMakeLists.txt 不应再依赖 CONFIG_BOOT 才编译 API",
    )
    assert_not_contains(
        content,
        "CONFIG_BOOT_OTA_API\n    uboot_ota_api.c\n    ../src/boot_ota_lifecycle.c\n    ../src/boot_ota_request.c\n    boot_control_store_lisa_flash.c",
        "uboot/api/CMakeLists.txt 不应在 OTA API 路径硬编码 flash backend",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_CONTROL_STORE_FLASH",
        "uboot/api/CMakeLists.txt 必须支持 flash backend 条件编译",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_CONTROL_STORE_NONE",
        "uboot/api/CMakeLists.txt 必须支持 none backend 条件编译",
    )
    assert_contains(
        content,
        "CONFIG_BOOT_CONTROL_STORE_TEST",
        "uboot/api/CMakeLists.txt 必须支持 test backend 条件编译",
    )
    assert_contains(
        content,
        "uboot_wdt_api.c",
        "uboot/api/CMakeLists.txt 必须编译 uboot_wdt_api.c",
    )


def check_app_control_store_flash_backend() -> None:
    content = read("system/uboot/api/boot_control_store_lisa_flash.c")
    assert_contains(
        content,
        "CONFIG_LISA_FLASH_ARCS_FLASH_PHYS_ADDR",
        "APP 侧 flash control store 必须按 flash 物理基址换算 offset",
    )
    assert_not_contains(
        content,
        "CONFIG_BOOT_CONTROL_STORE_BASE_ADDR - CONFIG_MEM_FLASH_BASE",
        "APP 侧 flash control store 不能再基于 CONFIG_MEM_FLASH_BASE 计算 offset",
    )


def check_uboot_ota_api_header() -> None:
    content = read("system/uboot/include/uboot_ota_api.h")
    assert_contains(
        content,
        "typedef enum {\n    UBOOT_OTA_FAILURE_NONE = 0,",
        "uboot_ota_api.h 必须暴露 OTA failure reason 枚举",
    )
    assert_contains(
        content,
        "int uboot_ota_get_last_failure(uboot_ota_failure_info_t *info);",
        "uboot_ota_api.h 必须暴露最近一次 OTA 失败原因查询接口",
    )
    assert_not_contains(
        content,
        "int uboot_ota_reboot(void);",
        "uboot_ota_api.h 不应继续暴露重复的 reboot API，应直接复用系统侧软复位能力",
    )


def check_uboot_ota_api_source() -> None:
    content = read("system/uboot/api/uboot_ota_api.c")
    assert_not_contains(
        content,
        "int uboot_ota_reboot(void)",
        "uboot_ota_api.c 不应继续实现重复的 reboot API",
    )


def check_uboot_recovery_api_header() -> None:
    content = read("system/uboot/include/uboot_recovery_api.h")
    assert_not_contains(
        content,
        "int uboot_recovery_reboot(void);",
        "uboot_recovery_api.h 不应继续暴露 reboot API，APP 应直接调用 sys_reboot()",
    )


def check_uboot_recovery_api_source() -> None:
    content = read("system/uboot/api/uboot_recovery_api.c")
    assert_not_contains(
        content,
        "int uboot_recovery_reboot(void)",
        "uboot_recovery_api.c 不应继续实现 reboot API，APP 应直接调用 sys_reboot()",
    )
    assert_not_contains(
        content,
        "boot_ota_handoff_trigger_software_reboot",
        "uboot_recovery_api.c 不应继续依赖 uboot 内部 reboot helper",
    )


def check_boot_ota_handoff_header() -> None:
    content = read("system/uboot/src/boot_ota_handoff.h")
    assert_not_contains(
        content,
        "int boot_ota_handoff_trigger_software_reboot(void);",
        "boot_ota_handoff.h 不应继续声明 reboot helper",
    )


def check_boot_ota_handoff_source() -> None:
    content = read("system/uboot/src/boot_ota_handoff.c")
    assert_not_contains(
        content,
        "int boot_ota_handoff_trigger_software_reboot(void)",
        "boot_ota_handoff.c 不应继续实现 reboot helper",
    )
    assert_not_contains(
        content,
        "__HAL_PMU_WholeChip_RST_ENABLE();",
        "boot_ota_handoff.c 不应继续承载 reboot 能力",
    )


def check_app_only_trigger_sample() -> None:
    content = read("samples/subsys/uboot_ota/app_only_trigger/src/main.c")
    assert_contains(
        content,
        '#include "sys/reboot.h"',
        "APP-only OTA sample 应包含 sys/reboot.h 以复用系统统一 reboot API",
    )
    assert_contains(
        content,
        "sys_reboot(SYS_REBOOT_SOFT);",
        "APP-only OTA sample 应通过 sys_reboot(SYS_REBOOT_SOFT) 触发软复位",
    )
    assert_not_contains(
        content,
        "uboot_ota_reboot()",
        "APP-only OTA sample 不应继续调用 uboot_ota_reboot()",
    )
    assert_not_contains(
        content,
        "__HAL_PMU_WholeChip_RST_ENABLE();",
        "APP-only OTA sample 不应继续直接调用 PMU 软复位宏",
    )


def check_boot_soft_reset_consolidation() -> None:
    for rel_path in [
        "system/uboot/src/main.c",
        "system/uboot/src/shell_cmds.c",
        "system/uboot/src/boot_watchdog.c",
        "system/uboot/src/boot_recovery_shell_cmds.c",
    ]:
        content = read(rel_path)
        assert_contains(
            content,
            '#include "PowerManager.h"',
            f"{rel_path} 应包含 PowerManager.h 以直接复用系统软复位宏",
        )
        assert_contains(
            content,
            "__HAL_PMU_WholeChip_RST_ENABLE();",
            f"{rel_path} 应直接使用 __HAL_PMU_WholeChip_RST_ENABLE()",
        )
        assert_not_contains(
            content,
            "IP_CMN_SYS->REG_SW_RESET_CP1.bit.CMNSW2CMN_RST_EN = 1;",
            f"{rel_path} 不应继续手写 whole-chip soft reset 寄存器序列",
        )
        assert_not_contains(
            content,
            "IP_CMN_SYS->REG_SW_RESET_CP0.all = 0xCAFE000A;",
            f"{rel_path} 不应继续手写 whole-chip soft reset pass key",
        )
        assert_not_contains(
            content,
            "IP_CMN_SYS->REG_SW_RESET_CP0.all = BOOT_OTA_CMN_RESET_PASS_KEY;",
            f"{rel_path} 不应继续保留 boot OTA 自定义软复位 pass key 写法",
        )


def main() -> None:
    check_system_cmake()
    check_system_kconfig()
    check_kconfig_public()
    check_boot_cmake()
    check_api_cmake()
    check_app_control_store_flash_backend()
    check_uboot_ota_api_header()
    check_uboot_ota_api_source()
    check_uboot_recovery_api_header()
    check_uboot_recovery_api_source()
    check_boot_ota_handoff_header()
    check_boot_ota_handoff_source()
    check_app_only_trigger_sample()
    check_boot_soft_reset_consolidation()
    print("public_api_contract: ok")


if __name__ == "__main__":
    main()
