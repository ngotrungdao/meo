# Phase 15.2F.H — Foundation, offscreen AppKit and Metal

> **Historical record.** See the [author guide](../../language/native-packages.md#bridge-a-reviewed-block)
> for the current contract and the [three-host evidence](objc-verification.json)
> for the measured results and hashes.

The author targeted macOS arm64 with an 11.0 deployment floor and
the 27.2 SDK. The test Mac ran macOS 27.2.1 (26B131) on an Apple M4.
The session remained locked. The [independent program](../../../tests/fixtures/objc152fh/reference.m)
and [package provider](../../../tests/fixtures/objc152fh/desktop.m)
share the eight input bytes and an exact length and byte comparison.
A checksum of 1120 is reported only after that comparison succeeds.

| Boundary | Route from the baseline | Evidence on the Mac |
| --- | --- | --- |
| `+foundation` | Generated scalar class message to a private adapter | UTF-8 with a NUL, an accent and a supplementary character round-trips. Five UTF-16 units, empty input, nil for invalid UTF-8, independent data and string copies after mutation and pool marker destruction |
| `+appkit` | Generated scalar class message to a private adapter | An offscreen `NSButton` on the main thread changes enabled state, invokes its action, detaches and releases its target in order 1234. Missing selector checked before sending |
| `+newCopy:` | Generated one-shot registration, provider-owned GPU operation | Discover a real device, create two shared buffers, blit eight bytes, check completion and post the checked result |
| `+newHeld:` and `-invalidate` | Generated registration and disarm, private shared event | Cancel before the copy proceeds. Unblock the GPU without waiting, suppress the notification and free both buffers at completion |

The [instrumented client](../../../tests/fixtures/objc152fh/client.m)
forces a failure between the first and second buffer allocations.
It expects no post or acknowledgement, then retries. The held and normal
commands complete, with one revoked notification and zero live flights
and buffers. Reference device absence is reported as `device=absent`
and fails the hardware gate. The test also checks a deliberately
missing framework at link time. There was no visible window, focus
change or keyboard interaction. See 15.2H for that separate milestone.

Windows x64 and WSL Linux x64 use [C controls](../../../tests/fixtures/objc152fh/control.c)
for the byte copy, event order, callback and disarm. No Apple inputs
are linked. On all hosts, `meo create cli`, analysis with a standalone
compiler, relocated locked offline builds, `meo run`, release and debug
consumers exercise the same expected output. A missing provider and
an incompatible provider must preserve the previous runnable image
and leave no staged files. Restoring the library must permit a clean retry.

The framework adapter contains handwritten operations for framework
semantics, including the GPU ownership rules. Generated entry points,
reusable support and handwritten test and provider code are counted
separately in the [final measurements](objc-verification.md).
