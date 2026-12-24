# Phase 10.3 Unicode in std.text

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Install **revision 46** as one compiler and standard library pair. This
changes the installed layout and resolver-free snapshot. There is no new
language feature, public module, callable, conversion or C ABI. Existing
no-import string calls retain the [V1 rules](../../language/syntax.md).

## 10.3.1 Input and consumer audit

The [revision 45 table](phase-10-native-audit.md#1014-unicode-trace)
lists the roots in input order. The checked declarations in
[case.vo4](../../../stdlib/text/src/text/case.vo4) and
[normalization.vo4](../../../stdlib/text/src/text/normalization.vo4)
remain the sole public route to these twelve operations. Before migration
the default provider selected seven local headers then recursively visited
the private dependency. The [revision 46 manifest](../../../stdlib/text/vo4.toml)
keeps those seven inputs first, followed by the same nine headers in
the same order. Comparing the parsed source lists and every selection
entry against 940f92b passed after prefix substitution.

Direct path consumers were both generators, generator tests, the installed
package removal test, boundary audit, private dependency probe and embedded
fixture. The provider catalog and binding tests retain the removed name in
negative examples only. No production compiler, generator or library source
still refers to textcase. Keep the [10.1 inventory](phase-10-inventory.md)
as a historical snapshot.

## 10.3.2 Placement and lifetime

The [Unicode directory](../../../stdlib/text/native/unicode) contains output,
unicode_case_data, unicode_case, combining, locale, word_data, words,
normalization_data and normalization in that order. All nine header contents
match the original files after line-ending normalization. The private
implementation still borrows counted spans, writes into tracked sinks,
uses bounded fold cursors and releases normalization scratch on failure.
Keep exact equality separate from folding and explicit normalization.
See [string primitives](../../language/string-primitives.md#867-unicode-case-operations)
and the [ownership contract](../../language/native-packages.md#1024-ownership-and-failure-protocol).

## 10.3.3 Reproduction

Use a flattened Unicode 17.0.0 UCD including license.txt, emoji-data.txt,
WordBreakProperty.txt, WordBreakTest.txt and NormalizationTest.txt.
[Case generation](../../../scripts/generate_unicode_case.py) writes
unicode_case_data.h. [Extension generation](../../../scripts/generate_unicode_extensions.py)
writes combining.h, word_data.h and normalization_data.h. The repository
pins LF for those four generated headers. To regenerate intentionally run
both scripts with the UCD directory as their sole argument. For verification
use the disposable `--verify-generated` command below. It reproduced all
four files byte for byte on each host without writing to the checkout.

## 10.3.4 Selective reads

[check_unicode_inputs.py](../../../tests/harness/check_unicode_inputs.py)
traces successful native file reads in a disposable compiler and compares
each C output with an uninstrumented compiler at the same install path.
All twelve calls, three unrelated programs and one mixed program passed.
The first count includes all native headers. The second counts Unicode
headers. Sizes are emitted C bytes for the representative program and
include temporary path strings.

| Program | All / Unicode reads | Windows | WSL | macOS |
| --- | --- | --- | --- | --- |
| contains | 2 / 0 | 172031 | 171799 | 172215 |
| int64 interpolation | 3 / 0 | 173874 | 173758 | 173966 |
| console print | 3 / 0 | 215293 | 214249 | 216121 |
| toUpper | 4 / 3 | 300913 | 300681 | 301097 |
| equalFold | 4 / 3 | 297492 | 297260 | 297676 |
| toLowerLocale | 6 / 5 | 328597 | 328365 | 328781 |
| toTitleWords | 8 / 7 | 385819 | 385587 | 386003 |
| normalizeNFC | 5 / 4 | 395399 | 395167 | 395583 |
| toTitleWords then normalizeNFC | 10 / 9 | 585183 | 584835 | 585459 |

The mixed call reads shared output and combining only once. A separate
Windows comparison of the 10.1 Unicode workload at identical paths gave
byte-identical C across revisions 45 and 46.

## 10.3.5 Packaging and rollback

The [stager](../../../scripts/build.py) already walks nested native inputs
and replaces the complete staged directory. The regenerated
[embedded snapshot](../../../compiler/src/embedded_basic.h) uses the new
paths. No private manifest or empty module ships. The
[private dependency fixture](../../../tests/harness/check_phase95_private_dependency.py)
now creates supportdata in a disposable installation, redirects one checked
extern, removes its selection rule and verifies rejection, output preservation,
restoration and dead helper omission. The [embedded fixture](../../../tests/fixtures/embedded_native_tests.py)
independently checks ordering and deduplication. Both passed on all hosts.

Use the [10.1 build commands](phase-10-native-audit.md#1011-frozen-pairs)
with this checkout and fresh output roots. Local test roots were
`tiny/phase10/10.3-r46/{windows,linux}` and
`$HOME/vo4-baselines/10.3-r46/install` on macOS. To roll back, select
the untouched 10.1 compiler beside its revision 45 stdlib. Never overlay
either tree or mix revisions.

## 10.3.6 Verification

Windows x64, Linux WSL x64 and macOS ARM64 passed the following tests.
Use `tests/harness` unless the path says fixtures. Supply the matching
`--compiler` and `--cc` for each host unless specified.

- `run_unicode_conformance.py COMPILER CC UCD --verify-generated` passed
  all scalar lookups and mapped output plus 402,625 checks per host.
  `tests/fixtures/test_generate_unicode_case.py` passed four tests per host.
- `tests/fixtures/string_method_tests.py --owned-trim` passed 58 methods
  and 73 diagnostics. `check_text_boundary.py` passed snapshot freshness,
  lazy loading and 19 renamed helpers on installed and resolver-free paths.
- `run_runtime_cases.py --scratch DIR --test-case unicode_extensions unicode_temporary_cleanup string_method_contract unicode_case unicode_case_queries`
  passed 18, 30, 20 and 241 single and persistent fault positions
  respectively. The query fixture made zero allocation attempts.
- `check_provider_catalog.py`, `check_phase95_private_dependency.py`
  (compiler only), `tests/fixtures/package_independence_tests.py` and
  `tests/fixtures/embedded_native_tests.py` (C driver only) checked
  replacement, restoration and selection. `run_phase9_compiler_probe.py --run-generated`
  (C driver only) verified resolver-free execution and compiler cleanup
  at 20 failure positions.
- `phase10_baseline.py --save DIR` passed all six accepted and rejected
  cases and preserved output. The generated Unicode case passed Clang
  `-std=c99 -DVO4_RUNTIME_VALIDATE -fsanitize=address,undefined -fno-omit-frame-pointer`
  with `-lm` on WSL and macOS. WSL enabled leak detection. A separate
  macOS `leaks --atExit` run reported zero leaked bytes with restricted
  process inspection. Windows used allocation accounting and the
  Windows-only `tests/fixtures/standard_package_tests.py` handle suite.
  That suite includes windows.h and cannot run on the POSIX hosts.
  Sanitizer results cover the baseline program, not every UCD record.

### L8.6 comparison

[profile_packages.py](../../../tests/harness/profile_packages.py) ran
`--compare --text --matched --reference OLD --compiler NEW --cc CC`.
Each compiler used its own library at the same temporary path. Directory
swaps were outside the timer. All five programs required identical C and
correct runtime output. Two alternating warmups preceded ten measured
pairs. The following medians are milliseconds. Compile/link uses three
Clang C99 -O2 builds of the shared C. Delta is the median paired change.

| Host | Case | 45 emit | 46 emit | Delta | Faster / 10 | C bytes | Exe bytes | Compile/link |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Windows | empty | 43.552 | 46.816 | -0.195 | 5 | 167153 | 28672 | 1075.36 |
| Windows | literal | 69.159 | 68.736 | -3.175 | 7 | 215433 | 48640 | 1440.04 |
| Windows | repeat | 55.315 | 57.019 | 0.063 | 5 | 176112 | 32256 | 1133.21 |
| Windows | count | 42.315 | 41.950 | -1.283 | 8 | 172741 | 31232 | 924.94 |
| Windows | text | 55.230 | 55.608 | -1.358 | 7 | 224340 | 50688 | 1153.79 |
| WSL | empty | 2.123 | 1.922 | -0.192 | 7 | 167037 | 22240 | 340.69 |
| WSL | literal | 7.492 | 7.348 | -0.393 | 7 | 214389 | 35992 | 617.62 |
| WSL | repeat | 2.576 | 2.531 | -0.181 | 7 | 175880 | 22192 | 460.00 |
| WSL | count | 2.649 | 2.600 | -0.055 | 7 | 172509 | 22136 | 409.49 |
| WSL | text | 7.153 | 7.399 | 0.264 | 4 | 223064 | 44496 | 679.96 |
| macOS | empty | 2.720 | 2.776 | 0.012 | 5 | 167245 | 35432 | 80.84 |
| macOS | literal | 6.150 | 6.033 | -0.136 | 9 | 216261 | 53696 | 138.71 |
| macOS | repeat | 3.558 | 3.512 | -0.025 | 5 | 176296 | 35624 | 102.36 |
| macOS | count | 3.649 | 3.501 | -0.165 | 7 | 172925 | 35432 | 87.66 |
| macOS | text | 6.150 | 6.076 | -0.086 | 6 | 225352 | 54360 | 148.18 |

The combined text program prints a repeat/count result. WSL's initial
+0.264 ms paired change reversed on a 30-pair repeat (7.083 to 6.834 ms,
median paired change -0.119 ms, 18 faster pairs). The individual count
and literal cases varied in the opposite direction on that repeat.
Some Windows measurements overlapped package testing. Treat small timing
differences as inconclusive. No consistent combined slowdown emerged.
