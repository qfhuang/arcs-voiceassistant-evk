# PDK Partition Table Generator

Reads a per-app `partitions.yaml` and generates C, CMake, pack, flash,
linker and report artifacts per the spec in
`docs/superpowers/specs/2026-04-17-pdk-partition-table-spec-design.md`.

## Install

```bash
pip install -r script/partition_gen/requirements.txt
```

## Use

```bash
python3 script/partition_gen/partition_gen.py \
    --input  apps/scanpen/res/partitions.yaml \
    --outdir build/scanpen/partitions \
    --flash-base 0x30000000 \
    --build-dir  build/scanpen
```

Generates under `--outdir`:

- `partitions_gen.h` — C macros + `g_partitions[]` extern declarations
- `partitions_gen.c` — `g_partitions[]` / `g_partitions_count` definitions
- `partitions_gen.cmake` — `set()` variables for CMake
- `partitions_gen.ld` — linker MEMORY regions (XIP partitions only)
- `pack_config_<storage>.json` — per-storage input for `script/bin_packer.py`
- `flash.sh` — `adb push` script routed by storage
- `partitions_report.txt` — human-readable layout with gaps

## CMake integration

```cmake
execute_process(
    COMMAND python3 ${ARCS_BASE}/script/partition_gen/partition_gen.py
            --input  ${CMAKE_CURRENT_SOURCE_DIR}/res/partitions.yaml
            --outdir ${CMAKE_BINARY_DIR}/partitions
    RESULT_VARIABLE _rc
)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "partition_gen failed")
endif()

include(${CMAKE_BINARY_DIR}/partitions/partitions_gen.cmake)
target_sources(partition_manager PRIVATE ${CMAKE_BINARY_DIR}/partitions/partitions_gen.c)
target_include_directories(partition_manager PRIVATE ${CMAKE_BINARY_DIR}/partitions)
target_include_directories(app PRIVATE ${CMAKE_BINARY_DIR}/partitions)
```

## Test

```bash
cd script/partition_gen && python3 -m pytest -v
```
