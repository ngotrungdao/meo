# Pico CDC fixture: offline inspection only

## Pico 2 W: historical buffer and allocation-failure firmware

This subsection records the earlier firmware and hardware observation. It is
not a description of all checks in the current source tree below.

That earlier fixture was cross-built and host-tested, then copied once with
user authorization. The user reported repeated four short flashes on the new
Pico 2 W, consistent with that firmware's checks completing; physical timing
was not independently measured or captured.
Generated Meo creates an eight-byte `NativeBuffer`,
writes edge-valued bytes, passes it through an unsafe synchronous C bridge,
and verifies the returned length and every modified byte. The bridge checks
the incoming bytes and XORs them; it does not call a Pico peripheral.

The test-only C harness intercepts `malloc`, `calloc`, and `free` in the
generated translation unit and tracks live pointers. It first requires the
normal run to leave none. It then reruns the generated entrypoint, injects a
failure on allocation attempt 2 (the buffer's byte allocation in this
generated program), and requires that an owner existed at the failure and
that fatal cleanup frees all tracked allocations. Its test-only `exit` hook
returns control to the harness after runtime fatal cleanup; this is not the
Pico SDK's actual process-exit behavior. It does not depend on `atexit`.
It does not cover all allocation sites, arbitrary native or SDK allocations,
static-root shutdown, callbacks, peripheral I/O, or prove leak freedom.

The LED wrapper gives three long startup pulses, then only after both checks
pass repeats **four short pulses** followed by 2 seconds dark. Each short
pulse has a nominal 0.12-second on time and 0.18 seconds between pulses.
Observe for at least 20 seconds; resets, stalls, faults, darkness, and other
patterns are inconclusive, not distinct diagnoses. The fixture has no
timeout. Host tests include bad input/output and a deliberately skipped
failure-path free, none of which produces the success pattern.

The local prepared image is
`C:\Users\darte\.copilot\session-state\abc0e37b-ec4c-459a-b99c-2f63438ed127\files\pico-interop\build\meo_pico2_buffer_selfcheck.uf2`
(588,288 bytes, SHA-256
`8F08FAA7BE7818643F5BDB2B36D2FE501707542F12EBE2ECD2BE3E41E114B836`).
Offline picotool metadata identifies `pico2_w`, RP2350 ARM Secure, SDK 2.3.1.
The 1,148 RP2350 UF2 payload blocks matched the linked binary, with 44
zero-padding bytes; one RP2040 compatibility block was present. Windows
host header validation and the Arm compiler both checked the generated
declaration against the bridge header. Arm disassembly shows the generated
call to the bridge. On 2026-12-16, a different USB identity appeared from
the preceding interop test; the user confirmed it was a different Pico 2 W
and separately authorized replacing its firmware. After hash and unique
volume-to-disk-to-USB parent checks, the image was copied once to
`D:\meo_pico2_buffer_selfcheck.uf2`; the copy API returned without error.
The copy alone does not establish execution or LED behavior. The user later
reported repeated four short flashes; only successful completion of both
checks reaches that repeating pattern. The image is temporary and must be
rechecked before use.
**Do not flash again without separate authorization and fresh image and
unique-device verification.**

## Current source: isolated buffer allocation and cleanup probes

The current `buffer_probe.c`, `buffer_selfcheck.meo`, bridge, and CMake
targets add three mode-specific images. These are source-level test scenarios,
not the earlier firmware or the hardware observation above. They share the
generated buffer self-check: the first-allocation mode stops before the
normal buffer exercise, the resize-failure mode reaches the injected resize,
and the finite batch exercises the normal buffer operations. The host
regression test `test_isolated_allocation_failure_resize_and_finite_batch`
exercises all three modes and checks the success-pattern timing; its negative
mutations ensure corrupted checks do not reach that pattern.

Each image first gives three long startup pulses (600 ms on, 600 ms off),
then waits 1.5 seconds. Only successful completion of the image's test
produces its repeating pattern: five short pulses for first-allocation
failure, six for resize-failure cleanup, and seven for the finite allocation
batch. Short pulses are nominally 120 ms on with 180 ms between pulses,
followed by 2 seconds dark. The pulse count identifies the image, not a
separate diagnostic emitted by the program. Faults, stalls, resets, missing
or other patterns are inconclusive, not distinct diagnoses; there is no
runtime timeout.

* `meo_pico2_first_alloc_selfcheck` injects failure on the first generated
  runtime allocation and requires zero tracked live blocks and requested
  bytes at failure and after fatal cleanup.
* `meo_pico2_resize_failure_selfcheck` begins with a valid eight-byte buffer,
  checks its bytes before resize, injects failure for the 16-byte resize
  allocation, then checks the original bytes again when that backing
  allocation is actually freed. It also requires zero tracked blocks and
  bytes after fatal cleanup. Because the runtime treats this as fatal, this
  does not test recovery by continuing to use the buffer after failed resize.
* `meo_pico2_buffer_soak_selfcheck` performs exactly 128 buffer lifetimes in
  one generated `main`. Each lifetime has seven allocation attempts; after
  each helper scope returns, the test requires zero tracked blocks and
  requested bytes and sleeps 10 ms. Its subsequent repeating LED pattern
  only reports completion; it does not run further allocation tests.

The C probe wraps `malloc`, `calloc`, and `free` in the generated translation
unit and accounts for its tracked pointers and requested sizes. This does not
track all Pico SDK or other native allocations. The failure modes use a
test-only `exit` hook to regain control after fatal cleanup; that hook does
not exercise actual process termination, `atexit`, or normal shutdown. The
finite batch checks scoped cleanup at its checkpoints, not shutdown cleanup.
These probes are not proof of leak freedom, general allocator behavior, or
Pico platform support.

As of 2026-12-16, the reported host run was 20 tests with one skip, and seven
Pico 2 W cross-builds succeeded. The three mode images below are temporary
artifacts:

| Target | Temporary image | SHA-256 |
| --- | --- | --- |
| `meo_pico2_first_alloc_selfcheck` | `C:\v4p-once-1216\build\meo_pico2_first_alloc_selfcheck.uf2` | `CE3CA941B7BE0101765221B76CDB0E831541E62C335D1A22ED60AE68C901D5E3` |
| `meo_pico2_resize_failure_selfcheck` | `C:\v4p-once-1216\build\meo_pico2_resize_failure_selfcheck.uf2` | `E3826BD5288078DF8DB6B1D3A1CA52BD7CAE35EA000EE2C91C87603FAF40D695` |
| `meo_pico2_buffer_soak_selfcheck` | `C:\v4p-once-1216\build\meo_pico2_buffer_soak_selfcheck.uf2` | `F5369014C3BAB1040A2F3DBFF52ADE79CCC51B42E603C87DCA651E94DFAD22DA` |

On 2026-12-16, an initial first-allocation flash attempt was interrupted;
its outcome is unknown. The user then reauthorized the copy. The same
previously user-identified Pico 2 W was present in BOOTSEL mode. After image
hash, board metadata, UF2 payload, and two unique volume-to-USB parent
checks, the first-allocation image was copied once to
`D:\meo_pico2_first_alloc_selfcheck.uf2`; the copy API returned without
error. This does not establish execution or LED behavior. The other two
images had not yet been copied for this test. The user subsequently
reported repeated five short flashes, consistent with the first-allocation
check succeeding; physical timing was not independently measured.

After the user reconnected the same Pico 2 W in BOOTSEL mode, the
resize-failure image's hash, metadata, UF2 payload, and unique device
identity were checked. It was copied once to
`D:\meo_pico2_resize_failure_selfcheck.uf2`; the copy API returned without
error. The user reported repeated six short flashes, consistent with the
resize-failure check succeeding; physical timing was not independently
measured.

After another BOOTSEL reconnection, the finite-batch image's hash, metadata,
UF2 payload, and unique device identity were checked. It was copied once
to `D:\meo_pico2_buffer_soak_selfcheck.uf2`; the copy API returned without
error. The user reported repeated seven short flashes, consistent with the
finite 128-lifetime batch succeeding; physical timing was not independently
measured. The repeating pattern does not continue the allocation test.

To configure the existing Pico SDK fixture for these targets, emit
`buffer_selfcheck.meo` with `--c-header buffer_bridge.h` and pass that C file
as `MEO_BUFFER_GENERATED_C` alongside the required `MEO_GENERATED_C` to the
LED CMake project. For example, with `$w` set to the temporary workspace used
by the [Pico 2 W SDK and build instructions](#pico-2-w-sdk-and-build-instructions):

```powershell
$buffer = (Join-Path $w 'buffer-selfcheck-generated.c').Replace('\','/')
dist\meoc.exe --emit-c --c-header tests\platform\pico2_usb_serial\buffer_bridge.h `
  tests\platform\pico2_usb_serial\buffer_selfcheck.meo $buffer
# Add "-DMEO_BUFFER_GENERATED_C=$buffer" to the existing CMake configure command.
cmake --build "$w\build" --target meo_pico2_first_alloc_selfcheck `
  meo_pico2_resize_failure_selfcheck meo_pico2_buffer_soak_selfcheck
```

This is a fixture cross-build, not a Meo Pico package build. The host test
also exercises the default `meo_pico2_buffer_selfcheck` target. Further
copies require authorization and fresh image and unique-device verification.

## Pico 2 W: Meo-to-SDK interop self-check

This separate fixture was built and copied once after user authorization.
The user subsequently reported repeated three short flashes on the Pico 2 W.
This observation is consistent with the Meo-to-SDK self-check returning
successfully; physical timing was not independently measured or captured.
`interop_selfcheck.meo` makes an unsafe external call with a 64-bit argument
to `interop_bridge.c`. The bridge calls the Pico SDK's `time_us_64()` and
`sleep_ms(20)`, and returns the measured elapsed microseconds; Meo requires
at least 20,000 before returning normally. It does not test a peripheral,
callbacks, buffers, allocation failures, or leak freedom. The bridge is a
test fixture, not the future Pico package.

The wrapper emits three long startup pulses, then, only after the Meo entry
returns zero, repeats **three short pulses** followed by 2 seconds dark. This
differs from the earlier self-check's repeating double pulse. Each short
pulse has a nominal 0.12-second on time, with 0.18 seconds between pulses.
The startup triple can be missed; observe at least 20 seconds. A fault,
stall, reset, failed initialization, or any other pattern is inconclusive,
not a distinct failure diagnosis. The fixture has no runtime timeout. No
serial access is used.

Host tests cover both LED backends, the successful generated Meo call, a
stubbed clock that makes the Meo check fail, out-of-range bridge arguments,
and the complete repeating success pattern. They do not prove physical
behavior. Header validation during Meo C emission uses the Windows host
toolchain; the Pico Arm C compiler also checks the generated declaration
against the bridge header via a forced include. Arm disassembly shows the
bridge calls to the SDK timer and delay functions. This is not a general
target ABI validation.

The prepared image is
`C:\Users\darte\.copilot\session-state\abc0e37b-ec4c-459a-b99c-2f63438ed127\files\pico-interop\build\meo_pico2_interop_selfcheck.uf2`
(585,216 bytes, SHA-256
`8F223A8F62ED811F58EC9E346F48C558E812ACC23E8561D13F3C3EB230AAA358`).
Offline picotool metadata identifies `pico2_w`, RP2350 ARM Secure, SDK 2.3.1.
The 1,142 RP2350 UF2 payload blocks matched the linked binary, with 164
zero-padding bytes; one separate RP2040 compatibility block was present.
On 2026-12-16, with user authorization and after the user reconnected the
identified Pico 2 W in BOOTSEL mode, the hash was rechecked and the only
removable volume was mapped twice to the unique RP2350 USB disk and its
VID_2E8A/PID_000F parent. The image was copied once to
`D:\meo_pico2_interop_selfcheck.uf2`; the copy API returned without error.
The copy alone does not establish execution or LED behavior. The earlier W
heartbeat's individual PnP identity was not recorded for comparison. After
the copy the user reported repeated three short flashes; only normal zero
return after the Meo check reaches that repeating pattern.
The local build reused the SDK, CYW43 driver and tools described below. Emit
the interop source with `--c-header interop_bridge.h`, then pass the emitted
file as `MEO_INTEROP_GENERATED_C` alongside the existing `MEO_GENERATED_C` to
the LED CMake project and build target `meo_pico2_interop_selfcheck`.
The session image is temporary; paths and hashes must be rechecked before
use. **Do not flash again without separate authorization and fresh image and
unique-device verification.**

## Pico 2 W: heartbeat copied, onboard LED flashing reported

The newly connected replacement is a **Pico 2 W**. Its onboard LED is on the
CYW43 wireless chip, not RP2350 GPIO 25. The variant of the earlier board is
unknown; the old `pico2` GPIO-25 images below cannot validate a W onboard LED.
On 2026-12-16, the user authorized the W-specific heartbeat. After verifying
the UF2 hash and unique RP2350 BOOTSEL volume, it was copied once to
`D:\pico2_led_heartbeat.uf2`; the copy API returned without error. The copy
itself does not establish execution or physical LED behavior. After the copy,
the user reported, “saw it's flashing now,” referring to the onboard LED. This
records a user-reported physical LED/heartbeat observation on this Pico 2 W,
not verification of the nominal 1-second on/off cadence or a platform-support
guarantee. The heartbeat is host-compiled C, not Meo execution, and does not
establish that Meo ran.
On 2026-12-16, with separate user authorization, the W Meo self-check below
was copied once to `D:\meo_pico2_led_selfcheck.uf2`; the copy API returned
without error. Its hash and offline board metadata matched, and two immediate
pre-copy checks mapped the only removable volume to the unique RP2350 BOOTSEL
USB disk and parent. The earlier W heartbeat's individual PnP identity was
not recorded for comparison; the user identified the board as Pico 2 W.
After the copy, the user reported repeated double flashes, but did not
confirm seeing the initial startup pulses. This is a user-reported
physical Pico 2 W observation, not an independently measured or captured
record, and does not establish exact timing. It is consistent with the
self-check succeeding: the wrapper repeats double flashes only after
`meo_generated_main` returns normally with zero following the checks.
The single startup triple can be missed. No serial access was made on the
replacement.
**Do not flash again without separate authorization.**

Two images were built for `PICO_BOARD=pico2_w`, SDK 2.3.1, RP2350 ARM-S:

* Native C diagnostic: `%TEMP%\meo-pico2w-e8288dde4b2d4f09a407d820654ff2b7\build\pico2_led_heartbeat.uf2`
  (518,656 bytes; SHA-256 `07572D1C6251DF36AB25524EFBF8AEA2FC1743616E9553549BC373665BB8E0C5`).
  It is programmed to repeat with nominal 1-second on / 1-second off sleeps;
  the user reported seeing the onboard LED flashing, without confirming that
  exact cadence. This is only a hardware heartbeat, **not** evidence that any
  Meo test passed.
* Generated Meo self-check: `%TEMP%\meo-pico2w-e8288dde4b2d4f09a407d820654ff2b7\build\meo_pico2_led_selfcheck.uf2`
  (588,800 bytes; SHA-256 `4A53F666B8100C3DA57E0B66C62FD0ED92E48E35A17470F2F88FDEA011E425E6`).
  The wrapper's sustained double flashes after its startup triple are its
  normal-return signal; see the shared wrapper timing and limitations below.
  The reported repeated double flashes are consistent with that signal.

Both use `pico_cyw43_arch_none`, `cyw43_arch_init()` and
`cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, ...)`, without Wi-Fi association,
lwIP, or USB/UART stdio. Initialization errors enter a non-signalling loop;
the SDK cleans up a failed driver initialization. GPIO writes have no error
return through `cyw43_arch_gpio_put`, and an uncontrolled fault, stall, reset,
or physical failure has no guaranteed distinct indication. A static light,
missing flashes, resets, and anything except the sustained self-check pattern
are INCONCLUSIVE/FAIL-NOT-PASS, not a diagnosis. No LED signal proves leak
freedom or failure-path cleanup.

The SDK zip's `lib/cyw43-driver` was empty. The official SDK `2.3.1` git tag
`079c6f39023649b154152db30f1d781e884879bc`, `lib` tree
`f11c5c9ee93e4b1cbeb7186d2568296d226fd1c0`, pins driver commit
`055d64274b014dd7b1c2fc94d26e8a18face7124` from
`https://github.com/georgerobotics/cyw43-driver.git`. It was checked out in
the unique temporary workspace, not the SDK. Review its `LICENSE` and
`LICENSE.RP` (including binary redistribution conditions) and firmware
licenses before distribution; no driver source or firmware is vendored here.

The existing TinyUSB and picotool installations were reused; no lwIP or
Bluetooth download was needed. Offline `picotool info -a` identified both
images as `pico2_w`, SDK 2.3.1, RP2350 ARM Secure. UF2 payloads matched the
corresponding `.bin` files with zero padding (48 and 204 bytes respectively);
each also has one SDK RP2040 compatibility block. Host stubs tested both
board backends, init failure, the distinct heartbeat, positive and mutated Meo
semantics, nonzero return, and stalls; they do not prove physical behavior.
Generated C was re-emitted identically (SHA-256
`5D0A060AC3A3A20776F7B9A264A83F46F1FF3FCFB3E866E946A34F79FFDC6A18`).

### Pico 2 W SDK and build instructions

Build commands used, with existing local dependencies:

```powershell
$w = "$env:TEMP\meo-pico2w-e8288dde4b2d4f09a407d820654ff2b7"
$bundle = 'C:\Program Files\Raspberry Pi\Pico SDK v1.5.1'
$env:PICO_SDK_PATH = 'C:\Program1s\pico\pico-sdk-2.3.1'
$env:Path = "$bundle\gcc-arm-none-eabi\bin;$bundle\ninja;$bundle\cmake\bin;" + $env:Path
$generated = (Join-Path $w 'led-selfcheck-generated.c').Replace('\','/')
dist\meoc.exe --emit-c tests\platform\pico2_usb_serial\led_selfcheck.meo $generated
cmake -S tests\platform\pico2_usb_serial\led -B "$w\build" -G Ninja `
  "-DMEO_GENERATED_C=$generated" -DPICO_BOARD=pico2_w -DPICO_PLATFORM=rp2350-arm-s `
  "-DPICO_CYW43_DRIVER_PATH=$w\cyw43-driver" -DPICO_TINYUSB_PATH=C:/Program1s/tinyUSB/tinyusb-0.21.0 `
  "-DPICOTOOL_FETCH_FROM_GIT_PATH=$env:TEMP\meo-pico231-1c37a50847dd4d91bacb13902f27ac29\build-uf2-probe\_deps" -DCMAKE_BUILD_TYPE=Release
$cmd = 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build "' + $w + '\build"'
& $env:ComSpec /c $cmd
```

Select `-DPICO_BOARD=pico2` explicitly for the non-W GPIO-25 backend; the
fixture rejects an omitted or unsupported board and refuses W without the
driver. Keep the two board builds in separate directories.

## Earlier `pico2` GPIO-25 LED self-check (copied once; success not observed)

The copy history in this subsection describes the earlier build for board
variant `pico2`, whose SDK-default LED is GPIO 25; it does not describe the
separate Pico 2 W build above, and the earlier physical board variant remains
unknown. The startup and normal-return timing below comes from the shared
`led_wrapper.c` and applies to both board backends. CMake selects the W
CYW43 backend for `PICO_BOARD=pico2_w`; only the LED backend differs.

`led_selfcheck.meo` checks weak expiration across `continue` and `break`,
live weak reads, null-safe assignment/coalescing, and the
expected iteration count and sum (3 iterations and sum 5). Specifically, each
loop iteration requires the previous weak reference to be expired before a new
strong object is assigned to it; iteration 1 continues, iterations 2 and 3 are
summed by a helper that copies and reads the weak reference, and iteration 3
breaks. The loop-exit checks then require null/42 coalescing. The helper's
local strong object is destroyed on return, but no surviving weak reference
observes that destruction: this fixture does **not** test function-return
expiration. Each failed condition triggers a Meo integer fault;
`led_wrapper.c` displays success only if the generated main returns normally.
The generated source is built with `MEO_RUNTIME_VALIDATE`.
The wrapper uses the selected board's onboard LED, not USB or UART. It cannot prove
leak freedom, fault or allocation-failure handling, static-owner cleanup,
all runtime semantics, or full board/PIO support. This is a narrow on-device
self-check. A fault or hang can stop or reset the device or leave the LED in an
ordinary state rather than producing the success pattern. Faults, stalls, and
nonzero returns are all **INCONCLUSIVE/FAIL-NOT-PASS**; the LED cannot reliably
distinguish them. The SDK's `exit` path does not run `atexit` callbacks (see platform
support). The LED wrapper does not itself return from `main`; after a normal
zero return it loops in the success pattern, and after a nonzero return it
stays dark. No firmware timeout or distinct failure signal is claimed.

On boot, expect **three long flashes** (programmed sleeps of 0.6 seconds on and
0.6 seconds off). The programmed sleeps total 2.1 seconds of darkness between
the last boot flash and fixture entry, and 5.1 seconds from the first pulse to
fixture entry. These are nominal sleep sums, not measured physical timings;
execution and hardware overhead can make the actual intervals longer. Success
is **two short flashes** (programmed sleeps of 0.12 seconds each,
0.18 seconds apart), followed by 2 seconds dark, repeating continuously.
Observe at least 20 seconds: repeated startup triples indicate resets, and a
steady light, no light, different pattern, or failure to see sustained double
flashes is INCONCLUSIVE/FAIL-NOT-PASS. Runtime faults may stop or reset;
nonzero return and stall can both leave the LED dark. Do not infer success from
booting or from a single LED transition.

On 2026-12-16, immediately before the copy, the only removable volume was
`D:` (`RP2350`), mapped to the uniquely matched RP2350 BOOTSEL USB disk
(`VID_2E8A&PID_000F`). The unique USB-disk serial and PnP instance identifier
are omitted. The prepared 86,528-byte UF2's SHA-256 matched the value below.
It was copied exactly once to `D:\meo_pico2_led_selfcheck.uf2`; the copy API
returned without error. This records the copy result, not a physical
observation of the LED or proof that the fixture completed. The user later
reported not seeing the repeating double flash; whether the board was
replugged or the startup pulses were seen is unknown. This is not a pass. The earlier physical board variant is unknown.
Do not copy or flash it again.

Subsequent read-only Windows PnP and volume inspection found no present
`VID_2E8A` device and no RP2350 volume. This establishes only that Windows did
not enumerate a Pico USB device or mount its BOOTSEL volume at inspection; it
does not establish the board's power or physical-connection state, or whether
the firmware was executing. If this LED firmware is running, its USB and UART
stdio are disabled, so USB absence is expected; an unpowered or disconnected
board would also be absent. The inspection did not identify a BOOTSEL target
or authorize another write. Any separately authorized BOOTSEL flash requires
fresh verification of the exact target identity and applicable write
permission. Do not copy or flash this image again. The SDK's `pico2.h` sets
the default LED to GPIO 25; the linked wrapper
disassembly uses that pin, emits three 600 ms on/off pulses before calling
the generated main, and reaches the double flash only after a zero return.
The generated C and UF2 hashes still match those recorded below. Picotool
identifies an RP2350 ARM Secure image for `pico2`, but metadata and host
tests do not prove the installed image booted or that the LED is visible.
No observed startup can indicate an unobserved reset, no execution, or a
hardware/visual issue; observed startup followed by darkness can also mean
the Meo test faulted or stalled. Startup alone is not a pass.

An independent pure-C diagnostic was built without flashing, using the same
SDK, toolchain, board and picotool. It alternates GPIO 25 on/off with 1000 ms
nominal sleeps, without Meo or external wiring. Its UF2 is
`%TEMP%\meo-pico2-blink-e7e746b1e76f48138b07896d50736e37\build\pico2_independent_blink.uf2`
(12,800 bytes; SHA-256
`30DF0541050AAF9A57610ABAC39A4EC12A70251C3F5C91BE939C59D4522A79FD`).
Picotool reports RP2350 ARM Secure, `pico2`, SDK 2.3.1. A host GPIO stub
checked initialization and two alternating cycles, not real hardware or
timing. It has not been installed or observed; even a successful blink would
not prove the Meo checks passed.

Local regression: `python -B tests/platform/pico2_usb_serial/test_led_selfcheck.py`.
It compiles actual generated Meo with validation and tests normal and
deliberately wrong conditions on the host, including seven genuine Meo
integer-fault mutations and a genuine Meo infinite loop before the final
checks. Each generated C file is re-emitted and checked byte-for-byte before
compilation. A stubbed LED tests success, nonzero return, and stalled entry,
including the nominal startup sleep sums. Fixture executable runs use a
10-second host subprocess timeout; the deliberate Meo infinite-loop case uses
1 second. C emission subprocesses use a 60-second timeout, and non-Windows
host linking uses 120 seconds. Windows linking uses a helper with no explicit
timeout. The stub also terminates repeated LED sleeps
after a fixed call count, so timeout/stall behavior in this regression is
controlled by the test harness, not by firmware. It is not a physical board test.

Prepared image details (2026-12-16, before the one-time copy):
`%TEMP%\meo-pico231-1c37a50847dd4d91bacb13902f27ac29\build-led\meo_pico2_led_selfcheck.uf2`,
86,528 bytes, SHA-256
`3C752C345239390D2A2139341E4089522458F0634F7531EB91134B73CC7B4BB9`.
Picotool identified RP2350 ARM Secure, `rp2350-arm-s`, board `pico2`, SDK
2.3.1. The 42,760-byte binary has 4,640 bytes static RAM (272 vector table,
3,704 data, 664 bss), a 2,048-byte linker minimum heap and a 2,048-byte core-0
stack reservation. These are link-time figures, not peak heap/stack usage or
an on-board memory measurement.

The regenerated C input at `$w\led-selfcheck-generated.c` was independently
re-emitted byte-for-byte (SHA-256
`5D0A060AC3A3A20776F7B9A264A83F46F1FF3FCFB3E866E946A34F79FFDC6A18`).
The rebuild recompiled both that input and the wrapper. Offline UF2 inspection
confirmed the RP2350 ARM-S payload matches the rebuilt binary exactly, with
248 zero-padding bytes and one separate SDK RP2040-family compatibility block.
Host results: 3 LED regression tests (including seven fault subcases),
11 offline capture tests, and 9 stdio wrapper tests passed. These do not
validate actual RP2350 fault/reset behavior or physical LED timing.

Build used the existing SDK/toolchain and picotool (no downloads):

```powershell
$bundle = 'C:\Program Files\Raspberry Pi\Pico SDK v1.5.1'
$env:PICO_SDK_PATH = 'C:\Program1s\pico\pico-sdk-2.3.1'
$env:Path = "$bundle\gcc-arm-none-eabi\bin;$bundle\ninja;$bundle\cmake\bin;" + $env:Path
$w = Join-Path $env:TEMP 'meo-pico231-1c37a50847dd4d91bacb13902f27ac29'
$generated = (Join-Path $w 'led-selfcheck-generated.c').Replace('\','/')
dist\meoc.exe --emit-c tests\platform\pico2_usb_serial\led_selfcheck.meo $generated
cmake -S tests\platform\pico2_usb_serial\led -B "$w\build-led" -G Ninja `
  "-DMEO_GENERATED_C=$generated" -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s `
  -DPICO_TINYUSB_PATH=C:/Program1s/tinyUSB/tinyusb-0.21.0 `
  "-DPICOTOOL_FETCH_FROM_GIT_PATH=$w\build-uf2-probe\_deps" -DCMAKE_BUILD_TYPE=Release
$cmd = 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build "' + $w + '\build-led" --target meo_pico2_led_selfcheck'
& $env:ComSpec /c $cmd
Get-FileHash "$w\build-led\meo_pico2_led_selfcheck.uf2" -Algorithm SHA256
Get-Item "$w\build-led\meo_pico2_led_selfcheck.uf2", "$w\build-led\meo_pico2_led_selfcheck.bin" |
  Select-Object FullName, Length | Format-List
& "$w\build-uf2-probe\_deps\picotool\picotool.exe" info -a "$w\build-led\meo_pico2_led_selfcheck.uf2"
& "$bundle\gcc-arm-none-eabi\bin\arm-none-eabi-size.exe" -A "$w\build-led\meo_pico2_led_selfcheck.elf"
```

## CDC offline inspector

**Automated Windows serial capture has been removed as unsafe/unsupported.**
PnP lookup followed by opening a COM name has a device-reassignment race:
the opened device is not necessarily the identified Pico. Repeating the lookup
does not eliminate that race. The helper now neither enumerates nor opens any
serial device, asserts DTR, creates output files, nor starts worker processes.
Legacy `--serial`, `--output`, `--seconds`, `--wait-device`, and `--worker`
invocations explicitly return error **3** without accessing devices or output.
No replug is requested for this helper.

The old deadline could leave wrong trailing bytes queued while classifying a
saved prefix as `MATCH`; per-byte fsync also left gaps between reads that could
lose data. Neither a completion marker, an idle interval, nor a file's EOF
proves the device stream was captured completely. The offline inspector never
prints `MATCH` or returns success, even for exact fixture bytes. It reports
that unconsumed buffers, lost bytes, and prior capture/cleanup errors are
unknown; it cannot recover bytes that were never saved.

There is no longer a supervisor/worker lifetime to manage or orphan on
supervisor death. No Job Object or driver-termination assurance is claimed.
A driver may defer termination of a worker from an **older** capture attempt;
that cleanup remains unresolved by this change. This helper does not look for,
reap, or kill such processes, and does not prove their handles were released.

Local checks (no hardware):

```powershell
python -B tests/platform/pico2_usb_serial/test_capture_serial.py
python -B tests/platform/pico2_usb_serial/test_stdio_wrapper.py
```

Inspect an existing ordinary raw capture file with Python, on any platform:

```powershell
python -B tests/platform/pico2_usb_serial/capture_serial.py --input PATH_TO_EXISTING_CAPTURE.bin
```

The file is read only; raw bytes and their count are printed without modifying
partial captures. Use a stable local regular file, not a device path, pipe, or
file still being written. Exit **2** means offline inspection completed, with
`INCONCLUSIVE` or `FAIL` distinguishing missing/unverified output from a saved
fixture mismatch. Exit **3** means unsupported hardware capture or file-access
error (including permission errors), reported without an uncaught traceback.
Legacy output paths are never opened, even when inaccessible or already
existing. Argument usage errors use argparse's exit **2**. No exit **0** is
available. Inspection establishes neither leak freedom nor failure-path cleanup.

## Historical 2026-12-16 attempts (removed helper)

The following records describe earlier revisions, **not current guarantees or
instructions to retry**. Physical fixture completion remains unverified.

Initial bounded enumeration found the user's exact CDC parent on COM8, with a
started MI_00 serial interface. No reset was needed to try the still-connected
board. The first helper revision opened COM8, asserted DTR, and saved **88
bytes** before stalling, according to the historical report (not independently
verified here):

```text
b'MEO_USB_TEST_BEGIN: weak_cleanup regression fixture\r\nExpected Meo output:\r\ntrue\r\ntrue\r\n2'
```

File:
`%TEMP%\meo-pico-capture-2342a2e328f548a1a448121c8c3560fb.bin`.
The eight-second worker exceeded its 23-second external deadline; termination
also exceeded the five-second wait, exposing a supervisor exception that was
subsequently fixed. A later process listing showed no Python process from that
attempt. The reported bytes, if accurately captured, show that the previous
empty capture did not establish absence of device output. They do not
establish complete replay or explain the incomplete output.

The final one-byte revision was tried without reset for three seconds. It
again identified/opened COM8, but did not reach its `DTR_ASSERTED` log during
serial configuration. Its 18-second external deadline and five-second
termination wait expired; it correctly returned **3**, reported **zero bytes**
and **INCONCLUSIVE**, and preserved the empty file
`%TEMP%\meo-pico-capture-305071ddd7e5402080c8f2898de5046a.bin`.
Owned worker PID **2728** remained present at the first subsequent check after
its termination request, but was absent at the final check. This does not
prove graceful serial-handle cleanup. No unrelated process was stopped.
No automatic replay/reset was demonstrated.

Sixteen local capture tests and nine existing wrapper tests were reported passing
on that earlier helper. `git --no-pager diff --check` was also reported zero.
Those now-superseded capture tests exercised real local
partial-file persistence and an owned simulated child timeout, mocked
asynchronous/cancelled reads, cancellation not completing, disk failure,
exact-device matching, ambiguity rejection, and no false pass for missing
output. These simulations do **not** validate the physical driver's
cancellation or cleanup. No new firmware was built or flashed in these
capture attempts. On-device fixture completion remains unverified.

For the earlier firmware attempt, which reported partial output through `3`,
and the broader platform context, see
[platform support](../../../docs/implementation/platform-support.md#pico-2-rp2350-feasibility-experiments).
