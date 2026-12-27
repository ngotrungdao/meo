# Phase 15.11 — Published C binding samples

> **Historical record.** See the [package guide](../../guides/native-review.md#build-a-published-sample)
> for current instructions and the [installation guide](../../guides/installation.md)
> for the matching Meo tools.

## What shipped

The [publication harness](../../../tests/harness/native_publication_tests.py)
produced three separate ZIPs per host. The [measurements](publication.json)
identify each by target, compiler, review and SHA-256. The local artifacts
are under `dist/phase15.11/<host>/`. They are separate from the compiler,
standard library and editor extension. No release was uploaded or tagged.

| Archive | Package contents | Consumer check |
| --- | --- | --- |
| `database.zip` | SQLite 3.55.0 declarations, prepare adapter and provider. Windows builds the amalgamation. POSIX uses a target archive. | Query result 42, bad prepare, explicit close, repeated close and zero SQLite bytes at shutdown. |
| `canvas.zip` | Nuklear v4.13.4 header, selected operations, software renderer and owner. | Click to 1, UTF-8 editor and bounds, collapse, recovery and 280 × 150 frame. |
| `widgets.zip` | LVGL v9.6.1 host archive with native backend, license, generated event bridge and Meo API. | Counter 1, stale click after recursive replacement, second tree, 320 × 240 frame and final acknowledgement. |

All three include the hand-maintained API, generated files, a decision
file, binding map, provider version, file receipt, CLI project and test.
Each ZIP includes build instructions. A package author can inspect the
generated declarations independently of the application. The author
still owns the safety review and any library-specific hooks.

## Regeneration and publication

For each host and package we extracted the same pinned input into two
clean author directories at different depths. The second path included
a space. Inspection, approved contract, all image files and the entire
consumer ZIP had to match byte for byte. Temporary release directory
names are publication identities and are outside the ZIP. ZIP members
have sorted paths, fixed timestamps and fixed modes. Archive tools run
with `ZERO_AR_DATE=1`. The [LVGL build](../../../tests/fixtures/lvgl159/vendor.py)
clears the timestamp of newly compiled AMD64 COFF objects before
archiving. It never rewrites vendor archives or the installed compiler.
This comparison is for the same target and configuration. Executables
and debug information are built by the recipient.

A standalone scalar project changes a header, an active manifest
definition, a provider C unit, a provider version file and the generator
revision one at a time. Each stale review fails and preserves the prior
publication and consumer. A controlled `KeyboardInterrupt` at the final
`current.json` replacement tests the interval after the new directory
has been renamed. It leaves no extra image or staging directory. A
clean retry reproduces the original bytes and the consumer prints 42.
This covers catchable interruption. Abrupt process death and power loss
were outside the test.

## Installed consumer

Each consumer came from `meo create cli`. A local dependency and test
were added and `meo update` wrote a relative lock. The harness extracted
the ZIP in a different folder. It checked file hashes against the
author's receipt and removed tool overrides. Child processes had only
System32 on Windows or an empty search directory on POSIX. The local
graph needs no fetch, generator, build hook or external compiler.
Python orchestrated verification outside the consumer path.

`meo check` and LSP open and close left the tree unchanged. The first
`meo build --locked --offline` measured release compilation. `meo run`,
`meo build --debug` followed by executable launch and `meo test` exercised
the extracted application. Version substitution and changed native
contents were rejected by the receipt check. A real build with the
broken unit or archive also failed and preserved the prior artifacts.
After restoring the inputs the previous executable ran successfully.
The receipt check is an author verification step. Meo's local graph
lock alone does not verify native code or prove a version string.

The [independent link cases](../../../tests/harness/native_project_tests.py)
cover shared and static inputs, validation, failed updates and library
publication. [Frozen C and C++ clients](../../../tests/harness/native_frozen_clients.py)
were compiled against the original ABI v2 header before building today's
export library. Both clients linked and ran. The GUI samples use
executable consumers. This gives no permission to export a retained
callback through a library.

## Builds and distribution sizes

Each row uses one clean release build after analysis. Times are elapsed
milliseconds. They exclude author work such as compiling the POSIX
SQLite archive. The application C count comes from `MEO_TRACE_NATIVE_BYTES`.
The binding column sums the generated Meo declarations, C units, headers
and any recipe output listed in `generated_bytes`. LVGL compiles the
generated calls and registry into the provider archive. These columns
describe different stages and should not be added to estimate disk use.

| Host and sample | Build ms | Application C bytes | Binding bytes | Executable bytes | ZIP bytes | Peak bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 database | 3,709.97 | 259,441 | 3,127 | 1,471,488 | 2,736,176 | 62,128 |
| Windows x64 canvas | 2,506.68 | 431,361 | 11,055 | 543,232 | 236,636 | 789 |
| Windows x64 widgets | 3,342.06 | 488,567 | 20,882 | 1,497,600 | 585,055 | 664 |
| WSL Linux x64 database | 920.11 | 258,460 | 3,127 | 1,358,840 | 731,908 | 62,104 |
| WSL Linux x64 canvas | 1,360.20 | 427,455 | 11,055 | 493,960 | 237,247 | 789 |
| WSL Linux x64 widgets | 1,071.33 | 483,783 | 20,882 | 1,456,976 | 549,788 | 664 |
| macOS arm64 database | 345.25 | 259,072 | 3,127 | 1,368,232 | 747,168 | 65,408 |
| macOS arm64 canvas | 349.67 | 431,235 | 11,055 | 498,200 | 237,244 | 789 |
| macOS arm64 widgets | 450.67 | 489,175 | 20,882 | 1,470,856 | 525,898 | 664 |

SQL comparisons use the scalar case. The earlier project loaded system
SQLite. Windows now compiles the provider with the consumer. Linux and
macOS now link it statically. Link control uses the same independent
adapter scenario as before. Timings reflect one observation per host,
with different preparation and linking costs. They do not isolate the
cost of the generator or establish a regression threshold.

| Host | Link build ms, 15.1 → 15.11 | Link C bytes | SQLite build ms | SQLite C bytes | SQLite peak bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 3,194.41 → 2,405.29 | 234,017 → 234,145 | 2,250.49 → 3,709.97 | 233,454 → 259,441 | 70,160 → 62,128 |
| WSL Linux x64 | 499.58 → 570.51 | 233,209 → 233,273 | 929.59 → 920.11 | 232,646 → 258,460 | 64,056 → 62,104 |
| macOS arm64 | 161.57 → 172.62 | 233,753 → 233,817 | 88.73 → 345.25 | 233,190 → 259,072 | 155,864 → 65,408 |

The last column above compares SQLite peak bytes with memory accounting
enabled in the dedicated processes. Every measured shutdown returned to
zero. For the GUIs the peak in the first table covers Meo allocations in
the normal consumer probe. It excludes the C libraries, window system and
process overhead. No equivalent GUI runtime was measured in 15.1.

| Host | Installed bytes | TAR bytes | Samples bytes |
| --- | ---: | ---: | ---: |
| Windows x64 | 758,060,988 | 767,956,480 | 3,557,867 |
| WSL Linux x64 | 326,716,416 | 328,069,120 | 1,518,943 |
| macOS arm64 | 1,631,514,771 | 1,164,332,544 | 1,510,310 |

Installed bytes sum logical file lengths, including resolved file links.
A linked SDK file can be counted under several names. TAR bytes count
the archive itself, including link entries and packaging overhead.
The samples column sums the three standalone compressed ZIPs, delivered
separately. There was no comparable
installed-size measurement in 15.1. The [raw record](publication.json)
keeps each executable size, provider package size, ZIP digest, toolchain
archive digest, review ID and probe result.

## Reuse and failure accounting

| Host | Compiler peak | Service peak | Native analysis peak | Project peak | Project allocations / frees | Planning failures |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 180,224 | 16,384 | 45,740 | 33,456 | 134 / 134 | 75 (72) |
| WSL Linux x64 | 180,224 | 16,384 | 45,740 | 33,456 | 134 / 134 | 96 (93) |
| macOS arm64 | 180,224 | 16,384 | 45,740 | 33,456 | 134 / 134 | 96 (93) |

The four peak columns are bytes from separate allocation ledgers.
Each finished at zero. The last column gives independently injected
planning failures, with the corresponding 15.1 count in parentheses.

## How much work moved out of each package?

The [15.1 baseline](baseline.md#cost-and-cleanup) covered declarations
for the GUI packages and had no GUI runtime or build measurements.
For SQLite, it counted a single 191-line handwritten system-library
adapter plus one prototype covering the scalar **and** copy workloads.
The published scalar sample includes the actual SQLite implementation.
The two results cannot be subtracted to estimate a compiler speedup
or 192 saved lines for this query alone.

The counts below use physical lines including whitespace, test hooks
and comments. Count a source template once at its definition. Report
expanded output separately. For mixed Python and C, the recipe count
includes the entire author script so a C fragment cannot disappear
from the accounting merely because it was put inside a string.

| Workflow | Handwritten package C and headers | One-off author work including C snippets | Upstream source, separate from glue | Reviewed entry decisions |
| --- | --- | --- | --- | --- |
| SQLite | 0 | No package-specific C template | 276,609 amalgamation lines and 14,527 header lines | 9 direct, 1 adapter |
| Nuklear | 106 provider + 125 renderer | [111 recipe lines](../../../tests/fixtures/nuklear158/generate.py), including eight literal header lines in four lines of Python | 31,467 header lines | 21 direct |
| LVGL | 340 provider + 15 header | [83 recipe lines](../../../tests/fixtures/lvgl159/recipe.py) plus [98 build lines](../../../tests/fixtures/lvgl159/vendor.py) | 186 compiled C units, 107,771 lines before includes | 7 direct, 3 adapter entries for one event binding |

The decisions describe the reviewed wrapper surface. They do not
measure total library coverage. No selected entry was excluded by
these three reviews. The scalar review covers six SQLite calls plus four measurement
calls. Nuklear covers 18 calls plus a filter and collapse control.
LVGL covers 15 calls plus 11 backend signatures. These exclude the
separate 15.1 comparison cases.

- **SQLite met the target** for the scalar query. Unresolved pointer
  graphs and arbitrary variadics still require a manual adapter or
  exclusion. The independent generation control leaves one custom context
  adapter to its package. It rejects an arbitrary variadic call, an
  unresolved pointer graph and a missing implementation.
- **Nuklear still needs a package recipe.** Count its C slot expressions
  (lines 43–51), literal interface (76–79), type check and operation
  templates (81, 85–108) as package work. The recipe emits 96 lines
  of checks and operations plus 23 interface lines. There is no
  separate handwritten widget implementation. The 125-line renderer
  covers font and layout (56), software drawing (57) and RGB output
  (12). The other 106 lines cover setup, lifetime and text validation.
- **LVGL still needs a package recipe and manual tree coordination.**
  Its call specifications (lines 11–26) and checks, forwarding functions
  and widget constructor templates (35–46) embed toolkit-specific C.
  The provider includes 40 lines of tree acquisition and updates, 55
  lines of identity, click and deletion hooks, 28 lines of input and
  flush handling, 31 lines of pumping and frame export, and 186 lines
  of configuration, storage, startup and teardown. Constructors, the
  copying setter and input snapshots still rely on this native code.

The three Meo consumers contain zero handwritten C. With one-off
templates counted, neither GUI sample meets a strict zero-handwritten-C
target for the whole ordinary workflow. Keep native font, rendering,
flush, deletion and thread-affinity policies in the packages. A useful
follow-up is to generalize fixed argument projection and checked
constructor sequences in the author tools. Require another independent
provider before adopting a shared rule. No toolkit-specific language
or standard library feature is implied.

The integer link control still has three bridge and three provider
lines. It copies no payload buffer and acquires no heap resource.
The 15.1 scalar query also copied no buffer. Its separate copy scenario
had two transient binds (six bytes) and four adapter copies (twelve
bytes). The scalar ZIP does not cover that separate workflow.

Shared sources include 171 lines of event C template and 153 of native
support template. The binding, event and resource generators span
261, 126 and 156 Python lines including inline templates. Publication
uses another 171 lines. Desktop presenters use 98 Python lines for Tk
and X11, and 62 Objective-C lines for AppKit. These presenters are
verification tools, separate from package and compiler delivery.

### Copies and ownership

- The scalar query copies one integer result and transfers no result
  buffer. Temporary text arguments expire at native return. Its statement
  is finalized and its database closed exactly once each. The malformed prepare
  publishes no statement. No second release follows repeated close.
- The canvas application takes five editor snapshots of 0, 3, 3, 14
  and 15 bytes. It stages 35 bytes through native buffers before UTF-8
  conversion. The saved string remains valid after editing. The panel
  owns its context and three conversion blocks. It closes once.
- Widgets uses four successful one-byte label copies, three copied click
  records with three integers each and two deliveries. One stale ticket
  is discarded. Teardown retires native children before pointer reuse.
  The separate four-generation native probe observes four clicks,
  33 flush completions, eight acknowledgements and zero live resources.
  Each full RGB565 conversion reads 153,600 bytes and writes 230,400.
- A presented RGB image contains 126,000 or 230,400 bytes respectively.
  These counts describe visible payload boundaries. They exclude string
  terminators, PPM formatting, transport buffering and unobservable
  internal vendor copies. They do not estimate total memory bandwidth.

## Safety evidence and limits

The [context suite](../../../tests/harness/phase11_context.py) reuses the
compiler across valid and invalid input, nested compilation and forced
allocation failure. It checks repeat output identity and temporary file
cleanup. The [project probe](../../../tests/fixtures/analysis_project_probe.c)
opens a real project, analyzes it twelve times, checks an alias snapshot,
rejects a broken in-memory override, resets it, succeeds and closes the
project and service. Its ledger counts the compiler arena, project,
owned source arrays, service and snapshot envelopes. Host path and graph
allocations from separate translation units are outside that ledger.

The planning probe rejects allocation failures one site at a time and
checks that no staging files survive. The native analysis probe checks
four allocation failures. The remaining probes include these controls.

| Control | Coverage and required end state |
| --- | --- |
| [Resource helpers](../../../tests/harness/native_resources_tests.py) | 47 allocation sites in each mode. Release in order 3, 2, 1. Four native copies allocated and freed. |
| [Event bridge](../../../tests/harness/native_events_tests.py) | Three attempts, two provider starts, one stop and final acknowledgement, two releases. Zero workers or pending operations. |
| [SQLite visitor and pull loop](../../../tests/harness/native_reply_tests.py) | Five databases and four statements balanced, ten step calls. 74 allocation sites in each mode. Separate from the scalar footprint. |
| [Nuklear](../../../tests/harness/native_nuklear_tests.py) | Five native acquisition failures, nine partial stops, 28 runtime sites per mode. Normal run drew 22 frames, discarded one and closed once. The interruption probe discarded two and closed once. |
| [LVGL](../../../tests/harness/native_lvgl_tests.py) | Ten partial stops, failed channel and native acquisition, click-descriptor rejection, shutdown inside a flush and 14 runtime sites per mode. Zero live native resources and managed bytes. |
| [Local libcurl](../../../tests/harness/native_curl_tests.py) | Deterministic chunks and a real file-only transfer, short writes, cancellation, rejection and artifact recovery. No network transfer. |

Each two-mode sweep fails one allocation, then fails continuously from
the same site in a fresh process. Counts refer to the specified probes,
not every possible application. Preallocated cleanup and stop paths
must remain usable on failure. Provider ownership, actual capacity,
correct deletion hooks, thread affinity and exactly one acknowledgement
after final native access remain obligations of the C package. An
early acknowledgement could invalidate storage. A missing one could
prevent shutdown. Counters cannot prove safety for arbitrary C.

The quick tier, distribution checks, analysis and architecture checks ran
on all three hosts. Documentation checks ran in the Windows checkout.
The bundled-toolchain script reported that it requires Linux or macOS
when invoked on Windows. The extracted Windows consumers passed with
only System32 on `PATH`.
Linux probes used ASan, UBSan and leak detection. The Mac used ASan
and UBSan without LeakSanitizer. Apple ASan initially aborted at startup
on the planning probe because it requested leak detection. The
[corrected test](../../../tests/harness/native_contract_probe.py) disables
that option only on Darwin. All 96 failure cases then ran with their
allocation and file checks. Only the probes are instrumented.
The shipped samples use the standard release toolchain. No stress suite, live TCP or 10.10
rerun was included.

| Host | Headless samples and simulated controls | Scripted frame | Unsupported or deferred |
| --- | --- | --- | --- |
| Windows x64 | Passed | Tk, both GUIs | POSIX toolchain and sanitizer scripts do not apply. |
| WSL Linux x64 | Passed | X11, both GUIs | No applicable checks skipped. |
| macOS arm64 | Passed | AppKit, both GUIs | LeakSanitizer disabled. Focused user input deferred. |

The event and resource controls use independent simulated providers.
The SQLite, Nuklear and LVGL consumers use the real pinned implementations.
Both GUI consumers ran headlessly in release and debug. A separate
presenter displayed one frame from each release executable with scripted
input and an acknowledgement before teardown. The resulting RGB bytes
matched across the three hosts for each application. Physical keyboard
and mouse input were outside this check.
[Focused Mac interaction](../../roadmap.md#152h--verify-an-interactive-desktop-window)
remains deferred under 15.2H.4. macOS arm64 remains experimental.
