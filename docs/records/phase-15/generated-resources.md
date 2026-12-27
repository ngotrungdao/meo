# Phase 15.6 — Generated resources and buffers

> **Historical record.** See the [author guide](../../guides/native-review.md#generate-resource-owners)
> and [installation guide](../../guides/installation.md) for current instructions.

## Results

The [host reports](generated-resources.json) contain tool and fixture
hashes, generated package hashes, failure counts and cleanup checks. The
published package files matched byte for byte across all three hosts.
Release and debug both printed `42`. The native copy ledger finished at
four allocations and four frees. No outstanding handles, staged buffers,
pending accesses or live tracked runtime bytes remained.

| Host | Runtime sites tested twice | Native planning failures | Analysis failures | Generated code probes |
| --- | ---: | ---: | ---: | --- |
| Windows x64 | 47 | 75 | 4 | Allocation ledger |
| WSL Linux x64 | 47 | 96 | 4 | Allocation ledger, ASan, UBSan, leak detection |
| Experimental macOS arm64 | 47 | 96 | 4 | Allocation ledger, ASan, UBSan |

The 47 runtime sites give 94 fault runs per host. Native planning
and analysis use independent fixtures. Analysis finished at zero
tracked bytes. The native planning checks left no staged files.
The POSIX sanitizer runs cover the emitted program and its independent
units, plus the standalone staging probe. LeakSanitizer was enabled
only on Linux. The Windows and Mac evidence relies on the runtime and
native ledgers for leaks.

The quick tier, distribution verification, SQLite generation, author
review, configured headers, constants, deployment and lifetime controls
passed. Resource flow covered 91 rejected and 47 accepted cases. Scoped
buffers covered 18 rejections and 74 allocation sites in both failure
modes. The transfer suite exercised immediate reuse and heap allocation.
The initial Windows scoped-buffer probe invoked Clang without its MinGW
headers. The fixture now uses the shared bundled Windows build helper.
The corrected run passed. The bundled POSIX toolchain check applies
only to Linux and macOS. No stress, live TCP or interactive GUI tests ran.

## Reproduce

Use an extracted installation and run the hosts sequentially. On Linux
and macOS append `--sanitize` to the command below to exercise the native
control and allocation probe under the host Clang sanitizers.

```text
python -B tests/harness/native_resources_tests.py --compiler <meo> --report <out>/resources.json
```

The [test harness](../../../tests/harness/native_resources_tests.py)
creates a CLI consumer of a published package. It exercises check, build,
run, debug execution and rejected regeneration. A second, raw test emits
the same declarations and wrapper using the published C header. It
compiles the result with the [runtime allocation probe](../../../tests/fixtures/allocation_probe.c)
and the two independent C units. The probe counts a successful run and
fails each allocation both once and from that point onward. A live block,
invalid free or unbalanced native handle exits with a distinct failure.
The expected allocation diagnostics must remain visible.

## Obligations and observations

- **Fixed owners.** [A three-level group](../../../tests/fixtures/resources156/api.meo)
  acquires root, branch and tip. Each factory can fail before allocation
  or return an error with an owned output. Null on success is rejected.
  The [provider](../../../tests/fixtures/resources156/provider.c) checks
  child counts before every release, records order and checks the final
  native balance at process exit. Full success and a thrown exception
  release in order 3, 2, 1. Partial failures release only acquired nodes.
  Refused transfer preserves the owner. Accepted transfer closes it
  without calling the release function a second time.
- **Parent-owned children.** The [two-slot registry](../../../tests/fixtures/resources156/registry.h)
  exercises two concurrent sessions, a copied registry, invalid slot,
  wrong type, repeated deletion, disabled delivery, exhausted capacity
  and reuse at the same address. The test sets the generation and session
  counters near their limits directly. Retired slots stay unavailable
  until a new session. Exhausting the session counter fails closed.
  No heap allocation, callback queue or worker is needed for the registry.
- **Borrowed bytes.** The scoped wrapper obtains both sizes. Invalid
  ranges, misalignment and overlapping spans are rejected before vendor
  entry. The [staging probe](../../../tests/fixtures/resources156/stage_probe.c)
  injects allocation failure into the generated unit and verifies that
  the destination and output count remain unchanged. Native failure,
  negative, missing and excessive counts also discard the entire stage.
  A valid short write preserves trailing bytes. A present empty range
  transfers no bytes.
- **Retained bytes.** The [native store](../../../tests/fixtures/resources156/storage.h)
  keeps an independent copy. Its ledger records four successful allocations
  and four disposals, including a rejected installation. Replacement
  allocation failure leaves the old address installed. Cancellation
  during a read and close during installation both defer disposal until
  the last synchronous access returns. Detachment precedes release.
  Reentry, use of a copied owner and repeated close cannot free the copy
  twice.

A changed support header, invalid alignment, contradictory dependency or
capacity and conflicting scoped aliases must preserve the previous
publication, application and author inputs. There is no automatic
registration of vendor deletion hooks. Authors must connect them and
honor the synchronous detach and installation rules. This work makes no
claim for uninstrumented vendor internals or asynchronous retention.
