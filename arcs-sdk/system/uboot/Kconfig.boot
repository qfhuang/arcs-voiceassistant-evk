#
# Boot standalone Kconfig defaults that must stay local to the boot image build.
#

config LINK_OPTION_LISTENAI_LIBRARY_GROUP
    bool
    default y

config ARCS_HAL_EXT_RAM_SECTION
    string
    default ".ramcode"

config MEM_PSRAM_BASE
    hex
    default 0x28000000

config MEM_PSRAM_SIZE
    hex
    default 0x00800000

config MAIN_TASK_STACK_SIZE
    int
    default 2048

config MAIN_TASK_PRIORITY
    int
    default 1
