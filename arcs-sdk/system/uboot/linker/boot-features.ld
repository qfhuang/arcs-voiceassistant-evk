/*
 * uboot features descriptor — read-only struct placed at a fixed,
 * discoverable location so the app can query boot capabilities
 * (OTA, power-guard, …) without a shared-memory channel.
 */

    .uboot_features : ALIGN(4) {
        . = ALIGN(4);
        PROVIDE(__uboot_features_start = .);
        KEEP(*(.uboot_features))
        KEEP(*(.uboot_features.*))
        . = ALIGN(4);
        PROVIDE(__uboot_features_end = .);
    } >ROM AT>ROM
