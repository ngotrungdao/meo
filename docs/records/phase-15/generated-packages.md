# Phase 15.5 — Generated C packages

> **Historical record.** See the [author guide](../../guides/native-review.md#generate-a-package)
> and [installation guide](../../guides/installation.md) for current instructions.

## Results

The clean SQLite CLI printed `42` on all three hosts. Each SQLite package
used nine direct bindings and one generated adapter. Each application
opened and closed one database, prepared and finalized one statement,
and observed no output from the failed prepare. Both the generated query
and the system control reported successful shutdown and zero live SQLite
bytes. These observations match the [baseline](baseline.md#sqlite)
for the scalar query. The [evidence](generated-packages.json) includes
target, tool and package hashes, the ten outcomes and the fresh system
measurements.

| Host | Generated SQLite 3.55.0 peak bytes | System version | System peak bytes |
| --- | ---: | --- | ---: |
| Windows x64 | 62,128 | 3.53.4 | 70,160 |
| WSL Linux x64 | 62,104 | 3.46.1 | 64,056 |
| Experimental macOS arm64 | 65,408 | 3.54.0 | 155,864 |

The system and generated providers differ in version and build settings.
These peaks cannot isolate the cost of binding generation.

The quick tier, distribution checks, author review, configured discovery,
LVGL and Nuklear header comparisons, constants, delivery, lifetime and
system-library controls passed on all three hosts. Native planning covered
75 injected allocation failures on Windows and 96 on each POSIX host,
leaving zero live tracked allocations and no staged files. Native analysis
covered four allocation failures per host and returned to zero tracked
bytes. Linux also ran the planning, analysis and copy-and-retention probes
under AddressSanitizer and UndefinedBehaviorSanitizer with leak detection.
A separate Linux run checked both generated executables with
LeakSanitizer. Both reached the exit leak check and exited successfully
without a leak report. The SQLite counters alone cover only SQLite.

## Reproduce

Use an extracted Meo installation and an empty output directory. Place
the [SQLite 3.55.0 amalgamation](https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip)
at `dist/sqlite-amalgamation-3550000.zip`. The [SQLite download page](https://www.sqlite.org/download.html)
published SHA3-256 `d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214`.
The harness verifies the archive before extracting only `sqlite3.h` and
`sqlite3.c`. It makes no network requests. Run each host separately.

Windows compiles the original SQLite implementation as an independent
package unit. In the first Linux check, the staged validation prelude
included system headers before SQLite enabled libc features. Clang
reported missing declarations including `nanosleep`. The final POSIX
fixture uses bundled Clang to compile the unchanged provider on its own
and `/usr/bin/ar` to prepare a regular target archive. That preparation is
an author prerequisite. The published consumer uses only Meo and the
package. The normal driver validates the archive and linked declarations.

```text
python -B tests/harness/native_generation_tests.py --compiler <meo> --sqlite dist/sqlite-amalgamation-3550000.zip --report <out>/generated.json
python -B tests/harness/native_system_libraries.py --compiler <meo> --report <out>/system.json
```

Omit `--sqlite` and `--report` to run only the small adapter project.
The registered matrix command skips the SQLite comparison only when
the optional archive is absent. A mismatched archive fails verification.

For the separate Linux leak check, run `adapters` and `sqlite` from
the harness in separate temporary directories. Before removing either
directory, run this command from its `clean/consumer` subdirectory with
the system LeakSanitizer runtime available.

```sh
LD_PRELOAD=/usr/lib/x86_64-linux-gnu/liblsan.so.0 \
LSAN_OPTIONS=detect_leaks=1:leak_check_at_exit=1:exitcode=23:verbosity=1 \
./build/consumer
```

Require the exit leak check in stderr, no error report, status zero
and a final output line of `42`.

## Controls

The [adapter fixture](../../../tests/harness/native_generation_tests.py)
contains an inline function, a macro that reads its first argument twice,
a failed output call that writes a value and a tagged event with integer
and floating alternatives. Its separate consumer verifies left-to-right
argument evaluation exactly once, checked C integer narrowing, unchanged
output after failure or tag mismatch and a successful value of `42`.
The generated unit checks both record layouts against the target frontend.
The review map covers direct calls, generated adapters, a manual decision
and explicit exclusions.

A missing implementation is selected without a call in the author's public
wrapper. The validation-only link probe must still reject it. Invalid macro
arity, variadics, an unresolved triple pointer, an incompatible union member,
an author file collision, a changed C provider and changed packing exercise
other failure paths. The fixture compares the prior package tree, pointer,
application and author inputs, then regenerates an identical new image.

The SQLite fixture has **zero handwritten C binding lines**. The upstream
implementation remains C. A Meo module owns the public API and explicitly
constructs the database and statement owners. The generator emits nine
direct declarations and one adapter for `sqlite3_prepare_v2`. Its input
length is fixed to `-1` and the optional tail output receives NULL. No
address into a temporary Meo string is returned. The database stays live
through statement cleanup. Every non-null owned output is registered
before the status is interpreted. No window, callback or worker is needed.

Only the published package and the installed toolchain enter the clean
CLI consumer. Neither GUI library enters its project graph. Its query
executes `SELECT 6*7`, reads column zero and checks completion. Owner
observations and the return values of two close attempts per resource
measure the handoffs. The second close must return null. A failing
`SELECT FROM` leaves the statement owner closed. The test measures
SQLite's own high-water mark and live bytes after shutdown. These figures
exclude Meo, compiler and operating-system memory.
