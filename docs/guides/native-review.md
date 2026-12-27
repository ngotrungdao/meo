# Review C binding contracts

> **Status:** current · **Authority:** author tooling · **Owner:** native packages

Use the repository's [offline inspector](../language/native-packages.md#offline-package-review-and-delivery)
on trusted local sources. These files stay with the package author.
`meo.toml`, `meo build`, `meo check` and the language server do not read
review decisions. The [language specification](../language/specification.md#which-rule-governs)
and [native ownership rules](../language/syntax.md#native-resource-ownership) still govern calls.

## Build a published sample

Use the ZIP for the installed compiler's host from the
[verification record](../records/phase-15/publication.md). Compare its
SHA-256 digest with the [published measurements](../records/phase-15/publication.json)
before building. Extract the entire archive to a new directory. Leave
the package and `consumer` directories side by side. From `consumer` run

```text
meo check
meo build --locked --offline
meo run
meo build --debug
meo test
```

The default build uses the installed Clang toolchain. No Python, SDK
setup script, generator, download or system compiler is needed on this
path. Remove any local `MEO_CLANG` override. Use a host-compatible
installation, including its standard library, sysroot and LLVM tools.

| Archive | Local dependency | Expected result |
| --- | --- | --- |
| `database.zip` | SQLite 3.55.0 | Counts, zero live SQLite bytes and a final answer of 42 |
| `canvas.zip` | Nuklear v4.13.4 | A 280 × 150 text PPM frame and a final counter of 1 |
| `widgets.zip` | LVGL v9.6.1 | A 320 × 240 text PPM frame and a final counter of 1 |

The GUI programs use scripted input. Redirect their large output to a
file if desired. The last line is a test result and must be removed
before using the preceding data as a standalone PPM. The optional test
presenter acknowledges the frame. Running the sample alone opens no window.

The package includes the reviewed declarations, C units, API and provider
inputs for its target. The root contains a decision file, binding map and
receipt. The receipt pins the reviewed provider version and file hashes.
The local `meo.lock` records the dependency graph. It does not authenticate
provider contents. Changing a version file alone does not change the
linked code. Treat the author review and ZIP digest as separate checks.

## Reproduce the sample archives

From a source checkout, stage the
[pinned inputs](../records/phase-15/baseline.md) under `dist`. Supply
`phase15.1/inputs/nuklear.h`, `phase15.1/upstream/lvgl.tar.gz` and
`sqlite-amalgamation-3550000.zip` there. The
[publication harness](../../tests/harness/native_publication_tests.py)
requires the author tools, Python, a matching extracted compiler and
`llvm-ar.exe` on Windows or Clang and `ar` on POSIX. Use a fresh output
directory. It publishes only after the requested checks pass.

```text
python -B tests/harness/native_publication_tests.py --compiler <meo> --inputs dist --output <new-directory>
```

Use `--sample database`, `--sample canvas` or `--sample widgets` for
one package. `--sample control` exercises review invalidation and
interrupted publication independently of all three providers. Add
`--sanitize` for POSIX GUI probes or `--desktop` for the brief external
presenters described below. Author tools stay outside the consumers.
Regenerate on provider, configuration, target or generator changes.

## From inspection to a scalar binding

Start with the `demo/unit` example in the offline guide. Use the installed
executable path in place of `<meo>`. Keep one small text file inside the
package containing a provider version such as `1.0`. The example writer
adds `adder/VERSION`. Update it when upgrading the provider, including a
binary-only upgrade. A version stamp records the author's assertion. Use
the separate package pin to verify actual libraries and provider inputs.

```text
python -B scripts/native_review.py --compiler <meo> --root demo/unit inspect adder/add.h report.json --provider-version-file adder/VERSION --symbols simple_add
```

Read the selected declarations and the original API documentation.
Create `decisions.json` and copy the exact `inspection` digest from
`report.json` into the field below. Each function needs a call contract,
one result and one decision per parameter in C order. Indices start at
zero. With `--symbols`, account for every named selection, including absent
names, types and macros. Without that option the scope is the scalar
candidate set. Use `{"exclude":"specific reason"}` for any selection
you are leaving out.

```json
{
  "schema": 1,
  "inspection": "replace with the inspection digest",
  "rules": {
    "local": {"errors": "none", "blocking": "never", "thread": "any"}
  },
  "functions": {
    "simple_add": {
      "call": {"use": "local"},
      "result": {"kind": "value"},
      "parameters": [{"kind": "value"}, {"kind": "value"}]
    }
  }
}
```

Run the review and read the expanded promises printed to the terminal
and stored under `contracts` in `approved.json`. Check them against the
provider before using the file for generation.

```text
python -B scripts/native_review.py --compiler <meo> --root demo/unit review report.json approved.json --decisions decisions.json
python -B scripts/native_review.py --compiler <meo> --root demo/unit generate adder/add.h fragment.meo --review approved.json
```

The `generate` command rechecks the inspection, decisions and expanded contracts.
It emits only reviewed scalar prototypes. A selected pointer or callback
binding blocks the scalar output unless explicitly excluded or assigned to a manual adapter.
Keep the prior fragment until the new review passes. Put the reviewed
fragment in a module and call through an explicit `unsafe` boundary.
Compile and test the package before shipping.

Older reviews with five free-text answers need a fresh inspection and
schema 1 decisions. Previously published source continues to build.
No tool can prove a provider obeys a declared promise or detect an
incorrect author classification from a pointer signature alone.

## Generate a package

Use `generate-package` for a **self-contained library** with an author-written
public API. The [created-project fixture](../../tests/harness/native_generation_tests.py)
shows the complete workflow. This example expects `example/VERSION`,
`example/vendor.h`, `example/provider.c`, `example/src/example/api.meo`
and this `example/meo.toml` under the review root.

```toml
[package]
name = "example"
kind = "library"

[native]
source = "bindings.h"
headers = ["bindings.h"]
units = ["bindings.c", "provider.c"]
```

Reserve `bindings.h`, `bindings.c` and `src/example/bindings.meo` for the
generator. The template becomes buildable in the published copy. The
driver uses the narrow header for native declarations and target validation.
The independent C unit includes the original vendor header. Keep provider
units and their dependencies inside the package. Existing `defines` and
`include_dirs` are supported. You may also use `libraries` with regular
package-local `.a` archives and `linked_symbols` for direct provider calls.
The review pins each archive. Build a separate provider archive when a
vendor source file needs to define feature macros before system headers.
The normal driver still checks the target and linked symbols. Dynamic
libraries, thin archives, package dependencies and runtime assets are
outside this generator's supported template.

For example, take a header with `static inline int double_it(int x)` and
a function-like macro `COMBINE(a,b)` returning C `int`. Run inspection
from the root containing `example`. Place the publication directory
outside the author package.

```text
python -B scripts/native_review.py --compiler <meo> --root . inspect example/vendor.h api.json --provider-version-file example/VERSION --symbols double_it COMBINE
```

Use the schema 1 document above with the new inspection digest, retain
the `local` rule and replace `functions` with the following object.

```json
{
  "double_it": {
    "name": "twice", "call": {"use": "local"},
    "result": {"kind": "value"}, "parameters": [{"kind": "value"}]
  },
  "COMBINE": {
    "name": "combine", "call": {"use": "local"},
    "macro": {"result": "int", "parameters": ["int", "int"]},
    "result": {"kind": "value"}, "parameters": [{"kind": "value"}, {"kind": "value"}]
  }
}
```

```text
python -B scripts/native_review.py --compiler <meo> --root . review api.json approved.json --decisions decisions.json
python -B scripts/native_review.py --compiler <meo> --root . generate-package example/vendor.h releases --review approved.json
```

Read `contracts.<symbol>.binding` in the preview. An eligible declaration
uses an explicit C name and a private Meo name, optionally supplied as
`name`. Fixed-arity integer macros and inline functions use wrappers.
The caller evaluates each argument once before entering the wrapper.
Clang checks the macro result type. No arbitrary C expressions or C flags
are accepted in a decision.

| Review outcome | Publication |
| --- | --- |
| Direct binding | Emit a private `extern "C"` declaration and matching C prototype. |
| Generated adapter | Also emit the checked wrapper in `bindings.c`. |
| Manual adapter | `{"manual":"specific reason"}` reserves the work for the author. The generator emits no declaration for this selection. |
| Rejection | An explicit `exclude` records an omission. An unsupported request without that decision blocks generation. |

An unresolved pointer graph or a variadic prototype fails contract
validation. Use an explicit exclusion or a separately maintained manual
adapter for that selection. Use [resource generation](#generate-resource-owners)
for supported owner groups and byte transforms. Keep native calls inside
`unsafe`, keep dependent owners alive and release them in order. For a fixed void notification, see
[bounded events](#generate-bounded-events).

Supported package contracts include the following forms.

- Named struct handles use opaque C tags and the existing `c_inout`,
  `c_owned`, `c_owned_out` and status-release annotations. Input borrows
  in this subset are non-null and mutable. The generator accepts the
  reviewed copying UTF-8 temporary described below.
- `{"kind":"constant","value":-1}` supplies a checked fixed C `int`.
  `{"kind":"omit-output","nullable":true}` supplies NULL for an optional
  borrowed `const char **` result slot. Both remove a caller argument.
  The SQLite example uses both to bound the input at the terminator
  and prevent a pointer into temporary text from escaping.
- `{"kind":"output","nullable":false,"commit":"zero"}` stages a writable
  C `int *` in the wrapper. Its status must be a C `int`. Choose `zero`,
  `nonzero` or `always` to decide when to replace the Meo `c_inout c_int`
  value. For a function with several successful C `int` statuses use,
  for example, `"errors":{"success":[100,101]}`. The author checks the
  returned status. It does not imply an ownership transfer.
- `{"kind":"tagged","tag":"kind","equals":1,"payload":"data","member":"code"}`
  reviews a by-value struct result with a named union payload. The tag
  and selected member must be C `int`. A matching tag writes the member to
  the appended output argument and returns 1. A mismatch returns 0 with
  the previous value intact. Target checks cover size, alignment and
  field offsets. Bitfields and anonymous members are excluded.

The tool validates a staged package through a temporary `meo create cli`
consumer and `meo build`. A validation-only reference to every selected
symbol catches missing definitions. Generation never runs the provider.
Read `releases/current.json` after success. The package is at
`releases/<image>/<module>`. Copy that directory into a clean consumer
and use an ordinary local package dependency. The sibling `bindings.json`
maps each outcome to the source, decision and applicable generated lines.
The prior image remains available for rollback. Failed validation leaves
the pointer and the author's files intact. Reinspect on tool, target or
provider changes. See the [SQLite verification record](../records/phase-15/generated-packages.md).

## Generate resource owners

Use the [review decisions](../../tests/harness/native_resources_tests.py)
and [provider](../../tests/fixtures/resources156/vendor.h) as a complete
example. The author JSON is consumed offline. These options do not change
`meo.toml` or add language syntax.

For a group of resources with fixed dependencies, add the following
`owner` object to the root factory decision, here `functions.open_root`.

```json
{
  "class": "Session",
  "fields": [
    {"name": "e_root", "factory": "open_root"},
    {"name": "e_branch", "factory": "open_leaf", "parent": "e_root"},
    {"name": "e_tip", "factory": "open_leaf", "parent": "e_branch"}
  ]
}
```

Each factory returns C `int` with a nonzero error and takes one owned
output (transfer `always` or `zero`), optional C `int` arguments and at
most one non-null borrowed mutable parent. The output decision names
the parent parameter by zero-based index. The field names its matching
earlier owner. A factory can be used more than once. This form requires
a typed void release. Review which failures can leave a non-null handle
before selecting a transfer predicate.

The generator writes a private class with `NativeResource` fields and
[`dependsOn`](../language/syntax.md#resource-dependencies). Its `acquire`
method takes the remaining scalar arguments in field and parameter order.
It returns zero on success, the original C status on failure,
`-2147483649` for a missing successful output or `-2147483650` if any
field is already open. A failed attempt unwinds newly acquired fields
in reverse order in `finally`. An already-open group stays intact.
Call `close()` explicitly or let Meo destroy the owner. The
[example caller](../../tests/fixtures/resources156/api.meo) also tests
scope exit after an exception.

For independent owners, the existing `take` decision emits `c_take_always`
or the matching `c_take_if_…` predicate on a typed handle. Call explicitly
with `transfer s_item`. A rejected transfer leaves the original owner
responsible. On acceptance only C may release the item. The generator
never moves a dependent field out of its owner.

## Stage a synchronous byte transform

For a function of the following shape, add `"byte_adapter": {"alignment": 4}`
to its decision. Extra trailing C `int` arguments are optional.

```c
int transform(const unsigned char *src, int n, unsigned char *dst,
              int capacity, int *written, int mode);
```

Use non-null, caller-owned `buffer` decisions with units `bytes`,
storage `scoped`, retention `borrow` and release `return`. Set direction
to `in` and `out` respectively. Set their capacities to `{"parameter":1}`
and `{"parameter":3}`. Mark `written` as a non-null `output` with
`commit` set to `zero`. The function reports errors on nonzero. Choose
1, 2, 4, 8 or 16 for the required address alignment in bytes.

```meo
Result_transform v_result = transform(s_src, 4, 1, s_dst, 4, 2, 0);
```

The first two numbers specify source offset and byte count. The next
pair specifies destination offset and writable capacity. Only the scoped
helper should call the private raw binding. It passes both actual buffer
sizes after argument evaluation. Meo rejects conflicting scoped aliases.
The C adapter checks ranges by subtraction, C integer limits, overlap and
alignment before provider entry. Even an empty range has a non-null
address and zero available bytes. The provider must respect both bounds.
Nothing may retain, free or return a borrowed address.

Read `v_status` first. Zero publishes exactly `v_written` bytes. A native
error preserves its original status. The adapter returns `-2147483649` on
invalid input, `-2147483650` on staging allocation failure and `-2147483651`
on a missing or impossible count. On failure the result count is zero
and the destination stays unchanged. The temporary stage is always freed.

## Generate private native helpers

Run this command **before inspection**. The generated header belongs
inside the package and is included by its independent C provider unit.
The ordinary review pins it as a transitive input. Regenerate it and
inspect again when the configuration changes.

```text
python -B scripts/native_review.py --compiler <meo> --root . generate-support resources/support.h --prefix ui --slots 64
```

Use one prefix and one translation unit per registry domain. The example
uses the `meo_ui_` prefix. Keep both structures zero-initialized, at a
stable address, inside a native owner. Serialize all access on that owner.
Never copy a live structure or send it across threads. The helpers reject
copies at different addresses. Only the session counter is atomic.

- **Dynamic children.** Choose 1 through 65,536 slots. Call `start`, then
  `track` with the native child and a nonzero package type ID. Keep the
  returned key. On failure the parent still owes cleanup. `lookup` checks
  domain, session, type, slot and generation. The [native deletion hook](../../tests/fixtures/resources156/registry.h)
  calls `deleted` synchronously before freeing or reusing storage, even
  with event delivery disabled. A full registry refuses new keys.
  Exhausted slots stay retired for the session. Session exhaustion blocks
  fresh sessions. `stop` retires all keys before parent destruction.
  Only the native parent destroys the children.
- **Retained copies.** Use `init` with allocator, disposer, install and
  detach functions. `replace` allocates and copies the supplied bytes
  before installation. A successful install ends access to the old bytes.
  Failure must leave the old address installed and retain no new address.
  `access` permits one synchronous native operation. During that operation,
  cancellation requests `close`. New access and replacement are refused.
  On return, detach ends all outstanding use before the copy is freed.
  Detach and disposal must be allocation-free and cannot fail. Keep the
  enclosing owner alive until the outer call returns. [Example hooks](../../tests/fixtures/resources156/storage.h)
  cover failed replacement, embedded zeros and cancellation.

The author supplies the library-specific hooks. An ordinary Meo borrow
always expires on return. Only an independently allocated native copy
can be retained. These helpers do not authorize a direct call passing
temporary memory to a retaining function. Asynchronous access remains
outside this contract.

## Generate bounded events

Use this desktop executable profile for notifications that can wait
until the owning task polls. Keep decisions requiring an immediate
answer in C. This profile assumes a provider with three ordinary C
functions. See the [example header](../../tests/fixtures/events157/vendor.h).

```c
struct Stream;
struct Notice { int slot, generation, code, value; const char *temporary; };
typedef void (*Notify)(void *, const struct Notice *);
struct Stream *listen_events(Notify receive, void *context);
void detach_events(struct Stream *stream, void (*done)(void *), void *context);
int current_object(struct Stream *stream, int slot, int generation);
```

Inspect all three names together. In the schema 1 decisions, use this
`functions` object. These are author-tool settings. A standalone
`callback` lifetime review does not select an event adapter.

```json
{
  "listen_events": {
    "events": {
      "name": "Feed", "handler": "receive",
      "stop": "detach_events", "validate": "current_object",
      "identity": ["slot", "generation"], "fields": ["code", "value"],
      "thread": "main", "posts": "any", "delivery": "queued",
      "capacity": 4, "coalesce": "none", "overflow": "reject-new",
      "failure": "null-quiescent", "release": "stop-then-ack"
    }
  },
  "detach_events": {"event_for": "listen_events"},
  "current_object": {"event_for": "listen_events"}
}
```

Run `review` and `generate-package` as above. The tool checks the
signatures, context and callback types, provider handle and selected
record fields. Select at least two identity fields including generation,
followed by at least one payload field. Each must be a distinct plain
C `int`. Field names and order come from the decision. The callback
copies only these fields. For example, `temporary` never enters the
queue. The provider must guarantee that the selected fields are
initialized and readable until its callback returns.

The package author writes a named Meo handler. The first parameter is
a token valid only during this dispatch. The remaining values follow
the identity and payload lists in order.

```meo
void receive(int64 v_turn, int64 v_slot, int64 v_generation,
             int64 v_code, int64 v_value) {
    if (v_code == 7) { unsafe { FeedCancel(v_turn); } }
}
```

Use the generated start, stop and dispatcher with a strong local
[`NativeCallback`](../language/syntax.md#retained-native-callbacks).
Keep it on the entry thread and owning task for the session. Use the
following pattern inside an `unsafe` block. The
[complete consumer](../../tests/fixtures/events157/api.meo) exercises
a throwing handler, a suspended handler and task cancellation.

```meo
NativeCallback s_feed = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (s_feed.isOpen()) {
    // Run the native operation, then poll once after it returns.
    if (FeedPending() == 1) { s_feed.dispatchAsync(); }
    s_feed.close();
}
```

- `FeedPending()` reads readiness without waiting. It returns 1 for a
  committed ticket, 0 for empty, -1 for wrong thread, reentry or an
  active handler and -2 for inactive delivery. Check it before each
  dispatch. Calling `dispatchAsync()` on an empty open callback waits.
  An accepted ticket can become stale, so a successful dispatch does
  not guarantee a handler ran. Only the generated dispatcher should
  consume tickets or use the private take and finish helpers.
- Every registration has four fixed snapshots. Admission order is FIFO.
  Each snapshot has a unique integer ticket in the existing four-slot
  runtime queue. There is no coalescing or overwrite. `FeedOverflow()`
  reports sticky bits for full or exhausted capacity (1) and a competing
  producer (2). Both reject the incoming event. Inspect the flags before
  closing. There is no retry loop or per-post allocation.
- Object deletion must invalidate the provider's identity immediately,
  independently of queue capacity. `current_object` must return exactly
  1 only for a live object belonging to the current registration with
  the expected generation and type. Registration, validation and detach
  run on the executable entry thread. The provider owns its deletion
  hook and registry. See [private native helpers](#generate-private-native-helpers).
- `FeedCancel(v_turn)` lets the current handler revoke delivery before
  it returns. The token is private to that invocation. Do not share it.
  A suspended handler keeps the dispatch turn. Reentry and overlapping
  turns are rejected. A throw consumes the current event. Close the
  callback owner to discard any remaining tickets and release its charge.
- A null start result promises all native access has ended. No stop or
  acknowledgement follows. Successful start permits immediate posts.
  Stop must revoke delivery and request unregistration without waiting
  or allocating. The provider calls `done(context)` exactly once after
  every post has returned and no future access is possible. It may call
  from a worker. The adapter waits for both stop and that final release
  before acknowledging the runtime. Missing acknowledgement prevents
  shutdown. Early acknowledgement violates the storage lifetime.
- One generated binding permits one active registration per executable,
  including the interval awaiting final acknowledgement. Other bindings
  have independent queues. There is no managed closure, event address
  or provider object pointer in a queued snapshot. The public C ABI and
  the integer callback contract are unchanged.

## Exercise an immediate-mode package

The [canvas example](../../tests/fixtures/nuklear158/api.meo) wraps a fixed
Nuklear v4.13.4 context. Start with the exact `nuklear.h` identified in
the [input record](../records/phase-15/baseline.md). The harness accepts
a local copy and performs no downloads. Use an installed Meo toolchain.

```text
python -B tests/harness/native_nuklear_tests.py --compiler <meo> --header <path-to-nuklear.h> --report <report.json>
```

The default run is headless. Add `--desktop` to display one frame while
the same Meo client holds its panel open. This needs Python with Tk on
Windows, a local true-color X11 display and libX11 on Linux, or AppKit
and system Clang on macOS. Add `--sanitize` on Linux or macOS to instrument
the separately compiled allocation probes. The test runs in a temporary
workspace and keeps the report if requested.

The [offline recipe](../../tests/fixtures/nuklear158/generate.py) selects
the vendor signatures, feature flags and arguments that point into the
panel. It emits narrow calls and feeds the resulting header through
`inspect`, `review` and `generate-package`. Only the implementation unit
includes the toolkit. The [Meo application](../../tests/fixtures/nuklear158/main.meo)
imports the resulting package and uses `Panel.frame`, `Panel.text` and
`Panel.writeFrame`. The package returns a copied string and publishes
RGB pixels after successful conversion. The demo accepts one pointer
snapshot and at most one Unicode scalar per frame. Its 16-byte editor
allows 15 bytes of text and rejects a scalar that would exceed that limit.

See the [verification record](../records/phase-15/nuklear.md) for native
ownership, what still requires manual work and the desktop test scope.

## Exercise a persistent object tree

The [widgets package](../../tests/fixtures/lvgl159/api.meo) uses a
host-local LVGL v9.6.1 archive, three child keys and a generated event
queue. Supply the original [pinned source tarball](../records/phase-15/baseline.md)
and an installed Meo compiler. The test harness never downloads code.

```text
python -B tests/harness/native_lvgl_tests.py --compiler <meo> --archive <lvgl.tar.gz> --report <report.json>
```

The offline author step checks the archive digest, builds the software
renderer with bundled Clang, and uses the bundled `llvm-ar.exe` on
Windows or `/usr/bin/ar` on POSIX. The [recipe](../../tests/fixtures/lvgl159/recipe.py)
checks signatures, generates the child registry, selects the copied
event fields and publishes the target-specific package. The
[client](../../tests/fixtures/lvgl159/main.meo) needs only the package
and installed toolchain. It supplies a Meo function for the counter.

The default test is headless. Use `--desktop` with the same prerequisites
as the [immediate-mode example](#exercise-an-immediate-mode-package).
The session stays open until the presenter acknowledges the frame.
On POSIX, `--sanitize` additionally rebuilds the vendor units with
system Clang for the instrumented probes. See the
[verification record](../records/phase-15/lvgl.md) for the ownership
contract and the limits of the tested backend.

## Choose where a callback gets its answer

Start with the provider's deadline and the lifetime of each argument.
A successful `NativeCallback` post means the queue accepted a ticket.
The handler runs later. Its result cannot decide how many bytes the
writer accepted or whether a visitor should stop.

- **The provider needs an answer now.** Use a fixed native rule or
  precompute a bounded input snapshot. For example, the LVGL input hook
  reads the last pointer state. Its flush hook acknowledges the buffer
  only after copying the last pixel. Neither hook waits for a Meo task.
- **Meo needs the data later.** Copy the validated fields before their
  borrow expires. Commit a complete result after success or use
  [bounded events](#generate-bounded-events) with explicit handling of
  full and closed queues. Never queue the address of a borrowed event.
- **Meo decides whether to continue.** Prefer a cursor or poll API.
  The [SQLite package](../../tests/fixtures/replies1510/api.meo) calls
  `sqlite3_step`, checks its status and copies one integer. Only then
  does it invoke the [client's predicate](../../tests/fixtures/replies1510/main.meo).
  Stopping at 5 leaves 7 unread. Returning or throwing releases the
  statement before its database. No callback enters Meo from C.

If an API requires arbitrary Meo code to run before C can return and none
of these approaches preserves its semantics, that operation is
[unsupported](../language/io-and-native.md#synchronous-callback-feasibility).
Do not block a callback waiting for dispatch or use a default answer
that changes the operation.

To compare the approaches offline, supply the pinned SQLite 3.55.0
amalgamation and an installed compiler. The second command needs a
local libcurl with file support. It reads a temporary file only.

```text
python -B tests/harness/native_reply_tests.py --compiler <meo> --sqlite <sqlite-amalgamation-3550000.zip> --report <report.json>
python -B tests/harness/native_curl_tests.py --compiler <meo> --require-real
```

The SQLite test uses Clang and `ar` on POSIX. Add `--sanitize` there to
instrument its runtime and native probes. See the
[callback review](../records/phase-15/replies.md) for the tested scope.

## Two identical signatures

For a C setter taking a label handle and `const char *`, these shared
rules assume that the label is borrowed for the call and the setter
copies the supplied bytes. Use them only after verifying those promises.

```json
{
  "label": {"kind": "borrow", "direction": "inout", "nullable": false, "owner": "caller"},
  "text": {
    "kind": "buffer", "direction": "in", "nullable": false, "units": "utf8",
    "capacity": "nul", "retention": "copy", "storage": "temporary",
    "owner": "caller", "release": "return"
  }
}
```

Place these entries in `rules`. The copying setter uses
`[{"use":"label"},{"use":"text"}]` as its parameters. The retaining
setter needs different storage. Its second parameter can explicitly
override the text rule as follows.

```json
{
  "use": "text",
  "reason": "the provider keeps this address while the label exists",
  "override": {
    "retention": "retain", "storage": "stable", "parent": 0,
    "release": "parent-close"
  }
}
```

The caller must keep the bytes stable until the parent closes and all
native access ends. Exclude this binding if the package cannot do that.
A [call-scoped string](../language/syntax.md) or a temporary buffer is
insufficient. The [LVGL test](../../tests/harness/native_author_tests.py)
restricts both setters to non-null text and omits the nullable refresh
operation. It inspects the real headers and runs an independent C control.

## Schema 1 decisions

Rules are named, non-recursive decision objects. Use `{"use":"name"}`
at a call, result or parameter. Changes require `override` and `reason`.
The preview identifies the rule, overridden fields, final values and source
location. Unknown fields, missing decisions, unused rules and duplicate
JSON keys fail review.

- **Call** requires `thread` (`any`, `owner` or `main`), `blocking`
  (`never` or `may-block`) and `errors`. Use `none` or a predicate
  on the exact C result. Boolean results allow `true` or `false`,
  integer results allow `zero` or `nonzero`, signed errors can use
  `negative`, and pointers allow `null` or `nonnull`. Transfers have
  their own predicate and may use `always`. A failure can still produce
  an owned output.
- **Slots** use `kind`. Use `void` for a void result and `value` for
  a scalar. Every pointer needs explicit boolean `nullable`. An unknown
  shape requires an exclusion or a separate adapter. The author is
  responsible for choosing a role for each pointer.
- **Borrow** uses `borrow` with `owner: "caller"` and `direction` of
  `in` or `inout` on input. The borrow ends at return. A borrowed result
  needs `owner: "parent"`, a `parent` index and `expiry` of `next-call`
  or `parent-close`. A parent must be a non-null borrowed input. Never
  release a borrowed result.
- **Buffer** uses `buffer` with the fields in the text rule above.
  Direction can be `in`, `out` or `inout`. Const data is input only.
  For `bytes` or `elements` give a positive `capacity` or
  `{"parameter":1}` naming an integer extent. UTF-8 uses `nul`.
  Call-scoped storage uses `scoped` and `release: "return"` with
  `borrow` or input-only `copy` retention. Only a copying non-null UTF-8
  `const char *` input permits `temporary`. Retention uses `retain`,
  `stable`, a parent and `parent-close`.
- **Acquisition** uses `owned` for a pointer result or double-pointer
  output. Give the name of the `release` function and an explicit
  `transfer` condition. A returned handle requires `nonnull`. An output
  slot may transfer conditionally or always. Specify `parent` for a
  dependent owner. Register eligible handles before error translation
  and retire dependents first.
- **Consumption** uses `take` for a non-null owned input with separate
  `transfer` and `release`. On a rejected transfer the original owner
  still owes cleanup. A release function must itself be selected, take
  one non-null `release` parameter matching the pointee and constness,
  and return void or C `int` with a nonzero error. A release consumes the
  handle once even on error. Check its thread restriction against every
  acquisition and transfer.
- **Callback** uses `callback` with `delivery: "queued"`, `thread`
  (`main`, `owner` or `foreign`) and `lifetime` (`call` or `registered`).
  The latter also needs a `parent` and `release: "unregister-and-drain"`.
  Only fixed void notifications are covered. Copy event data before
  native return. No managed callback may run directly on a foreign thread.

## Upgrades

Inspect the updated provider into a separate file and compare versions.

```text
python -B scripts/native_review.py --compiler <meo> --root demo/unit review-diff report.json updated.json
```

Compare inspections for input and declaration changes or two expanded
reviews for changed decisions. Changes to the target, provider version,
headers, manifest configuration, compiler, Clang or review tools invalidate
the inspection. Even an unchanged spelling can refer to a modified type
or macro, so the affected set conservatively includes the whole selection
when the inspection changes. A release decision change also flags its
dependent functions. Review the differences before updating the decisions'
inspection digest. Review IDs check consistency within a trusted checkout.
They provide no authentication of the people or libraries involved.
