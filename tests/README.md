# Find and run Meo tests

Use the [Phase 48 verification matrix](../plans/phase-48.md#migration-and-verification) for fallback, projection, embedded construction, failure cleanup and editor parity.

Use [the runner](run.py) from the checkout root. The [inventory](test_inventory.json)
owns commands, topics, tiers, host requirements and expected results. See
[verification](../docs/internals/verification.md) for installed compiler
and toolchain requirements. Use Python 3.9+.

```text
python -B tests/run.py --list
python -B tests/run.py quick --list
python -B tests/run.py language ownership --list
python -B tests/run.py language nullable
python -B tests/run.py memory
python -B tests/run.py concurrency
python -B tests/run.py interop
python -B tests/run.py --id phase36 --compiler dist/meo.exe
python -B tests/check_inventory.py --report dist/test-routes.json
```

Execution defaults to quick. Bare list mode includes all tiers. Combine
topics to narrow a selection or use repeated `--id` options for specific
commands in inventory order. List mode runs no compiler. Use `--cc` and
`--compiler` to select the installed host tools.
Use `--evidence` with a fresh directory for each host and run. The default
is `meo-test-evidence` under the temporary directory. Inspect `results.json`
for child arguments, timings, skips and commands left unrun. A failed
command stops execution and writes `first-failure.log`. Keep that log.
Run Windows and WSL sequentially with the package guard and locks intact.
Stop on an alarm. Do not launch simultaneous compilations.

## Where to add a regression

Choose the feature whose behavior would break. For a weak argument passed
through a map, test [argument eligibility](../docs/language/type-capabilities.md)
in ownership. For an expired key during replacement, test
[collection storage](../docs/language/collections.md) in collections.
Tag both topics if a second search should find the case.

| Subject | Current source | Command ID or driver |
| --- | --- | --- |
| Arguments and native pointer checks | [Ownership](language/ownership/arguments.py) | `phase36` |
| Ownership through expressions and native construction | [Expression ownership](language/ownership/expressions.py) | `ownership-expressions` |
| Shared runtime/native rules, templates and callable imports | [Factoring contracts](language/ownership/factoring.py) | `factoring-rules`, `debug-factoring` |
| Closure owners, handles and capture inspection | [Live closure debugger](tooling/debugger/debug_closure_tests.py) | `debug-closures`, `debug-ownership-launches` |
| [Generics, static calls, weak collections](../docs/language/generics.md) | [Collection arguments](language/generics/collection_arguments.py) | `phase34` |
| [Nullable flow and constants](../docs/language/nullable.md) | [Promotion](language/nullable/promotion.py) | `phase33` |
| Constructors, dispatch, patterns | [Semantic rules](language/semantic_rules.py) | `phase32` |
| [Channels and isolates](../docs/concurrency/channels.md) | [Channel projects](concurrency/channels/check_channels.py) | `phase31` |
| [Native iteration and callback lifetime](../docs/interop/c-import.md) | [Practical bindings](interop/practical.py) | `native-practical` |
| Handbook controls | [Documentation](documentation/handbook.py) | `documentation-checks` |
| Deferred readiness release with a fake provider | [Withdrawal](concurrency/tasks/check_withdrawal.py) | readiness-withdrawal |
| [Counted text and name resolution](../docs/language/strings.md) | [Search](language/text/check_contains_runtime.py) | text-contains |
| [Class and record separation](../docs/language/records.md) | [Class projects](language/records/struct_data_tests.py) | class-only |
| Runtime and memory | [Runtime cases](runtime/cases/runtime_cases.json), [allocation audits](support/allocations.py) | async-smoke, context-leaks |
| Compiler diagnostics | [Rejections](language/diagnostics/rejection_cases.json) | [Rejection driver](language/diagnostics/run_rejection_tests.py) |
| Shared Git package acquisition, locks and tool ownership | [Shared package tests](../tools/packages/tests/packages_tests.py) | shared-packages, shared-package-debug, shared-package-meow, shared-package-memory |
| [Tooling and packages](../docs/tooling/cli.md) | [Driver](tooling/cli/driver_commands_tests.py), [standard library](stdlib/packages/installed_packages_tests.py) | driver-commands, phase20-foundations |

Use the inventory topics for remaining integration, platform, tooling,
compiler, language and package suites. Use the nearest feature directory.
Keep intentional compiler failures in `invalid/`, executable inputs in
`runtime/` and native implementations and headers in `providers/`.
Use [the rejection manifest](language/diagnostics/rejection_cases.json)
for the first diagnostic and explicit source, and [the runtime manifest](runtime/cases/runtime_cases.json)
for ordered sources, flags and output. Run a single rejection with
`python -B tests/language/diagnostics/run_rejection_tests.py --test-case NAME --scratch dist/reject --compiler dist/meo.exe`.
Use `--list` alone to find IDs.

| Bug | Start here | Select with `tests/run.py --id` |
| --- | --- | --- |
| Nullable assignment across branches | [Promotion cases](language/nullable/promotion.json) | phase33-quick |
| Expired key at insertion | [Collections](language/generics/collection_arguments.json) | phase34 |
| Cancellation while receiving | [Channels](concurrency/channels/check_channels.py) | phase31 |
| Invalid C output | [Publication](support/rollback.py) and [diagnostics](language/diagnostics/run_rejection_tests.py) | phase32 |
| Stale executable after failed build | [CLI](tooling/cli/driver_commands_tests.py) | driver-commands |
| Broken editor diagnostic | [LSP](tooling/lsp/lsp_protocol_tests.py) | lsp-server-core |

For a nullable assignment bug, reproduce it inside a generated project.
Add the assignment and a paired invalidation to promotion cases. Check the
first error and location, then run both the quick and full promotion suites.
For retirement, compare assertions and callers first. The old promotion
redirect forwarded every argument to the current suite. Its callers now
select the same suite directly, so the redirect needed no replacement test.
Keep an intentional rejection even if its syntax has been retired.

### Shared inputs and focused runs

- Run `python -B tests/runtime/cases/run_runtime_cases.py --list` to list runtime IDs.
  Pass `--test-case NAME --smoke` with the compiler, Clang and an isolated scratch directory
  for an offline case. On Windows supply `--clang dist/llvm/bin/clang.exe --sysroot dist/mingw`.
  On Linux supply `--clang /usr/bin/clang`. Check for restricted cases first.
- Register ordered cleanup groups in [cleanup_groups.json](compiler/probes/cleanup_groups.json).
  Put the accepted source first and one or more failures after it. Both host drivers
  share this ordering.
- Keep module trees intact. For a file staged under another name or imported indirectly,
  record the consuming script or module and its exact inputs in
  [staged_inputs.json](staged_inputs.json). A handbook link alone cannot register a test.
- Prefer a path local to the feature. [Cross-suite inputs](support/inputs.json)
  are for dynamically computed names that the two case manifests cannot resolve.
  Duplicate basenames in different features are fine when callers specify the path.
- Run `python -B tests/runner_tests.py` to check selection and the placement examples.
  Use `python -B tests/check_inventory.py` to check registration and native paths.

### Other feature owners

| Change | Home | First command ID |
| --- | --- | --- |
| [Final values](../docs/language/variables.md) | [Variables](language/variables/final_tests.py) | final-values |
| [Editor requests](../docs/tooling/vscode.md) | [LSP](tooling/lsp/lsp_protocol_tests.py) | lsp-server-core |
| [Debugger](../docs/tooling/debugging.md) | [Source map](tooling/debugger/debug_map_tests.py) | debug-map-contract |
| [Native projects](../docs/interop/native-packages.md) | [Installed compiler](interop/projects/native_project_tests.py) | native-projects |
| [Resource transfers](../docs/interop/c-import.md) | [Flow](interop/resources/native_resource_flow_tests.py) | native-resource-flow |
| Compiler contexts and diagnostics | [Reuse](compiler/analysis/frontend_context.py) | context-leaks |
| [Distribution](../docs/getting-started/installation.md) | [Release checks](distribution/release/check_release_candidate.py) | distribution-manifest |

Use `python -B tests/run.py --id context-leaks --id resolved-program --id effect-diagnostics`
to build the local compiler probe and run both consumers in one fresh evidence directory.
Use `--list` before selecting a host-specific test. Place SDK and device cases
in `platform/<target>/`, cross-package applications in `integration/<workflow>/`,
and tooling controls in `infrastructure/`. Keep new modules importable.
Use package imports from `tests.support` and run an individual module from
the checkout root with `python -B -m tests.language.nullable.promotion --help`.

## Explicit selections

Manual commands need an ID. Read all prerequisites before running one.
The Phase 18 comparison requires `--id native-practical-baseline`,
`--allow historical` and an explicit matching historical compiler.
The ordinary current test uses a weak argument. Platform reference files
in `baselines/native/` remain active. Follow the [reader protocol](documentation/navigation/README.md)
before using the manual navigation report with `--allow review`.

Stress and live TCP require explicit user authorization, an exact command
ID and the corresponding `--allow stress` or `--allow live-tcp` switch.
The 10.10 rerun also requires a separate request. Never infer permission
from the selection of a tier.

### Package and C boundary regressions

Use the installed compiler and matching Clang. From the checkout root,
pass `--compiler dist/meo.exe --cc dist/llvm/bin/clang.exe` on Windows.
On Linux substitute the installed Meo path and `/usr/bin/clang`.

| Change | Focused test | Check |
| --- | --- | --- |
| Binding author inputs | [Generator](interop/author/bind_generator.py), select `--id bindgen` through the runner | Unicode and sample parity, templates, rejection and retry |
| Filesystem or console provider replacement | [Package independence](stdlib/packages/package_independence_tests.py) with `--replacement-only` | Changed behavior, lock preservation and restored provider |
| Streaming text or buffer lifetime | [UTF-8 streaming](language/text/utf8_streaming_tests.py) | Counted slices, malformed input, weak expiry and failure retries |
| C integer boundaries | [Calls](interop/providers/native_integer_tests.py) and [struct fields](interop/providers/native_struct_c_integer_tests.py) | Declaration diagnostics, signed values and host-width limits |
| C ABI compatibility | [Upgrade](interop/abi/abi_upgrade_tests.py), add `--sysroot dist/mingw` on Windows | Frozen clients against original, upgraded and wrong libraries |
| Export cleanup | [Shared libraries](interop/export/run_c_export_sanitizers.py) with `--cc` only | C and C++ clients plus allocation accounting. Sanitizers require a separate supported run. |

For generated test inputs, make each substitution match exactly once.
Prove the change affects the expected result and restore the original
provider. For rejection tests, check the intended first diagnostic so a
syntax error cannot pass as an ownership or ABI rejection.

### Linux text cleanup under ASan

Run from the repository root with Linux Clang, ASan and `nm` installed.
Keep the instrumented compiler separate from the installed toolchain.
Both steps check for the ASan initialization symbol.

```sh
work=$(mktemp -d)
python3 -B tests/memory/allocations/build_asan_compiler.py --output "$work/meo"
python3 -B tests/memory/allocations/run_sanitizers.py --compiler "$work/meo" --cc /usr/bin/clang
```

## Add or change a case

1. Find the owning rule and suite. Add a real CLI project regression with
   `meo create cli`, build and run or the applicable command. Verify the
   first diagnostic, exit status, working directory, output and rollback.
   Keep raw compiler and editor cases where those interfaces matter.
2. Use [project invocation](support/project.py), [publication checks](support/rollback.py)
   and [native helpers](support/native.py). Keep expectations in the suite.
   Exercise success, failure and retry with zero tracked live allocations.
3. Keep dedicated data beside the suite. Give new commands stable IDs,
   topics, target hosts, costs, prerequisites and a suitable tier. Update
   the relevant fixture manifest or explicit consumer.
4. Run the inventory check, [negative controls](runner_tests.py), affected
   commands and quick tier. Validate both required hosts. Review missing
   prerequisites separately. Preserve earlier IDs and historical evidence.
5. The inventory report joins command metadata to candidate consumers.
   Follow the consumer path until reaching a command or an external caller.
   Name matches indicate possible use. They do not prove execution.
   [Review entries](asset_review.json) preserve dynamic paths and unresolved
   ownership with reasons. Investigate before adding an exception and
   remove it when a reference becomes visible. Never auto-delete a case.

## Meow product tests

Meow-only suites, native host fixtures and their command metadata live in
[meow/tests](../meow/tests/README.md). The root inventory includes that product
inventory once. Compiler/runtime and cross-product application tests remain here.
