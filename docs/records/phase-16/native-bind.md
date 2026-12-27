# Phase 16.8 — Installed C binding author

> **Historical record.** See the [author guide](../../guides/native-review.md)
> and [installation guide](../../guides/installation.md) for current commands.

## Distribution decision

A driver subcommand would put the author's rule tables, archive reader,
templates and C++ runtime in the ordinary compiler distribution path. A
separate program adds one executable to the release and lets installations
that only consume packages omit it. The approved interface is
`meo-bind` beside `meo`. Neither compilation nor analysis looks up the
generator. The tool runs the installed driver on disposable projects to
exercise package resolution, locking, header validation and the real link.
There is no second Meo build planner.

| Operation | Reference implementation | Installed implementation |
| --- | --- | --- |
| Inspect configured public headers and constants | [Inspector](../../../scripts/native_review.py), [types](../../../scripts/native_types.py), [discovery](../../../scripts/native_discovery.py) | [Clang probes](../../../tools/bind/inspect.cpp), [project inputs](../../../tools/bind/project.cpp), compiled rules |
| Review decisions, compare changes, generate declarations and adapters | [Reviews](../../../scripts/native_author.py), [contracts](../../../scripts/native_contracts.py), [generator](../../../scripts/native_bindings.py) | [Compiled rules](../../../tools/bind/compile_rules.py) and embedded C templates, including records, resources, queues, worker and reply adapters |
| Prepare sample inputs | [SQLite](../../../tests/harness/native_generation_tests.py), [Nuklear](../../../tests/fixtures/nuklear158/generate.py), [LVGL](../../../tests/fixtures/lvgl159/recipe.py) | [Typed sample inputs](../../../tools/bind/sample_data.py), [native recipes](../../../tools/bind/samples.cpp), pinned local vendor files |
| Pin, verify, locked build, stage | [Project inventory](../../../scripts/native_review.py) | [Inventory](../../../tools/bind/inventory.cpp), [indexed archives](../../../tools/bind/archive.cpp), explicit runtime shipment |
| Validate and publish, verify extracted receipt | [Package](../../../scripts/native_package.py), [delivery](../../../scripts/native_delivery.py), [providers](../../../scripts/native_providers.py) | [Publication](../../../tools/bind/publish.cpp), [loader metadata](../../../tools/bind/providers.cpp), [receipt and archive](../../../tools/bind/release.cpp) |
| Objective-C, custom author-side Python plans and offline bitcode preparation | [Apple workflow](../../language/native-packages.md#generate-reviewed-objective-c-bindings), [private plans](../../../scripts/native_calls.py), [bitcode](../../language/native-packages.md#preparing-llvm-bitcode-offline) | Separate repository tools, outside the installed C command |

The repository build uses Python to parse the closed set of rule
functions, lower expressions and statements to C++17, and embed templates,
typed sample operations and Unicode collision keys. The executable
contains no Python interpreter or application plugin loader. User data
is JSON, TOML and local C inputs. Changes to the rule subset require a
rebuild and a comparison against the interpreter. Keep the reference
workflow for that comparison. The host code uses the driver's JSON reader,
the repository TOML parser and platform SHA-256 implementations.

## Comparison and rollback

The reference run freezes target declarations, decisions, sites and
generated files. Compare inspections without the tool identity and
inspection digest, then compare the expanded contracts, source map and
generated files. A native review binds the executable digest in place
of the reference script hashes. A review ID, receipt and ZIP containing
that identity necessarily change. The native workspace ZIP uses stored
entries, fixed metadata and UTF-8 names. The reference compresses files.
Compare extracted contents and use the trusted receipt of the actual
release. Never reuse an approval across that boundary.

Publication writes to a private directory under the destination. It
builds the real locked application for a delivered graph, links a
throwaway consumer referencing each export and rechecks original bytes.
The release directory is renamed first, followed by atomic replacement
of `current.json`. An interrupted replacement removes the unpublished
directory. Keep previous images and their receipts. To roll back, verify
the chosen previous image against its original receipt digest and restore
the saved pointer atomically. A consumer pinned to that directory can
continue using it throughout.

The native tests count outstanding value tables, child processes and
temporary directories after stack unwinding, including failed commands.
They also reject cleanup errors. These counters measure the author tool.
Meo allocations, C resources, pending callbacks and SQLite bytes have
their own checks. Controlled failures exercise allocation during staging,
receipt writing and the final pointer replacement.

## Reproduction

Build the matching compiler and installed toolchain according to the
[installation guide](../../guides/installation.md). Stage the three
[offline inputs](../../guides/native-review.md#reproduce-the-sample-archives).
Use a fresh output directory for the Python baseline. The test runner
itself requires Python. It removes Python from the search path of the
installed author and consumer commands.

```text
python -B scripts/build_bind.py --output <install>/meo-bind
python -B tests/harness/native_publication_tests.py --compiler <meo> --inputs dist --output <reference>
python -B tests/harness/native_bind_tests.py --compiler <meo> --inputs dist --baseline <reference> --report <metrics.json>
python -B tests/harness/native_bind_matrix.py --compiler <meo> --inputs dist --output <results>
```

Use the `.exe` suffix on Windows. The installed harness can also compute
the reference directly for the same staged vendor inputs without
`--baseline`. The queue suite's optional 15.11 archive is a separate
input. The installed harness exercises its eight accepted clicks and
ninth rejection on freshly regenerated widgets and compares the original
15.11 RGB digest. No display or input focus is required.

## Results

The [measurements](native-bind.json) cover Windows x64, WSL Linux x64
and experimental macOS arm64 in that order. They record the actual tool
hash, sample timings, generated C bytes, consumer sizes, runtime counters
and locked release results. The compiler, stdlib, LLVM and MinGW trees
and author binary are counted as regular files, excluding symlinks.
These are installed development payloads, not signed or compressed
release download sizes.

| Host | Author bytes | Installation bytes | Three samples | Locked workspace ZIP bytes | Rejected delivery cases |
| --- | ---: | ---: | --- | ---: | ---: |
| Windows x64 | 5,953,024 | 764,029,372 | Pass | 210,135 | 17 |
| WSL Linux x64 | 4,862,288 | 330,418,992 | Pass | 46,643 | 17 |
| Experimental macOS arm64 | 3,267,688 | 1,142,693,650 | Pass | 165,160 | 17 |

Each installed test extracted the release payload into an empty location,
removed Python and development tools from the author search path,
generated twice in different locations and used a separate created CLI
project. The Python test process compared target facts, contract expansion,
generated files and mapping against the same provider inputs. Windows
also compared the full generated package files to pre-migration
reference ZIPs. All three hosts preserved the old release on stale
tool identity and reproduced the new ZIP after relocation. The two
GUI frame digests matched the [15.11 baseline](../phase-15/publication.json).

Preparation includes inspection and any vendor build. Review plus
generation includes reinspection and the all-symbol build in the
relocated workspace. The final columns compare a clean release consumer
build and executable with 15.11. Times are individual measurements in
milliseconds. No historical author timings were recorded for these steps.

| Host and sample | Prepare | Review and generate | Build 15.11 | Build 16.8 | Exe bytes 15.11 | Exe bytes 16.8 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows SQLite | 2,272 | 8,570 | 3,709.97 | 4,055.48 | 1,471,488 | 1,471,488 |
| Windows Nuklear | 650 | 3,578 | 2,506.68 | 2,409.50 | 543,232 | 543,744 |
| Windows LVGL | 39,402 | 4,309 | 3,342.06 | 4,369.55 | 1,497,600 | 1,497,600 |
| Linux SQLite | 3,436 | 2,942 | 920.11 | 797.64 | 1,358,840 | 1,358,808 |
| Linux Nuklear | 249 | 1,540 | 1,360.20 | 1,279.07 | 493,960 | 494,648 |
| Linux LVGL | 18,621 | 1,151 | 1,071.33 | 1,054.92 | 1,456,976 | 1,456,560 |
| macOS SQLite | 1,085 | 1,205 | 345.25 | 345.61 | 1,368,232 | 1,368,232 |
| macOS Nuklear | 192 | 679 | 349.67 | 355.34 | 498,200 | 498,200 |
| macOS LVGL | 5,218 | 638 | 450.67 | 423.42 | 1,470,856 | 1,470,712 |

Windows LVGL's single clean build was 31% above the historical time.
The same run's Python reference package took 3,301.14 ms to build.
The generated package bytes matched. The author command is absent
from both consumer builds. Three additional clean builds of the matching
extracted reference package took 3,046.84, 2,992.21 and 3,039.44 ms
with the same executable size. The median was 3,039.44 ms. The initial
slowdown did not reproduce.

### Coverage and lifetime evidence

The 41 pinned public decisions are unchanged from 15.11. SQLite has
nine direct imports and one adapter, Nuklear has 21 direct imports,
and LVGL has seven direct imports and three event adapters. The portable
samples require no manual public decision in this selection. They do
require the [private provider work](call-plans.md) of 106 + 125 C and
header lines for Nuklear, 340 + 15 for LVGL and no handwritten SQLite
provider. The eight panel interface lines and additional prototype remain
one-off inputs. The earlier constructor and forwarding expressions are
typed operations. The native tool embeds the same templates and does
not infer extra pointer, callback or retention policies.

The installed test ran a release and a debug consumer, project tests,
read-only analysis with document close and server shutdown, version
and provider drift, recovery and the LVGL queue control. SQLite reported
peak bytes of 62,128, 62,104 and 65,408 respectively and zero final bytes.
The two GUI frames used scripted input. The ninth click was rejected,
eight were delivered and the controller closed with no live entries.
The 15.11 archive-only optional test was skipped in the queue harness
and the same scenario ran on each newly generated LVGL package.

The [compatibility matrix](../../../tests/harness/native_bind_matrix.py)
ran constants, package generation, records, event queues and registrations,
generated events and resources, private call plans, inline arrays, deferred
buffers, pull replies, synchronous replies, 144 scalar pairs and graph
publication on each host. Configured headers, author review with 33
rejections, thin review and shared delivery also passed. Four native
copy allocations had four matching frees, the resource group exercised
47 allocation sites per mode, and every recorded final tracked count was
zero. The [per-host data](native-bind.json) retains peaks, pending work,
owner counts and releases. Arbitrary third-party internal allocations
are outside these counters.

Linux additionally ran the author binary under ASan, UBSan and leak
detection for package generation, author review and workspace delivery.
Use the following after the normal build to reproduce the instrumented
run on that host.

```sh
python3 scripts/build_bind.py --clang /usr/bin/clang --output "$install/meo-asan" --sanitize --development "$work/asan-build"
export MEO_TEST_AUTHOR="$install/meo-asan"
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1
python3 tests/harness/native_generation_tests.py --compiler "$install/meo"
python3 tests/harness/native_author_tests.py --compiler "$install/meo"
python3 tests/harness/native_bundle_tests.py --compiler "$install/meo" --reuse-install
```

No live TCP, stress, 10.10, interactive desktop or release signing run
was part of this milestone. The outstanding focused Mac window check
remains separate.
