# Pico 2 RP2350 feasibility experiments

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Pico 2 RP2350 feasibility experiments

Pico 2 remains experimental, not a supported platform. The USB fixture has
not completed a verified on-device run. Its current
[`capture_serial.py` helper](../../../tests/platform/pico2_usb_serial/README.md)
only inspects an existing raw file; it does not open or capture from a device.
Automated Windows capture was removed because COM-name identity can change
between lookup and open, and previous readers had worker teardown and
byte-loss/completeness problems. No replacement capture method is established.
Inspection cannot establish stream completeness or leak freedom.

A [historical native-buffer and allocation-failure firmware](../../../tests/platform/pico2_usb_serial/README.md#pico-2-w-historical-buffer-and-allocation-failure-firmware)
was host-tested, cross-built for Pico 2 W, and copied once with user
authorization to a different user-identified Pico 2 W. The user reported
repeated four short flashes, consistent with that firmware's synchronous
Meo/C byte-buffer round trip and tracked cleanup after one injected
generated-runtime allocation failure. Physical timing was not independently
measured. That observation describes the earlier image, not the current
expanded source probes. The current [separate allocation and cleanup
probes](../../tests/platform/pico2_usb_serial/README.md#current-source-isolated-buffer-allocation-and-cleanup-probes)
have been host-tested and cross-built for Pico 2 W; the reported 20 host tests
included one skip and seven Pico 2 W cross-builds succeeded. The temporary
first-allocation image was copied with user authorization after an
interrupted attempt of unknown outcome; the copy API returned without
error. The user reported repeated five short flashes, consistent with the
first-allocation check succeeding; physical timing was not independently
measured. The resize-failure image was also copied with user authorization;
the user reported repeated six short flashes, consistent with its check
succeeding. The finite-batch image was also copied with user authorization,
and the user reported repeated seven short flashes, consistent with the
finite 128-lifetime batch succeeding. The LED pattern does not continue
testing. These probes intercept generated-translation-unit
`malloc`/`calloc`/`free`; the failure-mode exit hook does not test actual Pico
process termination, `atexit`, or normal shutdown. They do not cover all SDK
or native allocations, prove leak freedom, or establish platform support.

A separate [Meo-to-SDK interop self-check](../../../tests/platform/pico2_usb_serial/README.md#pico-2-w-meo-to-sdk-interop-self-check)
has been host-tested, cross-built for Pico 2 W, and copied once with user
authorization. The user reported repeated three short flashes, consistent
with successful return after generated Meo called a C bridge that calls SDK
timer and delay functions and checked the result. Physical timing was not
independently measured. This narrow test does not establish peripheral
support, general target ABI compatibility, or leak freedom.

A separate [earlier `pico2` GPIO-25 LED self-check](../../../tests/platform/pico2_usb_serial/README.md#earlier-pico2-gpio-25-led-self-check-copied-once-success-not-observed)
has been built from generated Meo for `pico2`, with host positive and negative
checks, and copied once to the earlier user-identified board after uniquely matching
the device and UF2. The copy API returned successfully. The user later
reported not seeing the repeating double flash; whether the startup pulses
were seen or the board was replugged is unknown. A subsequent read-only
Windows inspection found no enumerated Pico USB device or RP2350 volume. This
does not establish the board's power or physical-connection state, or whether
the firmware was executing; this LED image disables USB and UART stdio.
Execution and fixture completion therefore remain unverified, not a pass. It
checks a specific weak-lifetime subset without USB capture:
weak expiration across `continue` and `break`, live weak reads, null-safe
assignment and coalescing, and the expected 3 iterations/sum 5. The actual
wrapper's startup and normal-success LED timings are documented with the
fixture.
The helper's local object is destroyed on return, but no surviving weak
reference observes it; function-return expiration is not tested.
Faults, stalls, and nonzero returns are INCONCLUSIVE/FAIL-NOT-PASS, not
distinct LED outcomes. Its host regression tests genuine Meo faults and a
Meo stall with controlled subprocess bounds, plus stubbed entry behavior;
the prepared firmware has no runtime timeout. The
self-check does not establish leak freedom, allocation-failure behavior,
static-owner cleanup, or full platform support. The one authorized copy is
not evidence of a physical run; do not treat it as a pass or as evidence of
leak freedom.

The earlier board's actual variant is unknown. The newly connected replacement
is a Pico 2 W: its LED uses CYW43, not GPIO 25, so the earlier non-W image
cannot validate its onboard LED. The [W heartbeat](../../../tests/platform/pico2_usb_serial/README.md#pico-2-w-heartbeat-copied-onboard-led-flashing-reported)
was copied once with user authorization; the copy API returned without error.
The user reported seeing the onboard LED flashing after the heartbeat was
copied. This is a user-reported physical LED/heartbeat observation on this
Pico 2 W, not confirmation of the nominal 1-second cadence or a platform
support guarantee. The heartbeat is host-compiled C, not Meo execution, and
does not establish that Meo ran. With separate authorization, the W Meo
self-check was copied once after artifact and unique BOOTSEL target checks;
the copy API returned without error. The user subsequently reported repeated
double flashes on the physical Pico 2 W, but did not confirm seeing the
initial startup pulses. The observation was not independently measured or
captured and makes no exact timing claim. It is consistent with self-check
success: the wrapper repeats double flashes only after `meo_generated_main`
returns normally with zero following the checks; the single startup triple
can be missed. The generated source uses `MEO_RUNTIME_VALIDATE` and checks
scope weak expiration across `continue` and `break`, live weak reads,
null-safe assignment and coalescing, and 3 iterations with sum 5. This narrow
on-device self-check does not prove leak freedom, fault or allocation-failure
handling, static root cleanup, or full board/PIO support. A heartbeat is not
a Meo pass. Further flashing requires separate authorization.
The W and non-W wrapper use the same nominal startup and success flash pattern;
only the LED backend differs: `pico2_w` uses
`pico_cyw43_arch_none`/`CYW43_WL_GPIO_LED_PIN`, while `pico2` uses
`PICO_DEFAULT_LED_PIN`/GPIO 25. The W build used SDK 2.3.1 and the SDK-pinned
CYW43 driver commit `055d64274b014dd7b1c2fc94d26e8a18face7124` in a temporary
workspace; the supplied SDK and repository were not modified, and no W driver
source or firmware binary is vendored by this repository. Third-party licenses
and binary redistribution conditions must be reviewed before redistribution.

A Windows build-only experiment used the existing `dist\meoc.exe` to emit C
for `examples\01_hello\main.meo` and `examples\05_weak_references\main.meo`.
The installed Pico SDK 1.5.1 could not configure `PICO_BOARD=pico2`: it
does not contain that board definition and defaults to RP2040. A separate
temporary checkout of Pico SDK 2.1.1 (commit
`bddd20f928ce76142793bef434d4f75f4af6e433`) configured for
`PICO_BOARD=pico2`, `PICO_PLATFORM=rp2350-arm-s` and linked three generated
programs: hello, weak references, and weak references with
`MEO_RUNTIME_VALIDATE`. No Meo runtime changes were needed for these builds.

The experiment used the installed SDK bundle's GNU Arm Embedded 10.3.1,
CMake 3.25.2 and Ninja 1.11.1. With the temporary SDK as `PICO_SDK_PATH`,
from the repository root, the essential PowerShell setup and C-emission
commands were:

```powershell
$workspace = Join-Path $env:TEMP 'meo-pico2-feasibility'
New-Item -ItemType Directory -Force $workspace | Out-Null
$env:PICO_SDK_PATH = 'C:\path\to\pico-sdk-2.1.1'
$env:Path = 'C:\path\to\arm-toolchain\bin;C:\path\to\ninja;C:\path\to\pico-sdk-tools\cmake\bin;' + $env:Path
dist\meoc.exe --emit-c examples\01_hello\main.meo "$workspace\hello.c"
dist\meoc.exe --emit-c examples\05_weak_references\main.meo "$workspace\weak.c"
# Save the CMakeLists.txt shown below in $workspace before configuring.
cmake -S $workspace -B "$workspace\build" -G Ninja -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DPICO_NO_PICOTOOL=1 -DCMAKE_BUILD_TYPE=Release
cmake --build "$workspace\build" --target meo_hello meo_weak meo_weak_validate
```

Replace the SDK and tools placeholders with the actual locations. The three
directories added to `PATH` must contain the bundle's Arm compiler, Ninja, and
CMake, respectively. In this example CMake is in the SDK tools bundle's
`cmake\bin` directory. Alternatively, leave CMake off `PATH` and use its
fully qualified executable path in both `cmake` commands. The workspace
`CMakeLists.txt` used for these commands is:

```cmake
cmake_minimum_required(VERSION 3.13)
include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(meo_pico C CXX ASM)
pico_sdk_init()

foreach(target IN ITEMS meo_hello meo_weak meo_weak_validate)
    if("${target}" STREQUAL "meo_hello")
        set(source hello.c)
    else()
        set(source weak.c)
    endif()
    add_executable(${target} ${source})
    target_link_libraries(${target} pico_stdlib)
    pico_add_extra_outputs(${target})
endforeach()
target_compile_definitions(meo_weak_validate PRIVATE MEO_RUNTIME_VALIDATE)
```

The compiler and Ninja from the installed bundle were put on `PATH`.
Generated C was compiled with the SDK's `-mcpu=cortex-m33 -mthumb
-march=armv8-m.main+fp+dsp -mfloat-abi=softfp -mcmse -g -O3 -DNDEBUG
-ffunction-sections -fdata-sections`; linking used `nosys.specs`, the SDK
RP2350 default memory map, and section garbage collection.

The linked ELF map and binary gave the following byte counts:

| Program | Flash image | Static RAM | Heap minimum | Stack reservation |
| --- | ---: | ---: | ---: | ---: |
| Hello | 43,280 | 5,436 | 2,048 | 2,048 |
| Weak references | 41,688 | 4,548 | 2,048 | 2,048 |
| Weak + validation | 48,336 | 4,572 | 2,048 | 2,048 |

Flash counts are the address span through `__flash_binary_end`, including
initialized RAM's flash copy and padding; static RAM sums vector table,
`.data`, and `.bss`. The heap minimum is a linker reservation, not a heap
limit or measured usage; the stack is in scratch RAM. No dynamic heap or
stack high-water mark was measured.

These are compile/link results only, not a Pico support claim or evidence of
ownership correctness or leak freedom: cleanup, allocation failure, leak
checking, and validator behavior were not executed. TinyUSB was not initialized
in the temporary SDK checkout; the generated entry point does not initialize
Pico stdio, so output is not established. Picotool was disabled, so no UF2 was
produced or validated. Nothing was flashed or run on the connected board.
Runtime behavior, 32-bit edge cases, I/O, failure paths and other embedded
platforms remain unverified. RISC-V targets and other hardware were not tested.

### Follow-up: SDK 2.3.1 on Windows

The same generated examples were cross-compiled with the SDK at
`C:\Program1s\pico\pico-sdk-2.3.1` (its version file says 2.3.1; this
directory is not a Git checkout). The existing tool bundle at
`C:\Program Files\Raspberry Pi\Pico SDK v1.5.1` supplied GNU Arm Embedded
10.3.1 20210824, CMake 3.25.2 and Ninja 1.11.1. The preceding CMakeLists and
commands are reproducible with that SDK path and these PATH directories:

```powershell
$bundle = 'C:\Program Files\Raspberry Pi\Pico SDK v1.5.1'
$env:PICO_SDK_PATH = 'C:\Program1s\pico\pico-sdk-2.3.1'
$env:Path = "$bundle\gcc-arm-none-eabi\bin;$bundle\ninja;$bundle\cmake\bin;" + $env:Path
$workspace = Join-Path $env:TEMP ('meo-pico231-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $workspace | Out-Null
dist\meoc.exe --emit-c examples\01_hello\main.meo "$workspace\hello.c"
dist\meoc.exe --emit-c examples\05_weak_references\main.meo "$workspace\weak.c"
# Save the preceding CMakeLists.txt in $workspace.
cmake -S $workspace -B "$workspace\build" -G Ninja -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DPICO_NO_PICOTOOL=1 -DCMAKE_BUILD_TYPE=Release
cmake --build "$workspace\build" --target meo_hello meo_weak meo_weak_validate
```

All three linked successfully. The generated-C flags included
`-mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mcmse
-mfloat-abi=softfp -ftls-model=local-exec -g -O3 -DNDEBUG
-ffunction-sections -fdata-sections`. These are **not** USB-enabled builds:
the SDK's `lib\tinyusb` is empty and CMake warned that USB support was
unavailable. The generated `main` does not initialize Pico stdio.

The ELF sections (`arm-none-eabi-size -A`) and linker symbols
(`arm-none-eabi-nm -n`) for these builds give the following bytes. Flash is
`__flash_binary_end - __flash_binary_start`, also equal to the `.bin` length;
static RAM is `.ram_vector_table + .data + .bss`. The minimum heap and
scratch-Y stack are reservations, not dynamic high-water measurements.

| Program | Flash span | RAM vector / data / bss | Static RAM total | Heap minimum | Stack reservation |
| --- | ---: | --- | ---: | ---: | ---: |
| Hello | 43,408 | 272 / 4,592 / 640 | 5,504 | 2,048 | 2,048 |
| Weak references | 41,824 | 272 / 3,704 / 640 | 4,616 | 2,048 | 2,048 |
| Weak + validation | 48,472 | 272 / 3,704 / 664 | 4,640 | 2,048 | 2,048 |

Flash starts at `0x10000000` and ends at `0x1000a990`, `0x1000a360`,
and `0x1000bd58`, respectively. The span includes the flash copy of
initialized data and alignment, not ELF debug sections.

For UF2, SDK 2.3.1's `pico_add_extra_outputs` invokes picotool for RP2350
post-processing and conversion; `PICO_NO_PICOTOOL=1` disables both. The
bundle's picotool 1.1.2 is RP2040-era, while this SDK requests picotool
2.3.0 or compatible. A separate build directory with the same flags **except**
`PICO_NO_PICOTOOL` fetched picotool 2.3.1 (tag commit
`2041936441b48a3cc53ae3da9e805229fe8f4e18`) and built it inside that
workspace with existing MSVC 19.52.37029, without libusb. The first build
failed with `No CMAKE_C_COMPILER could be found` and the corresponding CXX
error because the host MSVC environment was not initialized. Running the
build in the same `cmd.exe` process as
`call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"`
fixed it. The SDK's picotool fetch uses explicit `FetchContent_Populate`:
the attempted `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` did **not** prevent the
download. No SDK submodule or system installation was modified. Host
picotool compilation emitted MSVC warnings.

With the same `$workspace`, SDK and PATH as above, the actual configure and
build commands were as follows. The first command can access the network and
place fetched picotool sources and its local installation under the build
directory, even with the disconnected flag:

```powershell
cmake -S $workspace -B "$workspace\build-uf2-probe" -G Ninja -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DCMAKE_BUILD_TYPE=Release
# The initial build without the MSVC environment failed as described above.
$cmd = 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build "' + $workspace + '\build-uf2-probe" --target meo_hello meo_weak meo_weak_validate'
& $env:ComSpec /c $cmd
Get-ChildItem "$workspace\build-uf2-probe\meo_*.uf2" | ForEach-Object {
    & "$workspace\build-uf2-probe\_deps\picotool\picotool.exe" info -a $_.FullName
}
```

The resulting `meo_hello.uf2`, `meo_weak.uf2`, and `meo_weak_validate.uf2`
were 87,552, 84,480, and 97,792 bytes, respectively. Local
`picotool info -a <file.uf2>` identified each as `rp2350-arm-s`, RP2350,
ARM Secure, SDK 2.3.1, board `pico2`, with matching flash start/end and an
image definition. This is offline file inspection, not proof of boot or
board compatibility. These are build-only sample UF2s, **not an
observability/cleanup test artifact ready for use**; no firmware was flashed.

A future explicitly test-only image would need a wrapper that initializes
stdio and reports an unambiguous start, expected sample output, completion,
and failures; for UART the Pico 2 board defaults are UART0 TX GP0, RX GP1,
115200 baud. Use a suitable 3.3 V serial adapter and common ground, not 5 V.
USB serial requires a separately provisioned TinyUSB and a USB-enabled build;
it was not tested here. For meaningful cleanup evidence, instrument generated
allocation calls (including failure and realloc semantics), track live
blocks/bytes and invalid frees, exercise normal and injected-failure paths,
and report after static cleanup as well as on fatal exits. Include deliberate
leak/double-free and allocation-failure self-tests so missing output or a
stopped device cannot count as success. The SDK itself wraps allocator symbols,
so a probe must avoid conflicting linker wraps or accidentally counting SDK
allocations as Meo allocations. `MEO_RUNTIME_VALIDATE` is useful additional
evidence but is not a leak detector. UART/SWD setup, runtime output, cleanup,
failure handling and heap/stack peaks remain unverified, and any flashing
requires explicit user approval.

### Follow-up: external TinyUSB and USB-serial test image

The supplied source tree at
`C:\Program1s\tinyUSB\tinyusb-0.21.0` reports TinyUSB 0.21.0 in
`src\tusb_option.h` and includes `hw\bsp\rp2040`, which SDK 2.3.1's
TinyUSB CMake integration requires. The SDK's `src\rp2_common\tinyusb\CMakeLists.txt`
documents `PICO_TINYUSB_PATH` as the supported external-source option; it
defaults to `lib\tinyusb`. The SDK `lib\tinyusb` directory is empty. The
provided SDK directory is not a Git checkout, so its TinyUSB submodule's
recorded commit cannot be inspected and no comparison to a pinned SDK revision
is claimed. SDK 2.3.1 and the supplied TinyUSB sources were not modified.

Added `tests\platform\pico2_usb_serial` as reproducible build boilerplate.
`stdio_wrapper.c` is the C program entrypoint: it initializes SDK stdio and
calls the C entrypoint generated from
`tests\runtime\weak_lifetime\weak_cleanup.meo`. CMake renames only that generated
source's `main` to `meo_generated_main`, enables `MEO_RUNTIME_VALIDATE` only
for it, links `pico_stdlib`, enables USB stdio, and explicitly disables UART
stdio. This is a USB CDC serial build, not a UART fallback.

The build sets `PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=-1`, which makes SDK
USB-stdio initialization wait indefinitely for a host CDC connection before
the wrapper emits its first message. A future device run would need a host
connection before the image emits output; the current helper cannot provide
one. The CMake boilerplate does not encode this timeout itself: it is
supplied on the configure command line for this probe.
With the provided Windows paths and the existing Pico SDK tool bundle, the
build steps are:

```powershell
$bundle = 'C:\Program Files\Raspberry Pi\Pico SDK v1.5.1'
$env:PICO_SDK_PATH = 'C:\Program1s\pico\pico-sdk-2.3.1'
$env:Path = "$bundle\gcc-arm-none-eabi\bin;$bundle\ninja;$bundle\cmake\bin;" + $env:Path
$workspace = Join-Path $env:TEMP 'meo-pico231-1c37a50847dd4d91bacb13902f27ac29'
$generated = (Join-Path $workspace 'weak-cleanup-usb-generated.c').Replace('\','/')
dist\meoc.exe --emit-c tests\runtime\weak_lifetime\weak_cleanup.meo $generated
cmake -S tests\platform\pico2_usb_serial -B "$workspace\build-usb-serial" -G Ninja `
  -DMEO_GENERATED_C="$generated" -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s `
  -DPICO_TINYUSB_PATH='C:/Program1s/tinyUSB/tinyusb-0.21.0' `
  -DPICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=-1 `
  -DPICOTOOL_FETCH_FROM_GIT_PATH="$workspace\build-uf2-probe\_deps" `
  -DCMAKE_BUILD_TYPE=Release
$cmd = 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build "' + $workspace + '\build-usb-serial" --target meo_pico2_usb_serial'
& $env:ComSpec /c $cmd
```

`PICOTOOL_FETCH_FROM_GIT_PATH` reuses the already built SDK-compatible picotool
in the earlier temporary workspace, avoiding another download. The output
`build-usb-serial\meo_pico2_usb_serial.uf2` was produced and inspected with
that picotool; the SDK reported the external TinyUSB path as active during
configure. The artifact's concrete sizes and metadata are recorded in the
build record below; no board was flashed.

The picotool cache option is optional. On a fresh checkout, omit
`PICOTOOL_FETCH_FROM_GIT_PATH` to let SDK 2.3.1 use its normal CMake picotool
resolution (which may fetch picotool), or set it to a common directory that
already contains a compatible locally built picotool. The cache directory is
not part of the USB/TinyUSB build requirements. The supported USB source
selection is `PICO_TINYUSB_PATH`; a user working outside this Windows
machine should replace the SDK, tool-bundle, TinyUSB, and workspace paths
rather than copying the temporary absolute paths as requirements.

The generated UF2 is
`%TEMP%\meo-pico231-1c37a50847dd4d91bacb13902f27ac29\build-usb-serial\meo_pico2_usb_serial.uf2`
(128,000 bytes; SHA-256
`53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`).
Picotool 2.3.1 identified the family as `rp2350-arm-s`, target RP2350,
ARM Secure, SDK 2.3.1, board `pico2`, and feature `USB stdin / stdout`.
Its binary span is `0x10000000`–`0x1000f838` (63,544 bytes); the UF2 remains
128,000 bytes. ELF static RAM is 7,104 bytes
(`.ram_vector_table` 272 + `.data` 4,656 + `.bss` 2,176); linker heap
minimum and scratch-Y stack reservations are 2,048 bytes each. These are
static/linker measurements, not runtime high-water measurements.

The corrected UF2 was rebuilt with the same Pico SDK 2.3.1, external TinyUSB
0.21.0 source tree, and locally built picotool 2.3.1 described above. Picotool
inspection is file metadata only; no firmware was flashed or run.

The expected USB console sequence is:

```text
MEO_USB_TEST_BEGIN: weak_cleanup regression fixture
Expected Meo output:
true
true
2
true
3
0
MEO_USB_ENTRY_RETURNED_ZERO
```

`MEO_USB_ENTRY_RETURNED_ZERO` says only that the generated entrypoint returned
zero; it does not assert that fixture output was correct or that the test
passed. The nonzero counterpart is `MEO_USB_ENTRY_RETURNED_NONZERO: <code>`.
A valid fixture result would require the exact output above and zero marker,
with stream completeness independently established. Complete but different
fixture output is a failure, even when the zero marker appears. A nonzero
marker is a failure. Missing or incomplete output, a missing zero marker, or
unverified stream completeness is inconclusive; do not infer success from
partial output or the marker alone.

The fixture has no static owners: the strong and weak object variables in
`weak_cleanup.meo` are function-local. For this configured build, the SDK
startup in `src/rp2_common/pico_crt0/crt0.S` calls `main` and then `exit`; the
SDK 2.3.1 newlib implementation in
`src/rp2_common/pico_clib_interface/newlib_interface.c` defines `exit()` to
call `_exit()` directly, and `_exit()` does not return. Thus this Pico SDK
exit path bypasses `atexit` processing; this image establishes no static-root
cleanup result. The fixture exercises weak expiration across loop,
`continue`, `break`, and function-scope cleanup, with `MEO_RUNTIME_VALIDATE`
enabled, but is not an allocation-leak, injected-failure, static-owner cleanup,
or complete on-device runtime result. A local marker regression check is
`python -B tests/platform/pico2_usb_serial/test_stdio_wrapper.py`. Set `CC`
to a host GCC-compatible compiler executable (not a command with arguments) to
override automatic selection; an invalid `CC` is an error. On Windows the
bundled Clang uses the bundled MinGW configuration. No
firmware was flashed at this build stage; any flashing requires explicit approval.

#### On-device attempt stopped at identification (2026-12-16)

The prepared UF2's `Get-FileHash -Algorithm SHA256` matched
`53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`.
Offline `picotool info -a <UF2>` again identified the image as `pico2`,
`rp2350-arm-s`, RP2350 ARM Secure with USB stdin/stdout; this describes the
image, not the connected board.

Windows showed one removable `D:` volume labeled `RP2350` (FAT), mapped to
one USB disk identified as an RP2350 BOOTSEL device (`VID_2E8A&PID_000F`).
The unique hardware serial is omitted here because it identifies this
individual board; it is not a credential. Reading
`D:\INFO_UF2.TXT` returned `UF2 Bootloader v1.0`, `Model: Raspberry Pi
RP2350`, and `Board-ID: RP2350`. These identify RP2350 BOOTSEL, but do
not explicitly identify the board as a Pico 2. Because the required board
identification was ambiguous, no UF2 was copied and no serial port was opened.
The board remains in BOOTSEL; the on-device test is inconclusive, and there is
no runtime output or evidence of leak freedom, allocation-failure behavior, or
static-root cleanup from this attempt.

#### On-device follow-up after user authorization (2026-12-16)

The user identified the connected board as a Raspberry Pi Pico 2 and
explicitly authorized replacing its firmware. Immediately before copying,
Windows still showed exactly one removable volume, `D:` (`RP2350`, FAT),
uniquely mapped to one RP2350 BOOTSEL USB disk (`VID_2E8A&PID_000F`); its
hardware identity matched the device observed later in CDC mode. Unique
hardware and volume serials are omitted because they identify this individual
device. The only other mounted volume was the system `C:` drive.
`D:\INFO_UF2.TXT` still identified
the chip as RP2350 (`Board-ID: RP2350`), not the retail board model; the
user's Pico 2 identification and the uniquely matching live RP2350 BOOTSEL
identity were used together, without treating the INFO file as proof of the
board model.

The source UF2 was 128,000 bytes and its SHA-256 was
`53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`.
Picotool 2.3.1 reported `rp2350-arm-s`, target RP2350, image type ARM Secure,
`pico_board: pico2`, SDK 2.3.1, and USB stdin/stdout. After re-enumerating and
rechecking the unique volume-to-disk mapping, matching device identity, BOOTSEL
metadata, artifact hash, and UF2 metadata, the UF2 was copied once to
`D:\meo_pico2_usb_serial.uf2`; this was the single authorized flash, and the
copy call returned successfully. No additional flash attempt was made.

The same device then appeared as a USB CDC parent (`VID_2E8A&PID_0009`) with
one matching serial interface, `COM8`; unique PnP instance identifiers are
omitted. The interface's PnP parent matched the device identified in BOOTSEL
mode. COM8 was opened with DTR asserted. The captured output was:

```text
MEO_USB_TEST_BEGIN: weak_cleanup regression fixture
Expected Meo output:
true
true
2
true
3
```

The capture contains neither the expected final `0` nor
`MEO_USB_ENTRY_RETURNED_ZERO`. This result is **inconclusive**, not a pass and
not a confirmed fixture-output mismatch: required output and completion
evidence are missing. The first serial polling attempt had a nominal
35-second deadline, but its serial read did not return promptly and the host
command remained active beyond that deadline before yielding the partial
capture. A further attempt with a 10-second loop and 100-ms serial read timeout
also remained active for over a minute without returning output and was
stopped. Therefore a reliable bounded serial capture was not achieved, and no
additional output is claimed. This attempt provides no evidence of leak
freedom, allocation-failure behavior, or static-root cleanup.

#### Capture investigation (2026-12-16)

The same CDC parent and COM8 interface were still present, and the
interface's `DEVPKEY_Device_Parent` matched that parent. Unique PnP instance
identifiers are omitted. The reset interface `MI_02` also had that parent and
used WinUSB. The original UF2 on disk still had
SHA-256 `53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`.
No additional reset, flash, or device write was performed.

An independent Python `ctypes` Win32 `CreateFileW` probe of `\\.\COM8`
with read/write access, exclusive sharing, and overlapped mode returned
`INVALID_HANDLE_VALUE`, Windows error 5 (access denied). It therefore did not
assert DTR or read. A second probe verified the PnP parent again and launched
PowerShell's `System.IO.Ports.SerialPort` in a Python child with an eight-second
process timeout. It set DTR before opening at 115200 baud; `Open()` immediately
reported `Access to the port 'COM8' is denied`, and the child disposed the
port and exited 1. No data was captured. A process listing found no remaining
Python or picotool capture process, but did not establish who or what denied
access; an existing exclusive handle or a permission restriction are possible.
The port owner/cause remains unconfirmed. No unrelated process was disturbed
or terminated. Do not terminate unrelated processes or assume the port is free.
The local picotool 2.3.1 build supports file operations only, not device reset
commands; the Python environment has no `serial` module.

SDK inspection shows USB output calls `tud_cdc_write_flush()` and
`stdio_flush()` runs the driver's USB flush, but neither proves delivery to a
host. The wrapper already calls `fflush(stdout)` after each completion marker.
The configured newlib `_exit` loops on a breakpoint rather than performing
normal `atexit` processing or explicitly calling `stdio_deinit_all()`. A
pending USB transfer at return, a device fault/hang, and host capture failure
remain possible; their relative causes are unconfirmed. In particular, the
partial output is not proof of a Meo runtime bug. No diagnostic firmware was
built or flashed while the host could not open the port: it would not provide
a reliable comparison. The result remains **inconclusive**, with no new
evidence of leak freedom, allocation-failure behavior, or static-root cleanup.

The cause of the access restriction remains unconfirmed; do not disturb
unrelated processes or assume the port is free. Rechecking the PnP parent
before opening a COM name does not close the identity race. A diagnostic that
keeps USB service alive after flushing might investigate delivery timing, but
would not establish memory safety or replace a missing generated return.

#### Follow-up after unplugging and reconnecting (2026-12-16)

Present-device enumeration found the previously identified Pico USB parent
and its CDC interface; the interface's `DEVPKEY_Device_Parent` matched the
identified device. Windows again named that interface COM8. An exclusive
overlapped Win32 open succeeded and `EscapeCommFunction(SETDTR)` succeeded.
The capture child reported `OPEN_OK`, `DTR_ASSERTED`, and `READ_LOOP_ENDED`,
but no `RAW_HEX` lines: the recorded raw byte sequence was empty, not the
expected banner, fixture output, and zero marker.

This capture cannot establish that the board sent no data. The reader did not
set explicit COM read timeouts; it requested up to 4096 bytes and cancelled
pending overlapped reads after 500 ms. It did not retain any partially
transferred bytes when cancellation returned `ERROR_OPERATION_ABORTED`.
Moreover, the user had already reconnected the board before capture; connection
and firmware timing are not independently established. The child's intended
10-second read loop ended, but it did not report closing its handles. The
parent's 18-second subprocess timeout killed and reaped it; the outer command
itself remained pending beyond 30 seconds. A separate bounded open/close probe
also reported `OPEN_OK` but not `CLOSED`, and its 8-second subprocess timeout
likewise took over 30 seconds to return after killing and reaping the child.
The capture processes were no longer present afterward. No unrelated process
was touched, and no new firmware was flashed. The driver/close delay and the
first reader's cancellation handling are capture limitations, not evidence
of a runtime result.

Two targeted offline checks leave both device-side explanations open. Generated
non-Windows `meo_write` uses `fputs`; SDK 2.3.1's newlib `_write` reaches USB
stdio, whose output path calls TinyUSB's write flush but can stop on disconnect
or timeout. This does not prove host delivery, especially when the program
exits immediately. Conversely, in the actual ARM ELF,
`arm-none-eabi-objdump -d --disassemble=meo_generated_main` shows a 552-byte
entry frame (36 bytes saved registers plus 516 bytes local stack), and
`--disassemble=meo_validate_runtime.constprop.0` shows an 80-byte frame.
The wrapper saves another 16 bytes. These individual frames do not include
all callees, interrupt nesting, or dynamic high-water usage; they neither prove
nor rule out exceeding the 2,048-byte reserved stack. The generated code after
the previously observed `3` includes weak-owner cleanup and validation before
printing `0`, so a 32-bit runtime failure or stack problem also remains possible.
No leak, allocation-failure, or static-cleanup conclusion follows.

Later experiments with a removed helper reported 88 partial bytes through `2`,
not a completed run; see the [historical capture record](../../../tests/platform/pico2_usb_serial/README.md#historical-2026-12-16-attempts-removed-helper).
That report is distinct from the earlier firmware attempt's partial output
through `3` above and from the current offline inspector.

Further hardware investigation first needs a capture approach that addresses
device identity at open, byte retention and stream completeness, and worker
and driver teardown. No such approach is provided here. Larger-stack or staged
diagnostics remain possible future investigations, not established next-run
instructions; any flashing requires explicit user approval.

Windows native-header object inspection can
recognize x86-64 COFF declarations as well as legacy ELF objects.
The Windows build script compiles Meo itself with a supplied LLVM/MinGW
bundle. Windows source, application-package, and library-package builds use
Clang, including packages with non-ASCII names, with supported COFF archives
or DLL providers. Source `--emit-c` with headers also validates with Clang.
Windows linking rejects legacy ELF native archives; emit-C-only validation can
still inspect them.
A separately tested COFF archive inspector handles GNU and Microsoft linker
indexes, counts supported weak function aliases as providers, and rejects
embedded linker directives. An experimental generated-COFF object check rejects
native-symbol shadowing and permits only explicitly allowlisted DLL export
directives. Clang-native header validation includes Unicode paths, struct
layout checks, and fixed-arity validation. COFF/DLL provider accounting
is connected to production source and application-package builds. Windows Clang command construction has been tested
with bundled LLD and a MinGW sysroot, including paths with spaces and Unicode.
An isolated child environment excludes compiler search-path variables.
Separate generated-object and native-link commands have also been exercised
with real executable and DLL outputs. Export isolation has been checked against
a real Clang DLL, including removal of an unlisted ordinal export. A private
Clang DLL builder now compiles generated Meo library C, links supported native
provider snapshots, checks its object,
isolates exports to the generated header, and preserves the final DLL name for
linked consumers. It has passed dynamic, threaded, and directly linked C
consumer tests and allocation-failure sweeps. Library packages with no native
providers or supported COFF/DLL providers use private staging and inherit
normal output-directory permissions when published. Unicode package DLL names
must be representable in the active Windows code page for implicit linking;
unrepresentable names are rejected. Published DLLs load by wide path. Direct DLL
linking and import-provider matching have also been exercised with LLD; import
matching alone does not establish that every call uses the expected provider.
The DLL witness checks that the linked function thunk
targets the import slot for the expected DLL and symbol; tests include a
shadowed function under forced duplicate-symbol resolution whose import table
alone still looks correct, protected DLL snapshots, mixed static/DLL witnesses,
malformed images, and allocation failures.
Supplied headers and their transitive relative includes are still reopened by
path rather than protected across validation and generated-C compilation, so
the production native-link path is not yet safe against concurrent header
replacement. The tested Windows LLD 23.1.5 rejects relocatable
`-r` links, so the Linux partial-link provider witness cannot be reused directly.
COFF object aliases and PE witness checks have been tested with strong and weak
providers, including weak-provider substitution. Archive rewriting preserves
the original index entries and adds witness aliases. Marked snapshots remain
write-locked while Clang links, and failure cleanup has been tested. A private
Windows staging helper atomically creates a
user-restricted directory, locks its resolved ancestors against replacement,
and removes the directory by handle; restricted-token and cleanup probes pass.
It protects ordinary source and application package executable staging and
Clang native snapshots. COMDAT provider sections are currently rejected by the
marker.
