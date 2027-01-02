# Phase 45 — Adopt the new Meo ownership syntax in Meow

> **Status:** three-host development pin updated, release qualification pending · **Authority:** Meow adoption checklist · **Owner:** Meow maintainers

The bootstrap regression in [meow_tests.py](../tests/meow_tests.py)
uses a private candidate pin. It builds and runs a project with
`show(&person)` and rejects `show(&observer)` for an already weak observer.
Keep the distribution pin unchanged until the coordinated qualification.

Follow the [language work order](../../plans/phase-45.md) for syntax,
migration and compatibility. Meow remains a separate program written in Meo.
The compiler owns all language checks. Meow owns its product sources,
catalogues, SDK adapters, templates, dependencies and installation checks.

## 1. Prepare a compatible development build

1. Retain the last verified toolchain, source revision, locks and pin for
   rollback. Stage the migrated sources separately. Build Meo from C with
   the matching migrated stdlib. No working Meow is needed to build Meo.
2. Verify the staged distribution and host Clang/LLD. Generate a temporary
   **single-host** candidate with [meow_pin.py](../scripts/meow_pin.py).
   Follow [the development instructions](../README.md#build-with-a-host-qualified-compiler-pin)
   and use the staged Clang wrapper on POSIX. Supply the candidate via
   `--pin` to bootstrap and `MEOW_PIN` to checks that consume it. Keep
   [the committed pin](../bootstrap/compiler-pin.json) intact while testing.
3. Use the shared [seed verifier](../../scripts/bootstrap_seed.py). Build
   the [package tool](../../tools/packages/README.md) with that pin beside
   the compiler, outside its immutable cache. Run [build.py](../bootstrap/build.py)
   against the candidate with an isolated owned cache. Verify locked offline
   compilation, seed install, `doctor`, `bootstrap status` and the second
   build using the cached compiler. Inspect `meow/build/meow-receipt.json`
   for the selected pin, Meow input digest and resulting binary digest.
4. Exercise wrong host, stale input, compiler and stdlib mismatch, tampered
   toolchain, interrupted promotion and a concurrent cache reader. Keep
   the lock, leases and journal effective. Preserve one active compiler and
   at most one verified rollback after cleanup. Only clean owned staging
   data. Leave no persistent compiler copies in system temporary folders.

## 2. Migrate the product and its outputs

| Area | Work and acceptance |
|---|---|
| [Source](../src) and [host](../host) | Convert all Meo modules and declarations. Keep native names, signatures and the host's filesystem/process responsibilities. Check SDK service bindings `s_record` and `w_record`, parser aliases, bootstrap file handles, cleanup and failure paths. |
| [Template catalogue](../catalogue/templates.toml) | Keep `cli` and `package` delegated to the corresponding Meo generators. Keep `c-library` backed by `lib` and `app` by `cli`. Convert both [template files](../templates) and substitutions, including interpolation, error paths and public C exports. Compile the generated files. |
| [Packages](../packages) and [applications](../applications) | Migrate sources, starters, native wrappers and consumer code together. Exercise Nuklear, SDL, SQLite, notes, typography, workbench and shared-library clients. Preserve package identities and native layouts. Leave optional AI packages under [CLI experiments](../../experiments/cli/ai). |
| [SDK adapters](../adapters) | Audit generated sources, launch and debug recipes, session paths and SDK inventories. Refresh affected SDK inputs through their owning tools. Retain data-driven host, Android and iOS recipes. No new target-specific compiler policy. |
| [Tests](../tests/README.md) and [docs](../docs/README.md) | Convert embedded programs and negative controls, expected ranges, editor actions, sample commands, current guides and template tests. Preserve historical plans. |

Use the project-aware conversion preview. Never edit cached dependency
snapshots or SDK payloads in place. The shared tool owns `meo.sources.lock`,
the Meo driver owns `meo.lock`, and Meow owns `meow.lock` for SDK content.
Refresh only affected entries through their owners. Test a compatible local
Git dependency, a locked older dependency with an actionable migration
diagnostic, explicit upgrade, offline restore and rollback. Keep the existing
package-tool protocol and source identities.

## 3. Verify real workflows

Run tests sequentially on Windows x64 and Linux x64 through WSL. Test
experimental macOS arm64 separately. Select current prerequisites through
[Meow's inventory](../tests/test_inventory.json) and the
[shared tool inventory](../../tools/packages/tests/test_inventory.json).

- Run `meow-pin-inputs`, `meow-migration`, `meow-projects`, `meow-memory`
  and `meow-sessions`. Include `shared-packages`, `shared-package-meow`,
  `shared-package-debug`, `shared-package-memory` and
  `shared-package-journal-limit`. Require zero tracked leaks.
- Create, check, build, run or consume each template. Include the generated
  package example, C and C++ clients, Unicode paths, named parameters,
  local dependencies and stale-output preservation after a failed edit.
  Verify a custom catalogue command still delegates correctly.
- Exercise the existing offline GUI suite on its supported host, prepared
  package examples and affected mobile paths with their required SDKs.
  Record emulator, simulator and hardware evidence separately. Source-only
  checks cannot establish device support.
- Use the installed VSIX in a Meow workspace. Test completion and rename
  across a package boundary, breakpoints in original Meo source, stack
  frames, expired weak children, continue, cancellation and teardown.
  Preserve the selected compiler and adapter across sessions.

## 4. Promote or roll back the whole product

The [compiler fingerprint](../../scripts/compiler_fingerprint.py) includes
compiler, driver, runtime, stdlib and selected build scripts. Regenerate
candidate pins after any input change. Verify actual artifacts for each host.
Merge the three qualified host records for the same source revision into
the development pin. Check the exact host set as well as
`python meow/scripts/meow_pin.py --check-pin meow/bootstrap/compiler-pin.json`.
A single-host output would drop the other hosts. A source digest alone
does not qualify a binary.

Exercise the [release workflow](../../.github/workflows/release.yml) in
candidate verification without publication. Extract Windows, Linux and
macOS ZIPs independently. Verify Meo, stdlib, Meow, the shared tool,
Clang/LLD, LLDB and each bundled host pin. Start from an empty user cache
with no development overrides. Installed `meow doctor` must select the
adjacent compiler. Create, build, run and debug without a bootstrap step
or a private compiler copy. Test the single Linux-built VSIX against those
bundles on the applicable editor hosts.

On failure, preserve the previous qualified pin, installation and source
graph. Record exact host results and outstanding prerequisites in the
[Meow roadmap](../docs/roadmap.md) before closing the parent work order.
