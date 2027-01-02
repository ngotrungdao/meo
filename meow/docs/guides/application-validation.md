# Application validation

> **Status:** current · **Authority:** usage guide · **Owner:** applications

Follow the [Phase 48 adoption checks](../../plans/phase-48-adoption.md) for optional flags, empty requests, SQL NULL, initialized resources and original-source debugging.

The [search CLI](../../../examples/regex_search/README.md) and
[REST client](../../../examples/rest_client/README.md) exercise traversal,
cancellation and network transfers. The next five projects use ordinary
Meo packages with no compiler, ownership, ABI or standard library changes.
The desktop targets are Windows x64, Linux x64 and experimental macOS arm64.
The numerical/inference projects are ordinary AI CLI experiments, outside
Meow's framework scope; their packages live in
[the experiment tree](../../../experiments/cli/ai/README.md).

## Build the examples

Start with an [installed compiler](../../../docs/getting-started/installation.md) on PATH. Prepare the
[workbench packages](workbench.md#build-and-launch) or use the `vendor`
directory from a freshly created [0.4.0 GUI starter](gui.md).
Set aside a fresh working directory for each run. The
[SQLite offline builder](../../packages/prepare_data.py) verifies its SHA-256
pin and needs no AI input. The optional
[AI experiment builder](../../../experiments/cli/ai/prepare_data.py) reuses it
and stages pinned Genann source and its license for the legacy mixed regression.

| Input | Local filename | SHA-256 |
| --- | --- | --- |
| [SQLite 3.55.0 amalgamation](https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip) | `sqlite-amalgamation-3550000.zip` | `c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782` |
| [Genann 8dcd1db](https://codeload.github.com/codeplea/genann/tar.gz/8dcd1db031c53176cffcbe4a7530ce040bb59b1d) | `genann.tar.gz` | `3e233ec5ec7cfdaa521ce274ae153d7761fce8a11b2995509c10a2ad410faf5e` |

Run from the repository root. On POSIX use `python3`, the installed
`meo` path and the system Clang and archiver. The Windows recipe uses
the installed LLVM tools and MinGW sysroot. Rebuild native packages
separately on each host.

```text
python -B meow/packages/prepare_data.py --compiler dist/meo.exe --sqlite dist/sqlite-amalgamation-3550000.zip dist/data
python -B experiments/cli/ai/prepare_data.py --compiler dist/meo.exe --sqlite dist/sqlite-amalgamation-3550000.zip --genann dist/genann.tar.gz dist/ai-data
python -B meow/applications/prepare26.py --compiler dist/meo.exe --data dist/data notebook dist/apps
python -B meow/applications/prepare26.py --compiler dist/meo.exe --data dist/data --gui meow/applications/workbench/vendor workbench dist/apps
python -B meow/applications/prepare26.py --compiler dist/meo.exe --data dist/data note_service dist/apps
python -B meow/applications/prepare26.py --compiler dist/meo.exe numerical dist/apps
python -B meow/applications/prepare26.py --compiler dist/meo.exe --data dist/ai-data inference dist/apps
```

[Preparation](../../applications/prepare26.py) invokes `meo create cli`
and copies each project's own dependencies. In the corresponding
`dist/apps/<name>` directory run `meo check`, `meo build` and the command
below. Use new disposable databases. SQLite creates files and the examples
create a notes table. On Linux prefix the workbench launch with
`LD_LIBRARY_PATH="$PWD/vendor/sdl/sdk"`. Keep the staged SDL libraries next
to the executable on Windows and macOS, including in `build/debug`.
On macOS also retain `libmeosqlite.dylib` beside each SQLite consumer.
Preparation installs these files in both build directories.

| Project | Run from the project directory | Expected result |
| --- | --- | --- |
| [notebook](../../applications/notebook/src/notebook/main.meo) | `meo run -- scratch.db verify` | A fresh database reports zero rows after rollback. Use `add "first note"` or `list` in place of `verify` to see the count and latest note. |
| [workbench](../../applications/workbench/database.meo) | `meo run -- a.db b.db --demo` | Rolls back in A, chooses B, commits “trial” and closes. Omit `--demo` for interactive use. |
| [numerical](../../applications/numerical/src/numerical/main.meo) | `meo run -- weights.csv 1 0` | Prints 3.25. No native inference library is needed. |
| [inference](../../applications/inference/src/inference/main.meo) | `meo run -- weights.csv` | Checks the two accumulated results and two batches of 5,000 predictions with private models, prints four predictions and reports milliseconds for Meo then Genann. |

## SQLite and the workbench

[Database](../../packages/sqlite/src/sqlite/api.meo) owns one connection
and at most one prepared statement. Bind parameters from 1, read columns
from 0 and distinguish a nullable integer or text value from a type error.
Text is copied on bind and decoded from a bounded copy on read. `reset`
clears bindings. Wrap each statement in `try` and `finally` with `finish`
before starting another. A step error is reported at the call site.
The [C adapter](../../packages/sqlite/native/db.c) finalizes outstanding
statements before closing. Extension loading is disabled.

The [notes package](../../packages/notes/src/notes/api.meo) limits new
notes to 256 UTF-8 bytes. The workbench opens the two paths supplied at
launch and lets the user switch between them. It has no native file dialog.
A database isolate owns both connections and serializes whole commands.
The UI polls for a reply after frame cleanup, keeps at most one request
outstanding and ignores stale results after a switch. The demo delays
database work to check that frames continue. See the [concurrency guide](../../../docs/concurrency/async.md) for shutdown and cancellation behavior.

## Bounded HTTP service

Run the [service](../../applications/note_service/src/note_service/main.meo)
only when live localhost testing is authorized. From its project directory,
`meo run -- scratch.db 8080` listens on IPv4 loopback for one batch.
Send a GET to `/notes` for a count or a POST with a UTF-8 body of at most
256 bytes and a Content-Length. This is a disposable local test service
without authentication or TLS. Never expose it to a public interface.

The first accept waits up to five seconds. A second client has 250 ms to
join. The listener closes before draining either slot. Each admitted socket
owns its own parser. The pair alternates short reads and serializes writes
through a bounded queue to a dedicated SQLite isolate. A stalled request is cancelled after a
1,200 ms read budget. Writes use 200 ms timeouts. Structured events record
the slot and outcome without logging note contents. A disconnect after
commit can lose the response. Retrying a POST can insert a second row.

## Inference contract

The [Meo implementation](../../../experiments/cli/ai/packages/dense/src/dense/api.meo) loads
nine finite, bounded weights from a comma-separated file of at most 1,024
bytes. Each row is bias, first coefficient, second coefficient. Two hidden
ReLU units feed one linear output. The [native adapter](../../../experiments/cli/ai/packages/genann/native/model.c)
negates the three biases to match Genann's convention. It copies the output
scalar before the next call. Cancellation takes effect between predictions.
The model owns mutable scratch space and must stay with one caller.

| Input | (0, 0) | (1, 0) | (0, 1) | (1, 1) |
| --- | ---: | ---: | ---: | ---: |
| Expected with the [sample weights](../../applications/numerical/weights.csv) | 1.25 | 3.25 | −0.5 | 0.25 |

## Verification and findings

```text
python -B meow/tests/integration/database/database_data.py --compiler dist/meo.exe --data dist/ai-data --gui meow/applications/workbench/vendor
```

The [regression](../../tests/integration/database/database_data.py) builds release and
debug projects, checks persisted rows independently, compares known
predictions and verifies the previous executable survives a bad build.
Append `--live` only with explicit approval. It runs a split POST while
another client stalls, checks refusal of a third client, verifies event
order and persisted contents, then checks a single GET and malformed input.
The default skips live requests.

The [allocation probe](../../tests/integration/database/database/data.meo) deliberately
leaves a live statement and model for lexical destruction. It covers a
constraint error and rollback, cancellation, failed creation of each native
owner, and one-shot and persistent failures at managed allocation sites.
SQLite's own high-water counter is separate from Meo and wrapper counts.
These measurements exclude the GUI, OS resources, filesystem cache and
the full service process.

In Phase 26 all three hosts passed the five release and debug project checks, including
the approved loopback cases. The raw probe peaked at 1,024 tracked Meo
bytes. Each host finished 102 managed failure cases at 51 sites, both
native owner denials and a clean retry with zero tracked Meo bytes,
wrapper owners and SQLite bytes remaining. POSIX used ASan and UBSan on
the probe. The precompiled SQLite engine has its own counters.

| Host | SQLite peak bytes | Release Meo / Genann ms | Debug Meo / Genann ms |
| --- | ---: | ---: | ---: |
| Windows x64 | 85,112 | 0 / 0 | 0 / 31 |
| WSL Linux x64 | 85,080 | 2 / 3 | 10 / 18 |
| Experimental macOS arm64 | 85,128 | 17 / 5 | 29 / 13 |

* **Packages** should add further SQLite types and busy handling as needed.
  Keep statement and model pointers private. No general tensor, training
  or model exchange API follows from this fixed-size example.
* **Applications** own admission policy, idempotency, shutdown deadlines
  and database scheduling. The batch test supplies no sustained-load result.
* **macOS driver** should diagnose which archive member or reference it
  cannot verify. The static SQLite archive passed the raw probe but failed
  project linking at the driver's archive verification step. The Mac
  package links a shared provider exporting only the adapter's `db_*`
  functions. The engine stays private. Archive verification is unchanged.
* **Tooling** should automate runtime placement for external GUI providers
  and provide finer timing for short loops. The timer excludes model loading
  and output. Each loop sums 10,000 predictions and includes language or
  native-call overhead. A zero means the clock did not advance during the
  sample. These measurements cannot establish a general speed ratio.
* **Release verification** still needs the [device checklist](workbench.md#device-and-release-checklist)
  and independent measurements of third-party and system allocations.

## Measurement procedure

Run the [release sampler](../../tests/integration/database/database_profile.py) once
with the same inputs as the regression. Add `--desktop-kit` followed by
the matching kit path to show and close one native counter frame.

```text
python -B meow/tests/integration/database/database_profile.py --compiler dist/meo.exe --data dist/data --gui meow/applications/workbench/vendor
```

The sampler times one new release process from launch through exit,
including file access, initialization and shutdown. It checks the output.
Build time is excluded. On POSIX the parent polls for exit at 0.5 ms
intervals. On Linux install GNU `/usr/bin/time`. Its child memory report
avoids counting the Python launcher before exec. The elapsed sample
includes this wrapper. The GUI database replay uses dummy video and includes event
waits. Peak memory is the OS working set high-water mark on Windows and
maximum resident size on POSIX. These figures include system and library
costs outside the allocation probes. A single run is sensitive to host
scheduling, file caches and timer resolution.

Each cell gives elapsed milliseconds / peak MiB. The counter is a
single frame on the Windows, X11 or Cocoa driver. The other four rows
exercise Phase 26. These measurements include startup and should be
compared separately from the in-process inference loops above.

| Release project | Windows x64 | WSL Linux x64 | Experimental macOS arm64 |
| --- | ---: | ---: | ---: |
| notebook | 874.639 / 5.60 | 3.685 / 3.36 | 197.017 / 2.88 |
| numerical | 908.177 / 4.82 | 2.232 / 1.98 | 101.545 / 1.73 |
| inference | 642.354 / 4.91 | 7.523 / 2.39 | 119.753 / 1.80 |
| workbench | 1206.541 / 12.68 | 535.432 / 7.56 | 800.681 / 12.11 |
| Native counter | 950.977 / 18.59 | 64.050 / 6.84 | 359.949 / 80.66 |

The native Cocoa sample again had the highest process peak. The earlier
[matched C and Meo workbench samples](workbench.md) showed similar peaks
within each host. Isolating the renderer and window-system costs needs
separate profiling. No per-frame leak or language overhead can be inferred
from these high-water marks.

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
