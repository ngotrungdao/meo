# Meo pre-release readiness assessment

> **Status:** current · **Authority:** engineering assessment and recommendations · **Owner:** release planning

**Baseline:** Phase 21, standard library revision 55. This assessment records
why the [publication roadmap](roadmap.md#publication-strategy--developer-preview-through-10)
prioritizes application development. Use the roadmap to track completion and
the [implementation status](guides/status.md) to check what ships today.
All proposed APIs and syntax below are illustrative and require design review.

## Executive assessment

Meo is ready to prepare for a public developer preview. I would wait before
calling it a production-ready general-purpose language. The compiler can
already build a substantial tool, the Meo implementation of
[meo-bind](../tools/bind/meo/README.md). The main risk for a new user is
running into missing everyday operations before they experience the benefits
of the ownership system.

Consider a first project that downloads a JSON document over HTTPS, filters
its rows, sorts them by price, timestamps the result and saves it. Meo already
has JSON traversal, collections and atomic file publication. At this baseline
the developer still has to supply hostname resolution, HTTPS, general
sorting, time and fixed-precision formatting. Each missing piece pulls them
away from the application they came to write.

I would spend most of the next development effort on reusable libraries,
ownership diagnostics and a smooth first installation. Use real applications
to decide which remaining problems justify language changes. Start gathering
external feedback at 0.1.

### Evidence and limits

The review covered compiler and runtime sources, package declarations,
language rules, test harnesses, developer commands, release automation and
the application code in meo-bind. Focused checks used the installed Windows
compiler. No new cross-platform certification or exhaustive memory audit was
performed for this assessment.

The [Phase 21 inspection measurements](roadmap.md#phase-21-follow-up--fewer-clang-launches-during-inspection)
show that the Meo author took 33–36% less time on Windows, 43–44% less on
Linux through WSL and 27–28% less on macOS than the C++ reference for one
small header. Both implementations produced matching reports. This demonstrates
a useful real workload. Large SDKs, numerical kernels, servers and GUI
applications need their own measurements.

### Engineering judgment at the baseline

These subjective scores indicate where I would invest effort. They are
independent of test pass rates and compatibility guarantees.

| Area | Out of 10 | Assessment |
| --- | ---: | --- |
| Core language | 8.5 | Strong foundation for substantial programs |
| Ownership and memory management | 8.5 | Distinctive model with explicit lifetime rules |
| Type system | 8 | Capable value and reference types |
| Generics | 8 | Useful across applications, numerical constraints deserve study |
| C interoperability | 8.5 | Strong foundation for native packages with reviewed contracts |
| Concurrency | 7.5 | Capable scheduler, cancellation and shutdown risks remain |
| Compiler architecture | 8 | Useful separation of analysis, lowering, driver and packages |
| Debugger | 8 | Comprehensive inspection and stepping facilities |
| LSP and VS Code | 8 | Strong editing and navigation foundation |
| Standard library | 4.5 | Many common application operations remain missing |
| Package ecosystem | 4 | Dependency infrastructure exists, few ready-made integrations |
| Testing experience | 6 | Good runner, limited assertion and fixture facilities |
| New-user documentation | 5 | Extensive technical material, steep first steps |
| Distribution | 6.5 | Good archive workflow with outstanding host dependencies |
| AI development | 3 | Native integration is promising, numerical foundations are missing |

## Standard library inventory

The [standard library](../stdlib) contains 14 package manifests. Built-in
collections, exceptions, tasks, channels and atomics also contribute to the
programming environment. The [standard foundations guide](guides/standard-foundations.md)
documents package limits and native dependencies.

| Package | Available at revision 55 | Most useful next step |
| --- | --- | --- |
| std.console | Input, output, error streams and async operations | Integrate with streaming and formatting |
| std.text | Unicode normalization, casing, searching, transformations and parsing | Splitting, tokenization and character utilities |
| std.builder | Bounded fragments, snapshots and line scanning | Reuse in streaming writers |
| std.bytes | Range copies, comparisons and binary cursor | More typed encodings |
| std.filesystem | Files, directories, positioned I/O, atomic publication and persistent reader | Persistent writer, append and metadata |
| std.paths | Lexical paths, canonical identity, traversal and temporary storage | Preserve the distinction between spelling and identity |
| std.process | Arguments, environment, child processes, streams and cancellation | Reusable CLI parsing and environment lookup |
| std.net | TCP listeners, connections and asynchronous transfers | DNS, address types and stream helpers |
| std.json | Bounded document parsing, traversal and encoding | Typed access, construction and streaming |
| std.toml | Configuration parsing and selected typed reads | Floating-point values, dates and writing |
| std.hash | SHA-256, CRC-32 and file hashing | Extend when concrete package needs arise |
| std.zip | Stored UTF-8 archive creation | Reading, compression and safe extraction |
| std.order | String sorting, lower bound and specialized integer operations | Generic algorithms |
| std.native | Native integration and resource support | Validate composition in larger applications |

The rewrite of meo-bind explains the strengths of this collection. File
identity, process capture, hashing and parsing all received substantial
attention. The tool still implements [word and line splitting](../tools/bind/meo/src/bindtool/providers.meo)
and [command parsing](../tools/bind/meo/src/bindtool/main.meo) itself. Extract
the reusable behavior and leave binding policy in the application.

## Library priorities

P0 identifies the most important early work. The 0.1 CLI preview needs a
coherent subset of it. Complete the network-dependent P0 work for the 0.2
application preview. P1 targets general-purpose stability. P2 can follow
publication as applications demand it.

### P0 — Mathematics, time and randomness

**Math.** Add absolute value, minimum, maximum, clamp, sign, rounding, roots,
powers, exponentials, logarithms, trigonometry, constants, floating-point
classification, integer GCD and LCM, hypotenuse, interpolation and approximate
comparison. Define the minimum signed integer case, overflow, non-finite
values and domain errors. Preserve debug and release arithmetic semantics.
Keep implementations in a package using established host libraries as needed.

**Time.** Distinguish monotonic elapsed time from UTC wall time. Scheduler
delays and I/O deadlines already exist. Developers also need durations,
instants, timestamps, dates, times, UTC offsets and a stopwatch. Support
Unix time, ISO 8601 parsing and formatting, checked arithmetic, leap years
and local conversion. Prefer allocation-free value structs for ordinary
arithmetic. Named zones and historical daylight-saving rules can follow.

**Randomness.** Give simulations, games and tests an explicitly owned seeded
generator with bounded integers, floating-point samples, Boolean values,
shuffle, sampling and byte filling. Expose secure operating-system random
bytes through a separate API. Avoid implicit mutable global state.

Illustrative use of the proposed packages follows.

```meo
import std.math;
import std.time;
import std.random;

float64 distance(float64 v_x, float64 v_y) {
    return math.hypot(v_x, v_y);
}

void main() {
    time.Instant v_start = time.monotonic();
    random.Generator s_rng = new random.Generator(12345);
    int64 v_number = s_rng.nextInt(0, 100);
    time.Duration v_elapsed = time.elapsed(v_start);
}
```

### P0 — Generic algorithms and collection ownership

[std.order](../stdlib/order/src/order/api.meo) handles strings and selected
integer operations. Start with generic value sorting, stable sorting,
comparators, binary search, reversal, find, find-index, minimum, maximum,
count, any, all, filter and transform. Add fold, partition, grouping,
deduplication and merging as the API matures.

A list of embedded objects raises a separate problem. Reordering must
preserve object identity, weak observations and exactly-once destruction.
Specify collection state if a comparator throws or tries to mutate the
source. Establish these guarantees before allowing embedded sorting.

```meo
// Proposed package operation on an existing owner.
List<int64> s_values = new List<int64>();
s_values.add(30);
s_values.add(10);
s_values.add(20);
algorithm.sort(s_values);
```

### P0 — Text, formatting and encoding

Add delimiter, whitespace and line splitting, split-once, result limits,
padding, scalar iteration, character classification, escaping and efficient
sequential tokenization. Define empty fields and Unicode boundaries.

Keep interpolation syntax in the language and formatting policy in the
library. Support fixed precision, scientific notation, explicit rounding,
hexadecimal and binary output, arbitrary integer radices, alignment, padding
and locale-independent machine formatting.

Reuse [std.bytes](../stdlib/bytes/src/bytes/api.meo) for binary operations.
Prioritize Base64, URL-safe Base64, hex, percent encoding and UTF-8 validation.
Follow with UTF-16 conversion, byte-order marks, signed and floating-point
binary encoding and variable-length integers.

### P0 — Streaming I/O

A CSV parser should be reusable across files, memory buffers, process pipes
and sockets. Define reader and writer capabilities, buffered input and
output, UTF-8 text conversion, memory streams and a persistent file writer.
Provide line reading, exact reads, complete writes and bounded copying.
Specify partial transfers, EOF, invalid encoding, cancellation and flush
errors. An incomplete UTF-8 sequence may span two buffers.

Prototype scoped access to the existing resource owner. Verify which
interfaces can express that lifetime before adding abstractions to the
language. A wrapper must never outlive a borrowed native handle.

### P0 — CLI and testing

Extract a CLI parser with positional arguments, short and long options,
flags, defaults, repeated values, required arguments, subcommands, generated
help, unknown-option diagnostics and the `--` terminator.

[meo test](guides/testing.md) already discovers tests, filters them, emits
JSON and integrates with debugging and VS Code Test Explorer. A Boolean
failure still leaves the developer looking for the differing values.
Add equality, inequality, null, approximate numeric, string, collection and
expected-exception assertions. Include source locations, expected and actual
values, fixtures, temporary directories, parameterized cases, benchmarks and
optional allocation tracking.

```meo
// Proposed assertion helper using the existing Boolean test contract.
public bool test_addition() {
    testing.equal(5, add(2, 3));
    return true;
}
```

### P0 — JSON creation and access

Keep the [document-owned flat node model](../stdlib/json/src/json/api.meo).
A node carries a weak document identity and an index. Validation rejects
expired, foreign and out-of-range nodes. This design makes bounded traversal
and deterministic cleanup straightforward.

Add typed numeric and Boolean access, required and optional fields, defaults,
array lengths, member queries and useful error paths. Preserve the difference
between a missing field and JSON null. Provide a bounded writer for new
documents, JSON Lines and incremental parsing for large inputs. Consider
generated struct serialization later.

```meo
// Proposed construction API.
json.Writer s_writer = new json.Writer(4096);
s_writer.beginObject();
s_writer.stringField("name", "Meo");
s_writer.integerField("version", 1);
s_writer.endObject();
string v_json = s_writer.snapshot();
```

### P0 — Networking and HTTPS

The [readiness declarations](../stdlib/net/src/net/ready.meo) support
listening, connecting, accepting, reading, writing and closing. The
[TCP contract](language/syntax.md#built-in-tcp) accepts numeric IPv4 and
IPv6 addresses. Hostname resolution, TLS and application framing remain
missing. This is the largest gap for connected applications.

1. Add IP and socket address values, asynchronous DNS and hostname connections.
   Avoid indefinitely blocking a scheduler worker. Preserve operation deadlines.
2. Add buffered reads, exact transfers and delimiter handling. Follow with
   half-close, socket options and UDP. Multicast, Unix sockets and Windows
   named pipes can wait.
3. Provide URL parsing, validation, IPv6 hosts, ports, relative resolution,
   query parameters and percent encoding.
4. Use a maintained native HTTP or TLS provider through a reviewed package.
   Verify certificates and hostnames, define trust-store requirements and
   document platform dependencies. Keep HTTP policy outside the compiler.
5. Support GET, POST, PUT, PATCH and DELETE, headers, bodies, redirects,
   streaming, size limits, connection reuse, cancellation and typed errors.
   Validate response lifetime and partial-body cleanup before adding a server.

```meo
// Proposed caller-owned response. Streaming ownership still needs review.
http.Client s_client = new http.Client();
http.Response s_response = new http.Response();
s_client.getAsync("https://example.com/api", s_response);
console.write(s_response.text());
```

### P1 and P2 — Broader application services

| Area | Recommendation |
| --- | --- |
| Logging and diagnostics | Structured levels, timestamps, configurable sinks, redaction and flush behavior |
| Data formats | Streaming CSV, TOML dates and floats, typed collections and writing |
| Text processing | Regular expressions with explicit memory and execution limits |
| Identifiers | UUID generation, parsing and formatting |
| Compression | Deflate, gzip, ZIP reading and validated extraction with output limits |
| Collections | Queue, deque, stack, heap and priority queue |
| Networking | HTTP server, WebSocket, UDP and later platform-specific transports |
| OS and files | Common directories, environment lookup, append, permissions, metadata and file watching |
| Coordination | Higher-level task coordination built on proven existing primitives |
| Cryptographic services | High-level package APIs backed by established providers |
| Benchmarking | Warm-up, repeated measurements, statistics and allocation accounting |

Use consistent error conventions across packages. Document invalid arguments,
limits, partial results and native failures. A caller should know whether
retrying is safe and which resources it still owns.

### Where the standard library should stop

Keep basic math, time, files, processes, text, networking primitives and JSON
in the standard distribution. Decide whether the HTTP client belongs there
or in a separately distributed official package after measuring dependencies.

Maintain SQLite, PostgreSQL, MySQL, LVGL, Nuklear, graphics, audio, image
processing, Bluetooth, MQTT, tensor libraries, ONNX Runtime, llama.cpp,
CUDA and Metal as external packages. Official maintenance can give users
confidence without requiring every installation to ship each dependency.
Consider size, licensing, platform coverage, update frequency and API stability.

## Core language decisions

Meo already supports static types, generics, interfaces, inheritance,
structs, explicit class copying, nullable values, checked arithmetic,
exceptions, closures, tasks, channels, atomics, custom iteration, pattern
matching, final declarations and C integration. Focus on everyday friction.
The [V1 rule hierarchy](language/specification.md#which-rule-governs) governs
any proposed change.

### Findings from the installed compiler

A control program containing `void main() {}` passed `meo check`. Separate
Windows probes produced the following results at the baseline.

| Probe | Observed behavior |
| --- | --- |
| `int64 v_mask = 0xFF;` | Expected a semicolon at `xFF` |
| `int64 v_size = 1_000;` | Expected a semicolon at `_000` |
| `v_text.split(",")` on a string | Unknown string method |
| `s_values.sort()` on a list of int64 | Unknown list method |
| `import std.math;` | Unknown standard module |
| `import std.time;` | Unknown standard module |

The [syntax reference](language/syntax.md) explicitly defers hexadecimal
and binary literals and digit separators. Review them early. Preserve
contextual typing, width checks, signed and unsigned conversions and existing
decimal behavior. Cover malformed tokens, formatting and editor highlighting.

```meo
// Proposed literals.
uint32 v_color = 0xFF00FF;
uint8 v_flags = 0b1010_0101;
int64 v_population = 8_000_000_000;
float64 v_distance = 1_234.567_89;
```

### Teach ownership through diagnostics

An ownership error should identify the prohibited operation, explain the
lifetime involved, point to its origin and suggest a valid way to express
the intent. For example, a local `Customer s_customer` returned from an
ordinary function should lead to a diagnostic like the following.

```text
error: a strong local cannot be returned
    return s_customer;
           ^^^^^^^^^^
s_customer is owned by this function.
Its lifetime ends when the function exits.
Construct the object in the caller or pass an existing destination.
```

Apply this approach to weak expiry, embedded replacement, invalid copies,
closure captures, nullable access, final mutation, generic constraints,
collection changes during iteration and native resource access. Keep source
spans and guidance consistent between the CLI and LSP.

### Producing collections without losing ownership

The [ownership rules](language/ownership.md) prohibit returning strong and
embedded managed-object ownership from ordinary functions. This affects
split, directory listing, filter, parsing, connections and database queries.

| Approach | Advantage | Question to settle |
| --- | --- | --- |
| Caller-owned destination | Visible lifetime, reuse and existing language rules | Append or replace, aliasing, partial failure and rollback |
| Constructor-owned result | Encapsulation and existing cleanup rules | Cost and complexity of extra wrapper classes |
| Direct fresh construction into caller storage | Potentially more convenient expression | Requires a separate design and lifetime proof |

```meo
// Two proposed APIs using existing ownership conventions.
List<string> s_parts = new List<string>();
text.split("one,two,three", ",", s_parts);

text.SplitResult s_result = new text.SplitResult("one,two,three", ",");
```

Standardize the first two patterns and gather evidence before considering
the third. Test failures midway through construction with populated
destinations. Avoid implicit transfers or arbitrary strong returns.

### Native resource composition

TCP owners currently have specific strong-local construction and lifetime
rules. An HTTP connection pool and SQLite client will reveal whether existing
packages can express longer-lived ownership comfortably.

Verify that an application can contain connection state, let a helper use
it without acquiring ownership, borrow it across an asynchronous operation,
replace a failed connection and close safely during cancellation. A failed
constructor must release partially initialized resources. Address recurring
limitations through general ownership rules after testing package solutions.

### Later language conveniences

- **Collection literals.** Consider `List<int64> s_values = [10, 20, 30];`
  and map literals for value elements first. Specify left-to-right evaluation,
  duplicate keys, partial failure and cleanup. Preserve embedded identities.
- **Local inference.** Evaluate `var v_count = 100;`, `var s_customer = new Customer();`
  and `final var v_limit = 1024;` for unambiguous initialized locals. Keep
  ownership prefixes and explicit public signatures.
- **Generic numerical programming.** Determine how to express arithmetic,
  ordering, zero and one identities and checked conversions for generic sums
  and matrix operations. Explore narrow numerical constraints before general
  operator overloading.
- **Contiguous typed storage.** Prototype a package-owned `Buffer<float32>`
  and matrices. Require alignment, checked dimensions, byte-size arithmetic,
  bounds checks, lifetime-safe views, scoped native borrowing and deterministic
  release. Keep managed pointers out of raw numerical storage.

## Concurrency and memory safety before stability

The [runtime improvement notes](language/improvements.md) identify cooperative
deadlines, worker contention, temporary buffer pressure and final native
acknowledgement as areas requiring application evidence.

| Risk | Required evidence |
| --- | --- |
| A native call blocks a worker | Other tasks and deadlines remain observable, with a documented recovery strategy |
| Cancellation arrives during initialization | Every acquired resource is released exactly once |
| Provider acknowledgement never arrives | Shutdown identifies the outstanding work and retains still-accessible storage |
| Buffers are staged for asynchronous transfer | Peak memory and limits are measured under realistic concurrency |
| Shared workers are saturated | Capacity and fairness are documented across isolates |
| Errors occur during shutdown | Preserve the first failure and report cleanup evidence |

A timeout cannot authorize freeing memory still accessible to native code.
Consider process isolation for uncooperative providers. Test ordinary exits,
exceptions, allocation failures, cancellation and shutdown. Track native
handles as well as managed allocations. Zero live allocations on exercised
paths cannot prove leak freedom for every program or native dependency.

## Developer experience

### CLI consistency

Direct Windows command probes exposed inconsistent discovery behavior.

| Command | Exit status at the baseline |
| --- | ---: |
| `meo help` | 0 |
| `meo --help` | 2 |
| `meo --version` | 2 |
| `meo version` | 2 |
| `meo build --help` | 2 |
| `meo test --help` | 0 |
| `meo doc --help` | 2 |

Make global help, version reporting and per-command help consistent. Add a
library template alongside `meo create cli`, safe build cleanup and
`meo doctor`. The installation check should report compiler and library
versions, host and target, Clang, linker, debugger, package cache and
the binding tool. Distinguish missing optional tools from a broken compiler.

### API documentation

Build `meo doc` on the compiler analysis used by the LSP. Generate modules,
classes, structs, fields, signatures, constraints, exceptions, examples and
cross-references. Explain ownership on every resource-bearing API. For
example, the documentation for `filesystem.readBytes` should state that the
caller owns the destination, ownership remains with the caller, the return
value is a byte count and a file operation can raise `FileError`.

### Package management

The [manifest implementation](../driver/common/package_manifest.c) accepts
local paths and Git sources with a tag or full revision and optional
subdirectory. Existing lockfiles, offline builds, dependency updates and
native manifests provide the foundation.

Evaluate `meo add`, `remove`, `tree`, `vendor` and `package` alongside
`update`. Start with a curated Git catalogue. Establish identity, version
compatibility, conflict handling, native dependency disclosure, integrity,
cache management, replacement policy and reproducible offline builds before
launching a registry. Keep arbitrary installation scripts disabled by default.

### Compiler performance

Measure empty project creation, Hello World, 1,000-line and 10,000-line
programs, meo-bind, generic-heavy applications, unchanged builds, one-file
edits, LSP latency and debug startup. Separate emission, compilation and
linking time. Investigate incremental compilation, package caching, smaller
generated C and fewer Clang invocations. Validate source, compiler, library,
native dependency and target identities before reusing artifacts.

## Distribution and release readiness

The goal is to download, extract, build and run a project without a separate
C compiler or Python installation on supported standalone hosts. Test that
promise on clean machines. Report debugging and third-party package
prerequisites separately.

| Area | Baseline and required action |
| --- | --- |
| Windows x64 | Full archive bundles the native toolchain and debugger. Measure size and test extraction and relocation. |
| Linux x64 | Document glibc and dynamic-library compatibility. Debugging currently requires host LLDB. |
| macOS arm64 | Experimental. Debugging uses Xcode or an available adapter. Resolve redistribution of Apple SDK and toolchain components before publishing the bundle. |
| Dependencies | Establish Git availability and verify vendored builds with no network access. |
| VS Code | Verify manual VSIX installation, compiler selection, editing, testing and debugging in a fresh profile. |
| Provenance | Inventory third-party notices, record checksums, review signing and publish upgrade and rollback instructions. |
| Release evidence | The [stabilization record](guides/stabilization.md) covers revision 49. Produce fresh evidence for the exact clean, tagged candidate. |

Follow the [installation guide](guides/installation.md),
[release workflow](guides/ci-cd.md) and [verification guide](guides/verification.md).
Record exclusions explicitly. Keep the existing authorization requirements
for stress and live TCP tests.

## Six applications to validate the design

| Application | What it should prove |
| --- | --- |
| File-search CLI | Recursive traversal, filtering, text search, arguments, JSON output, timing, cancellation and console output |
| REST client | HTTPS, authentication headers, JSON creation, downloads, streaming and timeout recovery |
| SQLite application | Connection and statement ownership, parameter binding, transactions, nullable rows, iteration, rollback and concurrency policy |
| GUI application | External LVGL or Nuklear package, windows, buttons, text input, layout, callbacks, timers, files and shutdown |
| REST service | Concurrent connections, routing, request limits, database access, JSON, logging, cancellation and graceful shutdown |
| AI inference | Pure Meo vectors, matrices, activations and weight loading followed by an external runtime with tensor conversion, cleanup and benchmarks |

For each application, publish the build steps and record how much handwritten
C was necessary, where developers struggled with ownership, how failures
were handled and what memory remained live. Separate reusable library gaps
from application policy and genuine compiler limitations.

## Work to defer

Keep the four ownership prefixes. Defer garbage collection, general shared
ownership, unrestricted strong returns, implicit class copying and merging
`v_` with `e_`. Each would change assumptions developers currently rely on.

Multiple class inheritance, general operator overloading, runtime reflection,
arbitrary compile-time execution, a macro system, a self-hosted compiler
and a custom machine-code backend carry substantial implementation and
maintenance costs. Revisit them only with concrete application evidence.
Full mobile support and a central registry also deserve separate plans.
GUI and AI frameworks can develop independently as packages.

## Recommended sequence and release checkpoints

The first ten investments, in order, are math, time, random generation,
generic algorithms, text and formatting, streaming I/O, JSON construction
and typed access, testing and assertions, DNS and HTTPS, and CLI usability
and documentation. Address numeric literals and ownership diagnostics
alongside those libraries. Bring forward the onboarding work needed to
make the first preview usable.

| Phase | Work |
| --- | --- |
| 22 | Standard library foundations |
| 23 | Language usability and ownership |
| 24 | Networking and application services |
| 25 | Developer experience and packages |
| 26 | Real-world application validation |
| 27 | Public release preparation |

Use the [62 milestone checklists](roadmap.md#publication-strategy--developer-preview-through-10)
for individual work items. The release sequence draws from multiple phases.

| Release | Evidence to require |
| --- | --- |
| 0.1 Developer Preview | A useful tested CLI application, essential packages, ownership diagnostics, numeric literals, consistent help, clean installation and a first tutorial |
| 0.2 Application Preview | HTTPS, DNS, safe resource composition, package improvements and offline rebuilds |
| 0.3 Ecosystem Preview | SQLite, GUI, curated packages and realistic application examples |
| 0.5 Beta | Stable ownership rules, clearer compatibility guarantees and broader external testing |
| 1.0 Stable | Published compatibility commitments, verified artifacts, resolved release blockers and sustained developer feedback |

The deciding question for publication is whether a new developer can
download Meo, build a useful application, process data, save results, write
tests and debug failures without learning compiler internals or writing C
for everyday operations. The first preview should answer that question for
one well-supported class of applications and invite feedback on the rest.
