# Pico CDC fixture: offline inspection only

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
b'VO4_USB_TEST_BEGIN: weak_cleanup regression fixture\r\nExpected Vo4 output:\r\ntrue\r\ntrue\r\n2'
```

File:
`%TEMP%\vo4-pico-capture-2342a2e328f548a1a448121c8c3560fb.bin`.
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
`%TEMP%\vo4-pico-capture-305071ddd7e5402080c8f2898de5046a.bin`.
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
