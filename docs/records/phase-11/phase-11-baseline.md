# Phase 11.1 — Reproducible compiler baseline

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

All three hosts built from one source archive and ran the same bounded comparison.
The [measurements](phase-11-baseline.json) cover fresh runs of both installations.
Historical Phase 10 results do not establish coverage of this candidate.

## Inputs

The working tree was clean at `55811e5f041e9418c7a7f61f5824cd96abbb6ac0` before adding
the [comparison harness](../../../tests/harness/phase11_baseline.py) and documentation.
The archive excludes installed tools and local build products. [build.py](../../../scripts/build.py)
uses [compiler_sources.py](../../../scripts/compiler_sources.py) plus host-specific units,
checks the tracked `compiler/src/embedded_basic.h` against [embed_basic.py](../../../scripts/embed_basic.py)
and stages the library with its generated ownership marker. All hosts used the
same header digest. Preserve the archive before regenerating anything.

## Pairs

SHA-256 prefixes below identify compiler / installed library. Use the full hashes,
targets, Python and Clang versions in the [JSON](phase-11-baseline.json) for verification.
Both compiler trees target stdlib revision 49. Both catalogs report 49.
The hashes distinguish different package contents at that revision.

| Host and test compiler | Candidate | Retained 10.9-final |
| --- | --- | --- |
| Windows x64, Clang 23.1.5 | c98b50fe610f / ab45d83ac5db | c8ffe87b8718 / 7f4f5b26439a |
| WSL x64, Clang 21.1.8 | ac334591a31c / 2b4b09c2ba0e | d3f3c5430190 / 41647967e965 |
| macOS arm64, Apple Clang 21.0.0 | 722e9876b437 / 2b4b09c2ba0e | 635fdfa042ea / 41647967e965 |

Each `library.sha256` lists all 71 files in sorted path order, one lowercase digest,
two spaces, relative slash path and LF per row. The library ID hashes this file.
Changing only the Windows marker's CRLF to LF in memory reproduced the POSIX
manifest digest for each pair. The Clang versions describe the comparison and
candidate build. The original rollback build environments were not reconstructed.

## Build path

1. [Host CLI](../../../driver/cli) selects inputs, target and output mode.
   [driver_run_source_build](../../../driver/common/source_build.c) wires a
   graph and native adapters for loose sources. [package_run_build](../../../driver/common/package_compile.c)
   obtains entry sources from a package graph and configures library or executable output.
2. The in-memory `meo_generate_*` family in [compiler.c](../../../compiler/src/core/compiler.c)
   supplies caller streams, loaders and optional native callbacks to the same
   `compiler_generate_source_build`. Embedding alone does not launch a linker.
3. [compiler_load_modules](../../../compiler/src/core/compiler_modules.c) resolves imports,
   parses units and associates provider identities. The driver can load native
   source and mark linked externs in their declaring module. Validate generic
   names and selective imports, specialize functions, validate bodies and
   external support, then discover and seal specializations.
4. [emit_program](../../../compiler/src/codegen/c/emit_c.c) lowers bodies into temporary
   output, derives dispatch and effects, checks resource flow, suspension and
   static cycles, and selects reachable code. Preparation connects selected
   native inputs to output streams. Emission writes C and associated declarations
   for native validation. Skipping lowering loses language diagnostics.
5. The source driver saves successful output and calls the host executable builder
   unless emitting C only. Package builds finish streams and delegate publication
   to the host. [Toolchain adapters](../../../driver/toolchain) supply
   target, libraries and native units to Clang. The comparison times explicit
   C compilation and linking together, separately from MEO emission.

## State and cleanup

Inventory scope is compiler generation and its driver handoff. Runtime heaps
belong to the generated program. Follow [ownership](../../language/ownership.md) and
[native lifetimes](../../language/native-packages.md) when extracting a per-build context.

| Owner and mutable state | Borrow and release boundary |
| --- | --- |
| compiler.c — allocations, recovery, source_path, line, meo_disabled_features | Entry copies the build descriptor and initializes location and recovery. Source strings remain borrowed. Success and longjmp failure converge on release_allocations. |
| compiler_modules.c — modules, units, identities, package_resolver, package_context, use_installed_providers, default_binding_loader, default_bindings, sink_units, module_scope_count, compiler_readiness, ready_types and ready_ops | compiler_reset_modules clears callbacks and arena-backed registries before freeing blocks. Package data stays graph-owned. Redirect and embedded owner addresses are identity tokens. |
| compiler.c and sema — entry_module, functions, classes, structs, struct_layouts, map_types, nested_lists, function_index and unindexed | reset_project drops roots and calls reset_function_index, reset_generics and reset_nested_lists. Arena owns nodes. |
| frontend/parser_generics.c and parser_generic_validation.c — generic classes, structs, functions, struct specializations, counts, active expansion, type uses, pending calls, queue tails and cursors, seal flag, pending iterations, constraints and bound declarations | reset_generics rebuilds cursors and calls parser_reset_generic_constraints. parser_expressions.c has a separate persistent lambda_count. |
| sema_lookup.c, sema_flow.c and sema_specialization.c — locals, declared, current_class, current_struct, current_this_live, current_flow and next_iteration_id | reset_bindings clears lexical and flow state. Specialization initializes iteration numbering separately. The suspension pass uses a static unknown target sentinel. |
| compiler.c — function_output and Windows function_output_path | Close scratch stream and delete the named Windows file on release, then free the allocation chain. Caller destination streams remain caller-owned. |
| source_build.c and package_compile.c — meo_link_units, graph, merged header and library arrays, adapter paths, generated C, declarations, symbols and library header | Save and restore link units. Source driver frees graph after generation, restores borrowed arrays and frees merged storage and adapters. Package finish_stream closes completed streams. Host cleanup owns residual files and streams on error. |
| Host state — Linux selected_target and macOS stream_interrupted | Target points at a static descriptor. Stream guard scopes signal handling. Neither belongs to the compiler arena. |

## Test selection

Run hosts sequentially. Keep tests separate from timing and preserve logs on
any guard trip. Only the comparison and focused observations below ran here.

| Command or suite | Hosts, costs and side effects |
| --- | --- |
| scripts/build.py and tests/harness/phase11_baseline.py | All three, local CPU and disk. Require fresh stage and report paths. Compile two examples per pair, run counters and build a small in-process compiler probe. No package updates. |
| leaks --atExit and Clang sanitizers | macOS developer tools and WSL sanitizer runtimes respectively. Separate processes, logs and instrumented executables. |
| tests/fixtures/standard_package_tests.py | Platform package builds, subprocesses and scratch installations. Windows starts its own guard. Check windows_test_guard_tests.py first and never nest guards. |
| tests/harness/check_tcp_safety.py, check_tcp_lifecycle.py, check_tcp_guard.py | Synthetic counters, fake native APIs and supervised idle child respectively. The last samples host resources. Follow [host safeguards](../audits/l88-tcp-lifecycle.md). |
| run_phase9_compiler_probe.py, run_runtime_cases.py --async-audit, phase10_baseline.py, check_tcp_split.py and profile_tcp.py | Excluded. Fault sweeps, aggregate async cases, TCP workloads or repeated builds across hosts. Even the Phase 10 text option can include TCP. No 10.10 or stress authorization. |

## Reproduction

Use a fresh directory B on each host. Retained B locations are
`tiny/phase11/11.1-55811e5` on Windows and `~/meo-baselines/11.1-55811e5` on POSIX.
Create the archive once from the repository root and transfer the same file
and the new harness to each host. Use absolute paths for B and R.

```sh
git archive --format=tar -o source.tar 55811e5f041e9418c7a7f61f5824cd96abbb6ac0 compiler stdlib scripts third_party tests
mkdir -p "$B/src"
tar -xf source.tar -C "$B/src"
```

Windows PowerShell after extraction, with Python on PATH and a preprovisioned
LLVM root containing llvm/bin/clang.exe, ld.lld.exe and the mingw sysroot,

```powershell
$R = (Resolve-Path tiny/phase10/10.9-final/windows).Path
python -B "$B/src/scripts/build.py" --llvm-root "$R" --output-dir "$B/windows"
python -B tests/harness/phase11_baseline.py --source "$B/src" --compiler "$B/windows/meoc.exe" --reference "$R/meoc.exe" --save "$B/win1"
```

The local Python launcher was under `AppData/Local/Python/bin`. The retained
clang.cfg points at a local dist tree. Explicit --no-default-config and target,
sysroot and linker paths avoid relying on it. The [Windows workflow](../../../.github/workflows/driver-regression.yml)
still needs clean-runner provisioning verified. A source checkout alone lacks that bundle.

On WSL use the Linux filesystem for B, install Clang, LLD and GNU time,
and use the mounted repository for R. On macOS install Apple command line
tools with SDK and iconv. Run from the repository or copy the harness to
the indicated relative path. Choose one host per invocation.

```sh
case "$(uname -s)" in
  Linux) R="$PWD/tiny/phase10/10.9-final/linux"; D=linux; S=linux1 ;;
  Darwin) R="$HOME/meo-baselines/10.9-final/install"; D=install; S=mac1 ;;
esac
python3 -B "$B/src/scripts/build.py" --clang /usr/bin/clang --output "$B/$D/meoc"
python3 -B tests/harness/phase11_baseline.py --source "$B/src" --compiler "$B/$D/meoc" --reference "$R/meoc" --save "$B/$S"
```

The retained reference binaries are local prerequisites for exact comparison.
For each report directory inspect `report.json`, then `{candidate,reference}/{basic,text}/`
for accepted.meo, rejected.meo, program.c, app.exe and count.exe. Preserve
these paths when comparing C hashes because generated traces embed paths.

## Observations

Both pairs on all hosts printed 42 for direct console output and a trimmed
string parsed as int64. Both rejected the second line with exit 1 and preserved
the prior C byte-for-byte. After path normalization the diagnostics were
`main.meo:2: too many arguments to 'print'` and
`main.meo:2: string method 'count' expects 1 argument(s)`.
Windows C differences included trace and throw site paths across installations.

| Candidate | Basic emit / compile-link ms | Text emit / compile-link ms | Basic / text emitter peak KiB |
| --- | --- | --- | --- |
| Windows | 16730.67 / 880.76 | 52.76 / 864.45 | 10044 / 9364 |
| WSL | 9.58 / 247.12 | 7.49 / 255.55 | 4656 / 4612 |
| macOS | 123.47 / 79.17 | 7.64 / 64.87 | 3888 / 3936 |

Single observations include startup. Windows basic repeated in 62.01 ms with
identical C and 9352 KiB peak. The first delay is unexplained. Avoid performance
conclusions, particularly across WSL mount boundaries. [measure](../../../tests/harness/verify_phase9.py)
uses Windows peak working set, GNU time RSS or Darwin wait4 RSS. See JSON for
reference timings, execution times, sizes and C hashes.

Both pairs recorded 9 and 10 allocation attempts with 184 and 216 bytes peak
respectively and zero final bytes. The candidate-source compiler probe ran
phase9_resolution_compiler.meo, invalid count, then the original in one process.
Each return had balanced frees and zero blocks and bytes. Accepted C matched.
Peak was 327680 bytes and the final generation reported 20 attempts.
WSL text passed `-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all`
with `ASAN_OPTIONS=detect_leaks=1` and -lm. macOS `leaks --atExit --` reported
zero leaks for candidate/text/app.exe and sequence.exe with the fixture and bad.meo.

### Closure reproducer

In a fresh directory save the following as a.meo and run the report directory's
`sequence.exe a.meo /absolute/path/to/bad.meo` using its bad.meo. Compare first.c
and second.c separately after exit 0. The normal harness checks equality for
the original fixture only.

```meo
alias TextReader = string Function();
void main() { TextReader s_reader = () { return " 42 "; }; s_reader(); }
```

All three hosts produced different C. Windows encoded __meo_lambda_1 then
__meo_lambda_2 in closure type names. [lambda_count](../../../compiler/src/frontend/parser_expressions.c)
increments outside reset_project. Each probe peaked at 65536 bytes and ended
at zero. Preserve this case for 11.4. The baseline leaves compiler behavior intact.

## Rollback

1. Stop using the candidate path. No active installation or PATH was replaced.
2. Select R for the host above. Hash its meoc binary and regenerate the
   library manifest with the harness identity function in a fresh folder.
   Compare both full hashes to the host's reference entry before use. Stop
   on mismatch or missing files. Keep the entire sibling stdlib and Windows
   toolchain with that binary.
3. Point the build command back to R/meoc (R/meoc.exe on Windows). Run the
   comparison with a fresh --save path to recheck the reference first.
   Both retained examples and rejection checks passed in this run.

No release certification, full CLI/package link matrix, concurrent embedding,
fault injection, live network, long-running memory or handle audit was performed.
The counters establish cleanup for these paths only. Keep [V1 rules](../../language/specification.md)
and [shutdown guarantees](../../language/async-runtime.md) unchanged.
