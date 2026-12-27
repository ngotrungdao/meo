# Phase 15.4 — Ownership and lifetime review

> **Historical record.** See the [current author guide](../../guides/native-review.md)
> and [installation guide](../../guides/installation.md) for everyday use.

## Results

All three hosts passed the quick tier, extracted distribution checks,
created-project and pinned LVGL reviews, configured discovery, constant
assertions, delivery, lifetime, native planning and analysis checks.
See the [tool and fixture hashes](author-review.json). All 47 selected
GUI signatures still matched the 15.1 baseline on each host.

| Host | Invalid decisions rejected | Native planning failures injected | Analysis failures injected | Analysis peak / final tracked bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 33 | 75 | 4 | 45,740 / 0 |
| WSL Linux x64 | 33 | 96 | 4 | 45,740 / 0 |
| Experimental macOS arm64 | 33 | 96 | 4 | 45,740 / 0 |

Every planning probe finished with zero live tracked allocations and no
staged files. Linux passed AddressSanitizer, UndefinedBehaviorSanitizer
and leak detection on the independent C control and the two native probes.
Windows and macOS used tracked counters. The initial Linux control build
caught a deliberately modified test header left over from upgrade rejection.
The final harness restores that header and checks byte-for-byte regeneration
before compiling the C caller. Focused Mac UI, stress, live TCP and 10.10
tests were outside this run.

## Reproduce

Use an extracted installation and [stage the pinned headers](baseline.md#reproduction).
Run the commands sequentially on each host. Substitute an empty directory
for `<out>`. The first command requires the pinned headers when `--inputs`
is present. The standalone package runs without them.

```text
python -B tests/harness/native_author_tests.py --compiler <meo> --inputs dist/phase15.1/inputs
python -B tests/harness/native_configured_tests.py --compiler <meo>
python -B tests/harness/native_discovery_tests.py --compiler <meo> --inputs dist/phase15.1/inputs --report <out>/headers.json
python -B tests/harness/native_constants_tests.py --compiler <meo>
python -B tests/harness/native_delivery_tests.py --compiler <meo>
python -B tests/harness/native_lifetime_tests.py --compiler <meo>
python -B tests/harness/native_contract_probe.py --cc <cc>
python -B tests/harness/native_analysis_probe.py --save <out>/analysis
```

On Windows use the installed Clang and add `--llvm-root <install>` to
the analysis command. On Linux and macOS use `/usr/bin/clang`. On Linux
also add `--sanitize` to the last two commands. The first harness includes
a standalone sanitized C caller on Linux.

## What the checks mean

- The [author harness](../../../tests/harness/native_author_tests.py)
  creates a CLI project and a sibling package. It expands shared rules and
  exceptions before generating a scalar declaration. Only `simple_add`
  enters the generated file. The hand-bound `exercise_label` control
  must succeed before the application prints `9`.
- The [independent unit](../../../tests/fixtures/native_review_lifetime.c)
  copies the temporary into one allocation, injects a failed replacement
  and checks the previous text. Switching to retained storage frees that
  allocation once. The caller owns the replacement array through label
  cleanup. Closing twice leaves no stored addresses and exactly one free.
  Early exits use the same cleanup. No queued operation or worker starts.
- The LVGL 9.6.1 header declares `lv_label_set_text` and
  `lv_label_set_text_static` with the same C signature. The fixture
  reviews non-null inputs only. It permits a temporary for the copying
  setter and requires stable caller-owned bytes through parent cleanup
  for the retaining setter. The negative control keeps the retention
  promise but substitutes temporary storage and must fail.
- The validator checks 33 invalid decisions, plus duplicate JSON keys,
  missing decisions, changed previews, obsolete reviews, stale versions,
  headers, target, tools and configuration. Changing only a release rule
  also identifies the factory, output slot and consuming function.
  A rejected review or generation preserves the old files and application.
- The tool replays inspection with synchronous Clang processes. No vendor
  code runs during review. Reports contain names and data only. File and
  publication lifetimes use scoped cleanup. Each CLI invocation releases
  its Python state on exit. The allocation ledgers measure native Meo
  probes and the C fixture counts its own allocation independently.

The tests cannot prove that a provider version stamp is truthful, that
arbitrary C code follows the author's promises or that a callback drains.
They do not execute LVGL, launch a GUI or generate pointer adapters.
Those distinctions matter before using a reviewed contract in a package.
