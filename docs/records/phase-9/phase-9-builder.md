# 9.6D String construction experiments

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Build comparison

Run [profile_string_builder.py](../../../tests/harness/profile_string_builder.py)
with mode `sizes`, `profile` or `sanitize`, `--cc PATH --out DIR --compilers C39 C40 C41 C42`.
Supply matched installations in order, each with a sibling stdlib. Only temporary
copies are edited. Use the same host Clang across revisions. The size run uses
[the scalar probe](../../../tests/harness/check_scalar_bindings.py). Each cell gives
generated C bytes / executable bytes / emission ms / compile and link ms.
Emission uses three warm measurements and their median. Compilation is one
-O2 observation. Concurrent host work and filesystem caches affect build times.
All four revisions matched output and allocation attempts on each host.

| Host and fixture (attempts) | 39 | 40 | 41 | 42 |
|---|---|---|---|---|
| Windows scalar (23) |230125/56320/62.0/1531.5|235452/67584/87.2/1835.7|237349/73216/73.0/1541.1|236850/73216/69.4/1655.8|
| Windows templates (21) |209532/52736/57.6/1208.7|210676/54784/57.2/1228.0|213659/62976/64.6/1323.6|213160/62976/61.5/1251.5|
| Windows list_join (173) |264385/94720/87.2/1661.9|265214/95232/80.3/1580.3|266419/96768/95.5/1804.5|270635/93184/89.2/1606.6|
| WSL scalar (23) |229653/48664/12.1/1471.0|234980/61080/13.9/994.4|236877/65176/16.9/1080.6|236378/65176/14.7/1075.8|
| WSL templates (21) |209624/43792/11.7/715.8|210768/43872/11.9/778.4|213751/52064/12.7/888|213252/52064/12.6/804.4|
| WSL list_join (173) |263173/90352/20.6/1338.5|264002/90392/20.4/1380.8|265207/90392/22.3/1507.2|269423/86680/22.9/1235.9|
| macOS scalar (23) |230957/54952/8.6/188.1|247235/55096/11.4/221.3|238181/71560/10.0/221|237682/71560/10.1/222.4|
| macOS templates (21) |209884/53656/5.7/142.2|213414/53704/6.0/152|214011/53704/6.4/176.5|213512/53704/6.6/176.7|
| macOS list_join (173) |265477/71976/9.9/260.2|266253/72024/10.6/260.5|267511/72024/11.2/266|271727/88840/11.2/290.3|

The scalar executable grew on every host by revision 42. Template binary
growth was visible on Windows and WSL. Join added generated C everywhere,
with a larger executable only on macOS. Retain those costs for 9.6E.

## Private ownership experiment

The [trial builder](../../../tests/fixtures/phase96_builder.h) starts once in fresh
stack storage. Its address identifies the sole owner. Reserve checks capacity,
append checks addition and doubling and leaves room for a terminator. Growth
copies both the prefix and any aliased suffix before releasing old storage.
Failure leaves length, capacity, bytes and generation intact. Successful
mutation invalidates prior checked borrows. Raw input spans last one call.
Finish copies synchronously into the tracked V1 sink and closes the builder
even on sink failure. Discard releases unpublished capacity before raising
a package failure. A copied owner, second close or stale borrow fails.
This test allocator measures native heap use and has no isolate quota integration.

The [workload](../../../tests/fixtures/phase96_build.meo) builds identical strings
by repeated addition, repeated two-part interpolation and list construction
plus empty-separator join. Only join has all inputs within one package call.
Combining separate assignments would require a separate proof of observable
values, evaluation order and exception behavior under [V1](../../language/syntax.md).
Reserve makes a checked sizing pass before writing directly to the sink.
Exact uses the same pass with a private buffer. Grow uses geometric growth.
All three variants replace only the temporary revision 42 join body.

## Construction results

[The driver](../../../tests/fixtures/phase96_profile.c) checks every output byte
before timing. Tiny repeats x three times. ASCII repeats abcd 1,024 times.
UTF8 repeats U+00E9, NUL and U+1F642 together 1,024 times. Each time is the
median of five calibrated -O2 batches in microseconds per construction including
release, using C clock() on each host. Treat small differences cautiously.
Windows and WSL shared hardware during the run. Compare within each host.

Separate validated runs count allocation attempts, explicit memcpy and memmove
bytes (including list storage, excluding allocator internals and direct stores)
and peak live requested heap bytes, excluding stack and process overhead.
Peaks are Windows / WSL / macOS, collapsed where identical. Raw sample reports
go to the requested output directory.

| Version and operation | Input | Attempts | Copied B | Peak B | Windows us | WSL us | macOS us |
|---|---|---:|---:|---:|---:|---:|---:|
| 39 concat | tiny | 4 | 9 | 64 | 0.481 | 0.131 | 0.239 |
| 39 concat | ascii | 1033 | 2111424 | 16384 | 128.906 | 84.75 | 48.83 |
| 39 concat | utf8 | 1033 | 3688909 | 16384 | 144.531 | 125.408 | 64.426 |
| 39 template | tiny | 6 | 12 | 67 | 0.504 | 0.204 | 0.278 |
| 39 template | ascii | 2056 | 4206528 | 20477 | 289.062 | 189.309 | 96.857 |
| 39 template | utf8 | 2056 | 7355341 | 23546 | 375.0 | 259.195 | 128.34 |
| 39 join | tiny | 3 | 75 | 304/304/296 | 0.526 | 0.234 | 0.267 |
| 39 join | ascii | 19 | 61280 | 37040/37040/37032 | 47.852 | 37.624 | 18.032 |
| 39 join | utf8 | 19 | 64365 | 37040/37040/37032 | 58.594 | 37.766 | 18.811 |
| 42 concat | tiny | 4 | 9 | 64 | 0.351 | 0.128 | 0.236 |
| 42 concat | ascii | 1033 | 2111424 | 16384 | 115.234 | 84.557 | 46.151 |
| 42 concat | utf8 | 1033 | 3688909 | 16384 | 140.625 | 115.521 | 63.311 |
| 42 template | tiny | 6 | 12 | 67 | 0.641 | 0.352 | 0.375 |
| 42 template | ascii | 2056 | 4206528 | 20477 | 3750.0 | 3464.125 | 2247.469 |
| 42 template | utf8 | 2056 | 7355341 | 23546 | 4937.5 | 4591.125 | 2394.906 |
| 42 join | tiny | 3 | 75 | 304/304/296 | 0.389 | 0.275 | 0.29 |
| 42 join | ascii | 19 | 61280 | 37040/37040/37032 | 48.828 | 45.168 | 23.082 |
| 42 join | utf8 | 19 | 64365 | 37040/37040/37032 | 49.805 | 51.085 | 23.716 |
| reserve join | tiny | 3 | 75 | 276/276/268 | 0.42 | 0.316 | 0.288 |
| reserve join | ascii | 11 | 53152 | 37040/37040/37032 | 52.734 | 53.014 | 22.668 |
| reserve join | utf8 | 11 | 56224 | 37040/37040/37032 | 53.711 | 52.289 | 23.843 |
| exact join | tiny | 4 | 78 | 307/307/299 | 0.656 | 0.316 | 0.289 |
| exact join | ascii | 12 | 57248 | 37040/37040/37032 | 80.078 | 45.932 | 22.712 |
| exact join | utf8 | 12 | 63392 | 40112/40112/40104 | 80.078 | 48.58 | 23.578 |
| grow join | tiny | 4 | 78 | 336/336/328 | 0.717 | 0.285 | 0.306 |
| grow join | ascii | 19 | 61312 | 37040/37040/37032 | 48.828 | 44.901 | 22.142 |
| grow join | utf8 | 20 | 71533 | 41136/41136/41128 | 78.125 | 61.748 | 23.179 |

## Verification and decision

Windows, Linux WSL and macOS passed byte comparisons and runtime accounting.
For phase96_build and [phase96_join](../../../tests/fixtures/phase96_join.meo)
the counted traces were 13/40 (39 and 42 each), 13/37 (reserve), 14/41
(exact) and 14/44 (grow). Each host passed 269 single failures and 269
persistent failures. These cover throwing separators, weak replacement,
source integrity, growth and publication failures. The driver also exercised
self-append across relocation, failed growth and retry, stale borrows,
overflow, copied owners, repeated finish and discard. The compiler probe
with --run-generated --positive tests/fixtures/phase96_build.meo passed
932 injected failures and resolver-free execution per host. All five WSL
variants passed ASan with leak detection and UBSan on the driver workloads.
No leaks were observed. Sanitizers ran separately from fault sweeps.

**Keep the revision 42 sink and single-pass join.** Exact saves seven
allocations on large joins relative to 42, but direct reservation saves
eight and avoids copying another 4,096 or 7,168 bytes. Grow raises peak
live heap by 4,096 bytes on multibyte joins. Neither builder consistently
improves time across hosts. Direct reservation also costs a second list
traversal and slowed both large cases on Windows and WSL. Keep all three
alternatives confined to the reproducible test harness. No public builder
or ABI change is proposed.

**Original interpolation finding.** The ASCII loop took about
13x, 18x and 23x the revision 39 time on Windows, WSL and macOS respectively
with unchanged copy and allocation counts. In generated C, each new
template starts empty. Passing the previous result as the first substitution
makes the whole growing prefix new to meo_sink_finish_from. Its UTF-8 check
therefore visits 2,099,200 bytes across the ASCII loop including the added
pieces. The follow-up below isolates the validation cost.

## Interpolation follow-up

Run [profile_interpolation.py](../../../tests/harness/profile_interpolation.py)
with `--cc CLANG --baseline C39 --previous ORIGINAL42 --compiler CURRENT`.
Keep a pre-fix revision 42 compiler for `--previous`. Both revision 42 builds
use the same revision 42 stdlib. The current compiler changes emitted C only.
The profiler reuses the byte checks and timing method above. It also compiles
two temporary controls from the original revision 42 output for this fixed
valid fixture. No-scan disables the finish-time scan while retaining the
package calls. Direct replaces the four calls with two runtime appends.
Neither substitution is a compiler option or a general optimization.

The [emitter](../../../compiler/src/lowering/emit_c_strings.c) passes the evaluated
string or literal to the [scoped sink](../../../runtime/memory/string_sink_runtime.h)
once. The package still supplies the template policy and receives the same
borrowed view. After a successful append, the sink advances the validated
boundary only when the write starts at that boundary and exactly matches the
immutable input pointer and byte length. No prefix can be skipped after a
foreign or partial write. Validate the entire remaining suffix together so
providers may still split a scalar across writes. This relies on the existing
immutable UTF-8 and synchronous native borrow contracts. Failure handling,
source order, suspension rules and the public ABI stay unchanged.

Scratch is tracked before native entry. The empty top slot can be popped
directly on success. Acquired scratch and failures use normal cleanup.
A trial deferring registration until the first scratch request gave mixed
timings and was discarded. The fix removes repeated decoding of forwarded
text. Immutable assignments still copy the growing result on each iteration.


### Follow-up measurements

Median microseconds per construction, with Windows and WSL timed separately.
All variants verified the expected bytes. Each row uses the same inputs as
the construction table. Host scheduling and clock resolution affect these
observations, particularly Windows wall time. Compare large effects within
a row. The controls are independent builds, so differences are estimates.

| Host | Input | 39 | Original 42 | No-scan | Direct | Fixed |
|---|---|---:|---:|---:|---:|---:|
| Windows | tiny |0.572|0.961|0.870|0.542|0.946|
| Windows | ASCII |257.812|6125|539.062|355.469|445.312|
| Windows | UTF8 |445.312|5625|703.125|359.375|437.500|
| WSL | tiny |0.204|0.357|0.351|0.211|0.322|
| WSL | ASCII |186.590|3452.688|235.730|187.324|243.375|
| WSL | UTF8 |255.535|4571.625|500.961|257.145|307.609|
| macOS | tiny |0.290|0.366|0.350|0.288|0.336|
| macOS | ASCII |98.672|2249.344|118.791|97.547|112.916|
| macOS | UTF8 |130.480|2398.625|145.754|131.816|142.340|

Eliminating scans alone removed over 90% of original ASCII time on every
host. The production fix sped up ASCII construction by 13.8x, 14.2x and
19.9x respectively and multibyte construction by 12.9x, 14.9x and 16.9x.
Tiny strings showed little benefit. Scope handling and package calls still
cost time. The fixed ASCII loop took 1.73x, 1.30x and 1.14x revision 39 time.

[Template verification](../../../tests/harness/check_template_bindings.py)
observed zero scans for whole forwarded inputs, including repeated writes.
It checked partial spans, same-length replacements, malformed prefixes and
suffixes, valid split scalars and repeated scratch growth in disposable
packages. The template fixture retained 21 allocation attempts and identical
output on each host. Generated C grew by 985 bytes. The executable grew by
2,560 bytes on Windows and 4,096 bytes on WSL and stayed unchanged on macOS.

On each host the build, template, suspension, join and scalar fixtures
covered 13, 21, 8, 40 and 23 allocation positions respectively, plus seven
for replacement hooks. Both single and persistent sweeps passed at every
position. Runtime selection, resolver-free execution and 930 injected
compiler failures passed per host. WSL ASan with leak detection and UBSan
passed build, template, scalar and join. Suspension ran under normal runtime
validation. No leaks were observed.
