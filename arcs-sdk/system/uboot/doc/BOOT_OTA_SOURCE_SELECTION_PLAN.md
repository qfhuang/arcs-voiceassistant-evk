# Boot Dynamic OTA Source Implementation Plan

> **For agentic workers:** REQUIRED: Use superpowers:subagent-driven-development (if subagents available) or superpowers:executing-plans to implement this plan. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add APP-triggered OTA source selection so `system/uboot` can reboot into upgrade mode and consume a package from flash offset or TF filesystem path, while keeping the OTA package firmware-only and resolving all write targets from the static partition table.

**Architecture:** Extend the existing `boot.mode=update` path with a boot-owned OTA request record, expose a small APP-side client API that writes that request, make request persistence depend only on a store abstraction whose concrete backend is chosen at compile time, and refactor boot OTA input into a reader abstraction that supports flash and TF file sources while reusing the current tar/xz partition write pipeline. OTA packages do not carry config/manifest metadata; boot loads `partab`, excludes OTA source partitions such as `OTA_TXZ`, and maps package file names to target partitions by partition name.

**Tech Stack:** C, EasyFlash, existing `boot_partab/boot_env/boot_ota` logic, SDK `modules/fs` and `disk/sdmmc`, FatFS, `build.sh`, Unity-style test projects, `arcs_evb` board verification.

---

## Chunk 1: OTA Request Protocol and APP API

### Task 1: Add a shared OTA request protocol and client API

**Files:**
- Create: `system/uboot/include/uboot_ota_api.h`
- Create: `system/uboot/api/CMakeLists.txt`
- Create: `system/uboot/api/uboot_ota_api.c`
- Create: `system/uboot/src/boot_ota_request.h`
- Create: `system/uboot/src/boot_ota_request.c`
- Create: `system/uboot/src/boot_control_store.h`
- Create: `system/uboot/src/boot_control_store_easyflash.c`
- Modify: `system/CMakeLists.txt`
- Modify: `system/uboot/Kconfig.public`
- Modify: `system/uboot/src/CMakeLists.txt`
- Test: `test/components/uboot_ota_api/CMakeLists.txt`
- Test: `test/components/uboot_ota_api/Kconfig`
- Test: `test/components/uboot_ota_api/prj.conf`
- Test: `test/components/uboot_ota_api/testcase.yaml`
- Test: `test/components/uboot_ota_api/test_uboot_ota_api.c`

- [ ] **Step 1: Write the failing request validation test**

Cover at least:

- valid flash request accepted
- zero-size flash request rejected
- TF request remains rejected before TF reader is wired
- empty TF path rejected
- request clear path removes pending state
- store backend is selected at compile time, not runtime registration

- [ ] **Step 2: Run the test to verify it fails**

Run:

```bash
./build.sh -C -S test/components/uboot_ota_api -DBOARD=arcs_evb
```

Expected:

- Build or link fails because `uboot_ota_api.*` and `boot_ota_request.*` do not exist yet

- [ ] **Step 3: Implement the minimal protocol and client API**

Implement:

- `uboot_ota_request_t`
- request save/load/clear helpers
- store backend abstraction
- `uboot_ota_start()`
- `uboot_ota_start_from_flash()`
- `uboot_ota_start_from_tf()`

Rules:

- request layer only depends on store abstraction
- backend implementation is selected at compile time
- default backend is EasyFlash
- write request first
- write `boot.mode=update` after request is complete
- keep boot-owned storage details out of APP business logic
- request only stores OTA source location; it does not store partition lists or write plans
- TF request type may exist in the protocol, but it should not persist successfully until chunk 4 wires the TF reader

- [ ] **Step 4: Run the test to verify it passes**

Run:

```bash
./build.sh -C -S test/components/uboot_ota_api -DBOARD=arcs_evb
```

Expected:

- Test project builds cleanly
- Unity test image links successfully

- [ ] **Step 5: Commit**

```bash
git add system/CMakeLists.txt system/uboot/include/uboot_ota_api.h system/uboot/api/CMakeLists.txt system/uboot/api/uboot_ota_api.c system/uboot/src/boot_ota_request.h system/uboot/src/boot_ota_request.c test/components/uboot_ota_api
git commit -m "feat(uboot): add ota request protocol and app api"
```

---

## Chunk 2: Boot Environment and Upgrade State Machine

### Task 2: Teach boot to consume the persisted OTA request

**Files:**
- Modify: `system/uboot/src/boot_env.h`
- Modify: `system/uboot/src/boot_env.c`
- Modify: `system/uboot/src/main.c`
- Modify: `system/uboot/doc/boot-design.md`
- Test: `test/components/uboot_ota_api/test_uboot_ota_api.c`

- [ ] **Step 1: Extend the failing test with mode/request sequencing expectations**

Add checks for:

- save request before setting update mode
- clear request before returning to normal mode
- preserve request on explicit simulated failure path

- [ ] **Step 2: Run the test to verify it fails**

Run:

```bash
./build.sh -C -S test/components/uboot_ota_api -DBOARD=arcs_evb
```

Expected:

- Test fails because boot env helpers do not expose the required sequencing helpers yet

- [ ] **Step 3: Implement minimal boot-side integration**

In `main.c`:

- load OTA request when `boot.mode == update`
- reject empty or malformed request
- route A/OTA update flow through request loader instead of fixed OTA partition only
- on success: clear request and switch to normal mode
- on failure: keep request and stay in update mode before reboot

In `boot_env.[ch]`:

- centralize new key names and helper wrappers

- [ ] **Step 4: Build a normal boot sample to verify integration compiles**

Run:

```bash
./build.sh -C -S samples/helloworld -DBOARD=arcs_evb
```

Expected:

- app image and external boot image both build successfully

- [ ] **Step 5: Commit**

```bash
git add system/uboot/src/boot_env.h system/uboot/src/boot_env.c system/uboot/src/main.c system/uboot/doc/boot-design.md test/components/uboot_ota_api/test_uboot_ota_api.c
git commit -m "feat(uboot): consume ota request during boot"
```

---

## Chunk 3: Source Reader Abstraction and Format Detection

### Task 3: Refactor `boot_ota` to read from flash or TF

**Files:**
- Create: `system/uboot/src/boot_ota_source.h`
- Create: `system/uboot/src/boot_ota_source.c`
- Modify: `system/uboot/src/boot_ota.h`
- Modify: `system/uboot/src/boot_ota.c`
- Modify: `system/uboot/src/CMakeLists.txt`
- Test: `test/components/uboot_ota_api/test_uboot_ota_api.c`

- [ ] **Step 1: Add a failing format-detection and request-routing test**

Cover at least:

- xz magic detected as `txz`
- valid tar header detected as `tar`
- unknown header rejected
- flash request routes to flash reader
- TF request is rejected cleanly before TF reader support lands

- [ ] **Step 2: Run the test to verify it fails**

Run:

```bash
./build.sh -C -S test/components/uboot_ota_api -DBOARD=arcs_evb
```

Expected:

- Test fails because no reader abstraction or format detector exists yet

- [ ] **Step 3: Implement the minimal reader abstraction**

Implement:

- flash reader using `boot_nvs_read()`
- source-open/source-read/source-close wrappers
- package format detection
- tar direct path that bypasses xz decode

Keep the existing target resolution model:

- OTA package only contains firmware files
- boot still derives target partitions from `partab`
- file names are matched against partition names
- no config/manifest parsing is introduced

Do not add TF support in this task yet.

- [ ] **Step 4: Run the test to verify it passes**

Run:

```bash
./build.sh -C -S test/components/uboot_ota_api -DBOARD=arcs_evb
```

Expected:

- Request/format tests pass at build level
- boot image still links

- [ ] **Step 5: Commit**

```bash
git add system/uboot/src/boot_ota_source.h system/uboot/src/boot_ota_source.c system/uboot/src/boot_ota.h system/uboot/src/boot_ota.c system/uboot/src/CMakeLists.txt test/components/uboot_ota_api/test_uboot_ota_api.c
git commit -m "feat(uboot): add ota source abstraction for flash packages"
```

---

## Chunk 4: TF File Source Support

### Task 4: Wire FS/SDMMC into boot second stage and add TF reader

**Files:**
- Modify: `system/uboot/Kconfig.public`
- Modify: `system/uboot/src/CMakeLists.txt`
- Modify: `system/uboot/src/sdmmc_init.c`
- Modify: `system/uboot/src/boot_ota_source.c`
- Modify: `system/uboot/CMakeLists.txt`
- Reference: `modules/fs/CMakeLists.txt`
- Reference: `modules/fs/Kconfig`
- Reference: `modules/fs/disk/sdmmc.c`
- Reference: `test/driver/lisa_sdmmc/`

- [ ] **Step 1: Add a failing TF-path integration test expectation**

Add checks for:

- TF request requires second-stage boot
- TF request rejects mount/open failure
- TF request path `/SD:/...` is accepted

- [ ] **Step 2: Run the build to verify missing TF dependencies**

Run:

```bash
./build.sh -C -S samples/helloworld -DBOARD=arcs_evb
```

Expected:

- Boot build fails or lacks symbols for disk/filesystem support before wiring dependencies

- [ ] **Step 3: Implement TF reader support**

Wire:

- `CONFIG_BOOT_OTA_SOURCE_DYNAMIC`
- `CONFIG_BOOT_OTA_SOURCE_TF`
- required `fs/disk/sdmmc` stack into standalone boot build
- TF reader open/read/close using mounted `/SD:/` path

Keep package semantics unchanged:

- TF only changes where the OTA package is read from
- it does not change how target partitions are selected
- target partitions still come only from `partab`

Keep this constrained to second-stage boot only.

- [ ] **Step 4: Rebuild to verify boot + app compile**

Run:

```bash
./build.sh -C -S samples/helloworld -DBOARD=arcs_evb
./build.sh -C -S test/driver/lisa_sdmmc -DBOARD=arcs_evb
```

Expected:

- boot external project compiles with TF support enabled
- sdmmc test project still builds cleanly

- [ ] **Step 5: Commit**

```bash
git add system/uboot/Kconfig.public system/uboot/CMakeLists.txt system/uboot/src/CMakeLists.txt system/uboot/src/sdmmc_init.c system/uboot/src/boot_ota_source.c
git commit -m "feat(uboot): support tf file ota source"
```

---

## Chunk 5: Board Verification

### Task 5: Verify FLASH and TF upgrade flows on real hardware

**Files:**
- Modify: `system/uboot/doc/boot-design.md`
- Modify: `system/uboot/doc/BOOT_OTA_SOURCE_SELECTION_DESIGN.md`
- Modify: `system/uboot/doc/BOOT_OTA_SOURCE_SELECTION_PLAN.md`
- Test: `test/components/uboot_ota_api/testcase.yaml` if needed

- [ ] **Step 1: Build the validating image**

Run:

```bash
./build.sh -C -S samples/helloworld -DBOARD=arcs_evb
```

- [ ] **Step 2: Verify FLASH-source OTA on board**

Validation should cover:

- APP calls `uboot_ota_start_from_flash(offset, size)`
- system reboots into boot update mode
- boot reads from flash offset
- boot loads `partab` and matches package file names to partition names
- boot upgrades successfully
- boot clears request and returns to normal mode

- [ ] **Step 3: Verify TF-source OTA on board**

Validation should cover:

- TF card inserted with OTA package at `/SD:/...`
- APP calls `uboot_ota_start_from_tf(path)`
- system reboots into boot update mode
- boot mounts TF storage and reads the file
- boot still loads `partab` and matches package file names to partition names
- boot upgrades successfully
- boot clears request and returns to normal mode

- [ ] **Step 4: Capture serial logs and conclusions**

Record:

- board model
- build used
- FLASH source parameters
- TF file path
- key boot log lines for source detection, package format detection, and final result

- [ ] **Step 5: Commit**

```bash
git add system/uboot/doc/boot-design.md system/uboot/doc/BOOT_OTA_SOURCE_SELECTION_DESIGN.md system/uboot/doc/BOOT_OTA_SOURCE_SELECTION_PLAN.md
git commit -m "docs(uboot): record ota source selection verification"
```

---

## Notes

- Do not copy `/home/openclaw/Work/ARCS/boot/src/fs` wholesale into `system/uboot`
- Prefer reusing SDK `modules/fs` and `modules/fs/disk/sdmmc.c`
- Keep boot request protocol boot-owned; APP must not manipulate internal keys directly outside the client API
- Keep OTA package firmware-only; do not add config/manifest/copy_to metadata into `ota.tar` / `ota.txz`
- Keep write target resolution partab-owned; APP must not pass partition write plans into the OTA API
- Board verification is mandatory before claiming completion of TF-related OTA support
