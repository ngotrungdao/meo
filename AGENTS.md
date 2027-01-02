# Meo working guide

Start with the [topic index](docs/README.md#find-a-topic) and the [documentation guide](docs/internals/documentation.md) for handbook changes.

## Language design philosophy

Meo is an experimental, statically typed systems language with these goals:

- **No GC, no managed memory leaks.** Managed values have explicit ownership.
  Cleanup is deterministic on success, rejection, allocation failure and
  exceptional exits.
- **Ownership stays visible.** Declare owners with `own`, observers with
  `weak`, and embedded storage with `embed`. Values have no role modifier.
  Use `&` for an eligible owner's weak projection. Never infer ownership
  from a name or hide lifetime or copies behind implicit behavior.
- **Familiar to current developers.** Prefer ordinary C-family syntax and
  clear rules over novel notation. New syntax needs a strong reason and an
  explicit design decision.
- **Correctness before convenience.** Checked arithmetic, explicit conversions,
  checked indexing and explicit unsafe boundaries are part of the language.
  Debug and release builds must have identical observable arithmetic and
  floating-point semantics.
- **Design first.** The
  [V1 rule hierarchy](docs/language/principles.md#which-rule-governs)
  governs conflicts. Compare the documented rule, implementation and tests
  before changing either design or behavior. Do not silently invent syntax or
  change ownership, concurrency or ABI rules.
- **Make the language usable.** A good compiler also needs a small toolchain,
  good diagnostics, developer commands, debugger, LSP and editor integration.
  Prefer finishing an end-to-end user workflow over adding another isolated
  language feature.
- **Clang/LLD is the approved backend for the current MVP.** Alternative C
  backends, interpreters or bootstrap compilers require separate evaluation
  and approval. Keep the driver boundary clear enough to add them later.

## Core requirements when writing code

- **Preserve the memory contract.** Never hide or tolerate a memory leak or
  skipped cleanup. Tests that cover success and rejection must finish with zero
  live tracked allocations. Failed builds must preserve the previous
  executable or library and report the first error without losing cleanup
  evidence.
- **Keep compilation serialized.** Keep package locking and the existing single
  Windows package guard. Stop on an alarm.
- **Use the right lifetime.** Invocation state belongs in
  [CompilerContext](compiler/src/core/context/compiler_context.h). Do not retain
  callbacks, sources or graph pointers across compilations. Restore borrowed
  state before freeing scratch or arena storage.
- **Preserve [final value semantics](docs/language/variables.md#final-values).**
  Keep `final` contextual and limited to value bindings. Check writes before
  lowering, including native copyback and receiver mutation. Preserve ordinary
  weak expiry, copy and cleanup behavior. Run
  `python tests/language/variables/final_tests.py --compiler dist/meo.exe` for these changes.
- **Keep public contracts stable.** Do not change the public compiler API,
  ownership rules or ABI unless an approved work order explicitly requires it.
- **Keep the layering honest.**
  - shared command, policy and planning code belongs under `driver/common`;
  - host code owns only filesystem, process, path, pipe, signal and console
    behavior;
  - compiler analysis/ownership decisions stay independent of the C writer;
  - runtime code must remain readable source fragments, not generated-only
    edits.
- **Use one pipeline.** Project commands such as `run` and `debug` must reuse
  the package plan, lock, compile and atomic publication path. Do not create a
  second build path or duplicate command grammars in host files.
- **Follow the approved debugger layout.** Put new source-map code under
  `compiler/src/debug` and `compiler/src/codegen/c`, DAP logic under
  `driver/debug`, host process control under the matching `driver/host/*`
  directory, and editor integration under `editors/vscode`. Update
  `scripts/architecture.edges` only for reviewed edges.
- **Generated files are not sources.** Edit generated C's readable sources and
  runtime `.inc` fragments, then regenerate; never hand-edit generated headers
  or snapshots.
- **Diagnostics are part of correctness.** Include the source path, line/span
  and the first real failure. Do not add fallback behavior that masks an error
  or silently changes semantics.
- **Update the [roadmap](docs/roadmap.md)** when a milestone changes. Keep
  current architecture/design documents consistent with what actually shipped;
  historical records stay historical.

## Standard library changes

- Edit package sources under `stdlib`. Keep the revision, manifests,
  provider index and embedded sources consistent. Run `python scripts/embed_basic.py`
  after source changes and `python scripts/sync_toml.py --check` for the
  package copy of tomlc17. Update the vendor source and regenerate the
  copy with `python scripts/sync_toml.py` when necessary.
- Run `python tests/stdlib/packages/installed_packages_tests.py --compiler dist/meo.exe`
  against the installed packages. Keep parser ownership and host adapters
  in packages and binding policy in author tools.

## Testing and verification

Start with the [test placement guide](tests/README.md#where-to-add-a-regression).

- Test on **Windows x64 and Linux through WSL**. Run those test groups
  sequentially, not concurrently. If a change affects both platforms, a change
  is not validated until both pass. For a platform-specific change, run the
  affected host tests and the applicable portable tests on the other host; state
  any unrun platform explicitly.
- macOS arm64 is currently experimental. When changing a macOS-only path, test
  it on the remote macOS host (daongo@192.168.1.19) when available and report the result separately.
- Do not run stress tests, live TCP tests or the 10.10 rerun unless explicitly
  requested.
- Start ordinary changes with the lightweight tier:
  ```text
  python tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
  ```
  The tier definitions and prerequisites live in the
  [test inventory](tests/test_inventory.json) and
  [verification guide](docs/internals/verification.md). Use the current
  [installation guide](docs/getting-started/installation.md) for setup commands, never a
  historical phase record.
- **Required new regression path:** every user-facing change or bug fix must
  add or update a regression test that creates a real project with
  `meo create cli <name>`, builds it, and exercises it through `meo run` or
  the relevant CLI path. Check arguments, working directory, output or exit
  status as applicable. Do not rely only on a raw single-file
  `meo file.meo` or `--emit-c` fixture. Extend
  [driver_commands_tests.py](tests/tooling/cli/driver_commands_tests.py) or add a
  focused harness following the same rule. Low-level compiler/runtime tests
  remain required when the raw interface is the subject.
- Dependency or boundary changes require:
  ```text
  python -B tests/infrastructure/check_architecture.py
  ```
  Review and add policy edges individually; never regenerate the policy from
  an unreviewed report.
- Documentation changes must keep this passing:
  ```text
  python scripts/check_docs.py
  ```
  Run `python -B scripts/check_doc_examples.py --compiler dist/meo.exe` for example changes.
- Distribution, package or build-profile changes also run the relevant
  distribution verification and quick tier. Report passed, failed, skipped and
  unsupported checks separately.
- Current implementation scope and platform claims are in
  [status](docs/status.md) and the
  [platform matrix](docs/internals/platforms.md#current-platform-matrix).
  Do not claim broad platform support from a successful host build.
