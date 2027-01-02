# Generate callbacks and review upgrades

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Retain native pointer nullability metadata and omission policies. They do not authorize optional Meo value storage. The earlier examples below describe the Phase 47 baseline.

## Generate private calls and child constructors

Use [reviewed_calls](../../scripts/native_bindings.py) in a local Python
author recipe. Supply a map of reviewed C prototypes for the selected
target and the names of all dependencies. Generate the private header
before inspecting and reviewing the public package surface. A source
package includes the header in the provider unit. A prebuilt package
compiles it into the target archive. Changes to author tools or native
inputs require a fresh inspection and review. Consumers still use the
normal package commands.

The [board recipe](../../tests/interop/providers/native_call_plan_tests.py) binds an
independent C provider. Its constructor follows this pattern.

```python
plan = reviewed_calls(SIGNATURES, SIGNATURES)
params = [("board", "struct Board *", "receiver"),
          ("width", "int64_t", "value"),
          ("label", "const char *", "copy")]
plan.construct("stagedItem", params, ("createItem", []), [
    ("set", "setWidth", ["child", ("narrow", "width")]),
    ("set", "copyText", ["child", "label", ("length", "label", "bytes", 8)]),
    ("adopt", "adopt", ["board", "child"]),
    ("set", "seal", ["child"]),
], ownership="independent", release="releaseItem", rollback="detach")
header = plan.render()
```

Each entry in `params` names a parameter, its C type and its role.
A constructor accepts one optional non-null receiver, scalar values
and text that the provider copies before returning. Its factory must
return a new child or a quiescent null. Use `ownership="parent"` when
the parent acquires the child during creation. With independent ownership,
provide a non-failing release. The `adopt` operation must transfer only
on nonzero C `int` success. A failed adoption leaves the child independent.
After adoption any further fallible step requires a non-failing rollback
hook taking the parent and child. It must undo the attachment and dispose
of the child exactly once. A void setter promises success. An `int` setter
promises nonzero on success. None may reenter Meo, suspend or expose
partially initialized state. Only the successful result may be published.

The [shared projection rules](../../scripts/native_calls.py) also apply to
`plan.wrapper`. A direct wrapper can forward a call-duration `borrow`, a
native `provider` reference whose lifetime the provider already manages,
or a `consume` parameter for a void destruction call. A returned pointer
requires a reviewed `borrow`, `owned` or `parent` lifetime. These are
private C adapter decisions. The Meo boundary still requires explicit
native contracts, `unsafe` and the usual strong or embedded owners.

| Reviewed input | Checks and meaning |
| --- | --- |
| Parameter name | Must exist and match the target type. Meo evaluates arguments once in source order before native resource use. |
| Integer, `flags`, `literal` or `choose` | Checked constants, named C constants, restricted ASCII text or one of two named constants selected by a zero or one input. |
| `field` or `address` | Select one named receiver member or an element of a fixed array. Check the target type, extent and index. The storage must remain valid for every provider use. |
| `capacity` | Byte size of a fixed array that fits a C `int`. |
| `length` | Byte count of a non-null NUL-terminated input under an explicit maximum. No implicit character-count conversion. |
| `narrow` | Checked integer conversion before construction. A failed conversion publishes no child. |
| `omit` | Null only for an explicitly nullable pointer position. |
| `function` | A reviewed native function with a matching callback type. No Meo callback or captured environment is inferred. |

Clang checks fixed prototypes against the configured headers. The author
must review the semantics of typedefs, constants and lifetimes. Distinct
pointer inputs must be disjoint. The adapter checks equal addresses
and rejects ambiguous repeated field selections. It cannot prove the
absence of partial overlap in arbitrary native storage. Private direct
wrappers treat invalid native preconditions as contract violations.
Validate recoverable input errors in the package before those calls.
Use the two GUI recipes for examples
of the boundary between generated calls and provider policy.

## Exercise an immediate-mode package

The [canvas example](../../meow/tests/integration/graphics/nuklear158/api.meo) wraps a fixed
Nuklear v4.13.4 context. Start with the exact `nuklear.h` identified in
the input record. The harness accepts
a local copy and performs no downloads. Use an installed Meo toolchain.

```text
python -B tests/interop/providers/native_nuklear_tests.py --compiler <meo> --header <path-to-nuklear.h> --report <report.json>
```

The default run is headless. Add `--desktop` to display one frame while
the same Meo client holds its panel open. This needs Python with Tk on
Windows, a local true-color X11 display and libX11 on Linux, or AppKit
and system Clang on macOS. Add `--sanitize` on Linux or macOS to instrument
the separately compiled allocation probes. The test runs in a temporary
workspace and keeps the report if requested.

The [offline recipe](../../meow/tests/integration/graphics/nuklear158/generate.py) selects
the vendor signatures, feature flags and arguments that point into the
panel. It emits narrow calls and feeds the resulting header through
`inspect`, `review` and `generate-package`. Only the implementation unit
includes the toolkit. The [Meo application](../../meow/tests/integration/graphics/nuklear158/main.meo)
imports the resulting package and uses `Panel.frame`, `Panel.text` and
`Panel.writeFrame`. The package returns a copied string and publishes
RGB pixels after successful conversion. The demo accepts one pointer
snapshot and at most one Unicode scalar per frame. Its 16-byte editor
allows 15 bytes of text and rejects a scalar that would exceed that limit.

See the verification record for native
ownership, what still requires manual work and the desktop test scope.

## Exercise a persistent object tree

The [widgets package](../../tests/interop/providers/lvgl159/api.meo) uses a
host-local LVGL v9.6.1 archive, three child keys and a generated event
queue. Supply the original pinned source tarball
and an installed Meo compiler. The test harness never downloads code.

```text
python -B tests/interop/providers/native_lvgl_tests.py --compiler <meo> --archive <lvgl.tar.gz> --report <report.json>
```

The offline author step checks the archive digest, builds the software
renderer with bundled Clang, and uses the bundled `llvm-ar.exe` on
Windows or `/usr/bin/ar` on POSIX. The [recipe](../../tests/interop/providers/lvgl159/recipe.py)
checks signatures, generates the child registry, selects the copied
event fields and publishes the target-specific package. The
[client](../../tests/interop/providers/lvgl159/main.meo) needs only the package
and installed toolchain. It supplies a Meo function for the counter.

The default test is headless. Use `--desktop` with the same prerequisites
as the [immediate-mode example](#exercise-an-immediate-mode-package).
The session stays open until the presenter acknowledges the frame.
On POSIX, `--sanitize` additionally rebuilds the vendor units with
system Clang for the instrumented probes. See the
verification record for the ownership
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
  [bounded events](binding-adapters.md#generate-bounded-events) with explicit handling of
  full and closed queues. Never queue the address of a borrowed event.
- **Meo decides whether to continue.** Prefer a cursor or poll API.
  The [SQLite package](../../tests/interop/replies/replies1510/api.meo) calls
  `sqlite3_step`, checks its status and copies one integer. Only then
  does it invoke the [client's predicate](../../tests/interop/replies/replies1510/main.meo).
  Stopping at 5 leaves 7 unread. Returning or throwing releases the
  statement before its database. No callback enters Meo from C.

- **The provider supplies several inputs or copied data.** Use an
  [ordered reply](#generate-an-ordered-synchronous-reply) if every
  lifetime fits the synchronous call.

- **Meo must supply a scalar during the call.** Use the
  [reviewed reply form](#generate-a-synchronous-scalar-reply) only
  when the provider can stop and release its state synchronously.

If an API requires arbitrary Meo code to run before C can return and none
of these approaches preserves its semantics, that operation is
[unsupported](callbacks.md).
Do not block a callback waiting for dispatch or use a default answer
that changes the operation.

To compare the approaches offline, supply the pinned SQLite 3.55.0
amalgamation and an installed compiler. The second command needs a
local libcurl with file support. It reads a temporary file only. The
third command compares handwritten and generated SQLite packages.

```text
python -B tests/interop/replies/native_reply_tests.py --compiler <meo> --sqlite <sqlite-amalgamation-3550000.zip> --report <report.json>
python -B tests/interop/providers/native_curl_tests.py --compiler <meo> --require-real
python -B tests/interop/providers/native_sync_tests.py --compiler <meo> --sqlite <sqlite-amalgamation-3550000.zip> --report <sync.json>
```

The SQLite test uses Clang and `ar` on POSIX. Add `--sanitize` there to
instrument its runtime and native probes. See the
callback review for the tested scope.

### Generate an ordered synchronous reply

For `"inputs":["borrow bytes"]` include this field in the reply object
only after confirming the [provider obligations](callbacks.md#ordered-reply-abi).

```json
{"borrow":{"access":"read","unit":"bytes","stable":true,"retain":false,"release":"after-dispatch"}}
```

The [project test](../../tests/interop/practical.py) shows the
typed header, handler and independent consumer. A writable byte pointer
or a different count type requires a corrected declaration or adapter.


Use a fixed C prototype for a named handler or a scoped closure. The provider
can compute its inputs independently. For example, this review matches
the [two-input comparator](../../tests/interop/replies/reply17/provider.h) whose
provider takes one seed and returns its own status.

```json
{
  "decide": {
    "reply": {
      "provider": ["int64"],
      "result": "int64",
      "inputs": ["int64", "int64"],
      "output": "bool",
      "lifetime": "call",
      "thread": "caller",
      "reentrant": false,
      "stop": 1,
      "cleanup": "before-return"
    }
  }
}
```

`provider` lists the native seeds or weak IDs. `inputs` describes one or
more logical handler parameters. Each C signature has 32 positions at most. Leave the
ticket, callback and output pointers out of both arrays. The author tool
checks every expanded C position against the [ordered ABI](callbacks.md#ordered-reply-abi).
Change the reviewed signature whenever a position or its meaning changes,
even when the C layout is identical. Reinspect changed headers and their
dependencies before publishing a replacement.

For a record, use the measured tag such as `"struct Box"`. The generator
declares `Bound_Box` with its nested dependencies in order. Include the
provider header before `bindings.h` in the package. Use a verified tagged
adapter for a type that cannot be identified by the generator. A
handwritten declaration can also use an explicit C typedef mapping.

Add the matching contract inside `reply` for each kind present. Omit
contracts for unused kinds. See [all example decisions](../../tests/interop/replies/native_ordered_reply_tests.py)
and the [Meo handlers](../../tests/interop/replies/reply17/main.meo).

| Slot spelling | Required review field and exact value |
| --- | --- |
| `copy string` | `"text": {"encoding":"UTF-8","unit":"bytes","limit":1048576,"input":"copy","output":"caller-buffer","capacity":"argument","retain":false,"release":"after-dispatch"}` |
| `copy List<int64>`, `copy Map<int64, int64>`, `copy Set<int64>` | `"snapshots": {"direction":"input","count":"per-array","order":"insertion","limit":1024,"duplicate":"reject","ownership":"copy","release":"after-dispatch"}` |
| `weak Item` | `"handles": {"owner":"caller","lifetime":"call","access":"weak-read","expired":"null","unknown":"stop","retain":false,"forward":false}` |

The [advanced decisions](../../tests/interop/replies/native_advanced_reply_tests.py)
match the [tested declarations](../../tests/interop/replies/reply18/main.meo).
Use `"limits":{"bytes":2048,"entries":1025}` inside `reply` to generate
`limits(2048, 1025)`. Match `text.limit` to the bytes and `snapshots.limit`
to the entries. Omit `limits` to preserve the original defaults.

Use the same snapshot fields for scalar collections, verified
`copy List<struct Point>`, `copy List<string>`, `copy List<weak Person>`
and `copy List<embed List<int64>>`. Include `text` for strings and `handles`
for IDs. Use snapshot direction `output` for a collection answer or `inout`
when both sides have collections. The private output remains independent
of every input. The handler takes a final weak destination and returns
a Boolean. Its success is distinct from the C entry status and provider
return. Review the [capacities and lifetime](callbacks.md#ordered-reply-abi)
before accepting a header.

For [lists of text records](../../tests/interop/replies/native_reply_text_tests.py),
set `inputs` to `["copy List<Label>"]` and add
`"text_records":{"Label":["title","detail"]}` inside `reply`.
Keep the `text` and `snapshots` contracts. The generator emits
`record Label` once with non-null string fields in that exact
order. Every use of the same name must agree. The C count is the total
number of UTF-8 views.
For two records the order is title, detail, title, detail. Review provider
field order manually because the C prototype cannot distinguish them.

For weak IDs, provide the class in the same Meo module and list the
matching type in `provider`. The native parameter is an opaque integer
for this call. Review the actual provider implementation for range
validity, stop handling, ownership, thread affinity and retention.
Header inspection cannot establish those promises. Keep borrowed
strings, live container storage, callbacks that outlive the call and
object-valued answers behind separately reviewed APIs.

### Generate a synchronous scalar reply

Inspect the provider header and verify its behavior. Use this entry in
`functions` for a predicate with a signed 64-bit input and Boolean answer.

```json
{
  "scalar_accept": {
    "reply": {
      "input": "int64",
      "output": "bool",
      "lifetime": "call",
      "thread": "caller",
      "reentrant": false,
      "stop": 1,
      "cleanup": "before-return"
    }
  }
}
```

The [C prototype](../../tests/interop/replies/scalar166a/scalar.h) must match
`_Bool scalar_accept(int64_t, int (*)(uint64_t, int64_t, _Bool *), uint64_t)`.
The generator emits a direct binding.

```meo
extern "C" bool scalar_accept(int64 seedValue, c_reply<int64, bool> policyValue);
```

Specify both `input` and `output` using the exact [Meo scalar names](callbacks.md#synchronous-scalar-replies). Use `uint32` for
arbitrary bits and `char4` only when the provider promises Unicode scalars.
Both appear as `uint32_t` in C. Header inspection alone cannot tell them
apart. Review rejects incompatible signedness, width, pointer depth,
qualifiers and callback signatures. A provider that uses another convention
still needs its own native adapter.

Status 0 commits the output, including `false`. On status 1, leave the
output unread, stop and release the native state before returning. Ensure
the callback stays on the original thread and cannot be retained or invoked
recursively. These promises require a review of the provider implementation.

#### Generate a synchronous integer reply

Reviews omitting both type fields still select `c_reply_int64`. They
remain pinned to `int64` in both positions.


The SQLite scalar function
needs the customer's first answer to calculate its second input. The
[provider](../../tests/interop/replies/sync166/provider.c) translates the
library's callback convention to this exact C prototype.

```c
int64_t query(int64_t, int (*)(uint64_t, int64_t, int64_t *), uint64_t);
```

Inspect that header, then supply this entry in the `functions` object
only after checking the provider implementation.

```json
{
  "query": {
    "reply": {
      "lifetime": "call",
      "thread": "caller",
      "reentrant": false,
      "stop": 1,
      "cleanup": "before-return"
    }
  }
}
```

This generates a private declaration matching the [handwritten project](../../tests/interop/replies/sync166/direct.meo). The compiler supplies
the callback and integer ticket. A handwritten native adapter is still
needed for a provider with a different ABI. Each invocation must end
before the next one begins. On status 0 consume the answer. On status 1
ignore the output, stop and complete cleanup before returning to Meo.
For example, the SQLite adapter aborts the query, finalizes the statement
and closes the private database even when the handler throws.

Review checks the exact prototype and requires all five promises. The
header alone cannot establish these lifetime and cleanup guarantees.
See [handler restrictions](callbacks.md#synchronous-scalar-replies)
before choosing this form. Never use it for deferred or foreign-thread
callbacks.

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
A [call-scoped string](../language/README.md) or a temporary buffer is
insufficient. The [LVGL test](../../tests/interop/bindings/native_author_tests.py)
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
meo-bind --root demo/unit review-diff report.json updated.json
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

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
