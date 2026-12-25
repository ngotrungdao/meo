# Phase 10.6 TCP declarations in source

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Contract and ownership

Revision 47 ships [ready.meo](../../../stdlib/net/src/net/ready.meo) beside
[api.meo](../../../stdlib/net/src/net/api.meo). Its manifest selected one native header. [Revision 48](phase-10-tcp-native.md) split that header into ordered inputs. It no longer declares the two owner types or eight
operations. The embedded snapshot includes both units. Install compiler and
stdlib together. To roll back, select the complete 10.5 revision 46 pair.

| Source declaration | Native step | Lifetime |
| --- | --- | --- |
| `listen` returning TcpListener | meoNetListen | Publish one listener after bind and listen succeed |
| `localPort` | meoNetPort | Query the existing listener |
| `connectAsync` | meoNetConnect | Retain the pending socket through completion or cleanup |
| `acceptAsync` | meoNetAccept | Publish an independent TcpStream |
| `readAsync`, `writeAsync` | meoNetRead, meoNetWrite | Retain the lease until final access and advance only by confirmed bytes |
| Both `close` declarations | meoNetRelease | Share the release path with implicit cleanup and defer physical close while watched |

### 10.6.5 Validation boundary

The existing Meo `raiseRuntimeError` translates the operation and code into
`NetworkError` at the caller. There was no additional public validation
that could move into an ordinary Meo body under the
[approved operation shapes](phase-10-readiness.md#1041-signature-mapping).
Direct initialization, receiver and strong buffer rules stay in the compiler.
Bounds, deadlines, destination revalidation and cancellation must agree
with the scheduler's actual lease and resumption point. Address conversion,
OS errors, partial transfers and reactor withdrawal stay in
the [native adapter](phase-10-tcp-native.md). No forwarding factory, second owner,
extra allocation or transfer replay was introduced. The C ABI is unchanged.

## Reproduction and results

Run [check_net_source.py](../../../tests/harness/check_net_source.py) with
`--compiler COMPILER --cc CC`. It uses a disposable installation at one
path, restoring the [legacy contract](../../../tests/fixtures/net_legacy.toml)
only after removing the source declaration from that copy. Each variant
runs in its own process. Compare all nine emitted files byte for byte,
including unused import and independent read and write selection. Check
both rejected calls preserve the previous C, and check the uncaught
exception points to main.meo line 3.

The [mixed caller](../../../tests/fixtures/modules/net_identity/main.meo)
catches errors across selective std.net and aliased builtin.net imports,
uses port zero, forces a duplicate bind, queries after close and transfers
one byte after the listener closes. EOF follows client close. An additional
comparison with the actual 10.5 compiler and library differed only in 12
escaped installation directory names per host in trace information.

| Host | bind / localPort codes | Mixed caller C bytes | tcp | tcp_async | tcp_flow |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows x64 | 10048 / 10038 | 381670 | 94 | 122 | 191 |
| Linux WSL x64 | 98 / 9 | 381782 | 94 | 122 | 194 |
| macOS ARM64 | 48 / 9 | 381082 | 97 | 122 | 238 |

The last three columns count positions tested separately with single and
persistent failures. Counts can vary with scheduling. Run
`run_runtime_cases.py --async-audit --test-case tcp tcp_async tcp_flow`
with compiler, C compiler and scratch paths. Coverage includes refusal,
timeouts, cancellation, invalid ranges, EOF and an 8 MiB transfer with a
one-byte staging budget. All hosts passed socket and shutdown checks.

Repeat the [10.5 memory gate](phase-10-readiness-implementation.md#1055-hard-memory-gate)
with revision 47. Run `run_phase9_compiler_probe.py --cc CC --run-generated`
again with `--positive tests/fixtures/modules/net_identity/main.meo` and
`--winsock` on Windows. The embedded TCP caller passed 69 compiler fault
positions on each host. Run `package_independence_tests.py --readiness-only`
for renamed providers, simultaneous use, native replacement and restoration.

All three hosts passed 772 rejection checks, package replacement, the
provider catalog, default bindings, the 32-round readiness stress run and
the intentional leak control. The factory and one-round stress sweeps
covered 100 and 49 positions respectively for each failure mode. Windows
also passed the standard package handle checks. Both POSIX hosts passed
the C/C++ export sanitizer suite and its negative controls.

Run `phase10_baseline.py` with a fresh save directory and then repeat
with `--audit-saved`. The final saved TCP sweeps passed 189 positions on
Windows, 194 on WSL and 259 on macOS for each failure mode. The Windows
allocation probe includes Winsock before windows.h via `MEO_TCP_PROBE`.

Use `--sanitize` on the new comparison and the readiness factory test on
both POSIX hosts with halt-on-error ASan and UBSan. Enable LSan on WSL.
On macOS disable ASan leak detection and use `--leaks` on separate plain
builds. ASan has limited support for context switches. Windows uses allocation
and handle accounting. No leak was detected on the tested paths. These
checks cannot exhaust every scheduling interleaving.
