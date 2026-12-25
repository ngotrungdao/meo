# Phase 11.20 — Stabilization candidate verification

> **Status:** current · **Authority:** stabilization verification record · **Owner:** verification

**Status — verified within the recorded scope.** This is not a blanket
cross-platform or memory-safety release claim. Unrun checks remain unverified
and are listed below.

## Candidate and baseline identity

- Worktree HEAD: `01d969804ab4e6263fad735cf61f02b476350fe8`, plus the current
  uncommitted working tree. The candidate is not represented by a clean commit.
- Candidate Windows distribution set: `fe4cba8b1619e09e9979ed5d7746cde3c62c9b216b15013efe541a0761cf678d`
  (stdlib revision 49).
- 11.1 baseline commit named by the baseline record:
  `55811e5f041e9418c7a7f61f5824cd96abbb6ac0`.
- Retained WSL 11.1 compiler:
  `ac334591a31cf72604f84676d942f8bbafb8a952b8a3c41710962cb46c76df88`;
  installed library set:
  `2b4b09c2ba0ea98cd23074a4a36a3c1d797bb848a9cf72ba2c291f61fbf3f7d2`
  (71 files, revision 49).
- Current WSL candidate compiler:
  `7d628f32295dba15a29d37c2a4d8a1449bf43ef48feb1ac80db9f62a5373bf4b`;
  library set:
  `c0a52c753c710cbd3c26455fdc48d0ebf6e0b7e9d0e50c91bee8ff566de47c93`
  (72 files including the distribution manifest, revision 49).

## 11.20.1 — Behavior/diagnostic comparison against 11.1

Executed on WSL with the actual current source and a fresh candidate build:

```text
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/meo-1120-linux/meoc
python3 -B tests/harness/phase11_baseline.py \
  --source /mnt/c/myFiles/Projects/newlang \
  --compiler /tmp/meo-1120-linux/meoc \
  --reference /home/dngo10/meo-baselines/11.1-55811e5/linux/meoc \
  --save /tmp/meo-1120-linux-report
```

Result: **PASS**.

| Probe | 11.1 | Current candidate |
| --- | --- | --- |
| basic accepted output | `42\n` | `42\n` |
| basic rejected first diagnostic | `main.meo:2: too many arguments to 'print'` | same |
| text accepted output | `42\n` | `42\n` |
| text rejected first diagnostic | `main.meo:2: string method 'count' expects 1 argument(s)` | same |
| generated C bytes, basic / text | 216166 / 230283 | 214584 / 227986 |
| executable bytes, basic / text | 47200 / 52328 | 47200 / 52328 |
| allocation peak / final bytes, basic / text | 184/0, 216/0 | 184/0, 216/0 |
| allocation attempts, basic / text | 9 / 10 | 9 / 10 |

The generated C is intentionally not byte-identical to 11.1 on these probes;
the behavioral, first-diagnostic, executable-size and allocation results are
equal. No blanket generated-output-identity claim is made.

## 11.20.2 — Ownership, cleanup, native and independence review

The following current-candidate checks were run during the preceding
stabilization work and/or freshly for this phase:

- `tests/harness/phase11_context.py` with the current Windows distribution:
  all five probes passed (`compiler_context_probe`, `source_build_probe`,
  `package_compile_probe`, `generic_pattern_probe`, `analysis_probe`),
  including repeated analysis, rejected-query reset, context destroy and
  zero final tracked allocations.
- Windows quick tier: architecture, generator freshness, embedded snapshot,
  default bindings, distribution manifest, external declaration compatibility
  and negative controls all passed.
- Allocation negative control: intentional 7-byte live allocation detected
  with status 98; ordinary probe reports zero live bytes.
- Failed-build negative control: pre-existing C output remains byte-identical
  after rejection, and the first diagnostic is reported.
- `tests/harness/class_copy.py` passed all positive copy cases, 21 rejection
  checks and qualified-constructor checks; every allocation site in each
  positive case was injected once and persistently with zero final tracked
  bytes.
- Native resource flow, package build/failure handling, CLI allocation status
  and standard-library distribution isolation tests passed in earlier
  current-tree runs recorded in their phase records. Native resources remain
  an explicit unsafe boundary.

No unresolved safety failure was observed in the tests actually executed.
This is regression evidence for exercised paths, not a formal proof.

## 11.20.3 — Timing, memory peaks and artifacts

The WSL 11.1 paired report above is a single matched-host run, not a benchmark:

| Measurement | 11.1 | Candidate |
| --- | ---: | ---: |
| basic emit / link / run ms | 8.61 / 235.06 / 1.11 | 7.72 / 209.67 / 1.10 |
| text emit / link / run ms | 9.53 / 231.73 / 1.18 | 7.63 / 217.76 / 1.05 |
| basic / text compiler peak KiB | 4552 / 4600 | 4800 / 4660 |
| generated C bytes basic / text | 216166 / 230283 | 214584 / 227986 |
| executable bytes basic / text | 47200 / 52328 | 47200 / 52328 |

The current Windows `dist` measurement (containing the restored full LLVM and
MinGW toolchain payload) is:

```text
installed 757,643,628 bytes; compressed 191,553,512 bytes; 12,532 files
```

`scripts/distribution.py --verify .\dist --source-root .` reports set
`fe4cba8b...` and stdlib revision 49. The current local toolchain payload is
larger than the earlier 11.17 measurement because `dist` was recreated from
the full pinned archives; sizes are not comparable across different toolchain
layouts. Timing and memory figures are not a stability guarantee.

## 11.20.4 — Clean installation, rollback and exclusions

Earlier in this candidate line, a source-only clean copy was built into a
separate Windows installation. Its manifest verified against that source,
and a console program compiled and ran from outside the repository
(`separate-install-ok`). The distribution/rollback harness passed:
managed-library replacement, rollback after failed publication, package
identity isolation and native hosts remained intact. The quick negative
control rechecked preservation of prior output after failure.

### Not run / still unverified

- No fresh Windows or macOS 11.1 reference comparison was run in this phase;
  the retained Windows reference installation was unavailable, and the macOS
  candidate/reference pair was not rebuilt and exercised here. The WSL pair is
  the only 11.20.1 reference comparison in this record.
- The complete Windows full matrix, WSL full suites and macOS full suites were
  not rerun after every late documentation/test-only change. Earlier focused
  evidence remains scoped to the paths it exercised.
- Stress tests, live TCP, 10.10, live network workloads, Android/iOS
  feasibility jobs and arbitrary native SDK/hardware tests were not run.
- The current dirty working tree is not committed; `set_sha256` identifies the
  Windows distribution content, not a source-control revision.

These exclusions keep the stabilization claim scoped to the tested candidate
slices. Any product release claim must either rerun these checks or state
these limits explicitly.
