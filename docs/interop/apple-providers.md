# Objective-C and Swift providers

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Preserve native presence bits, transfer policies and platform ownership on every conversion. The earlier examples below describe the Phase 47 baseline.

## Objective-C behind a C interface

A Mac package author can keep Foundation code in a prebuilt arm64 dylib.
The [badge example](../../tests/platform/apple/objc152f/badge.meo) exposes
`snapshot(string labelValue, int64 valueData)`. It creates a native badge, sets
its number, copies it and closes the original before reading the copy.
The example accepts nonnegative values that fit a C `int`. A negative
result identifies a native error. Meo checks the conversion before the call.

For the example, run this in [the fixture directory](../../tests/platform/apple/objc152f)
on an arm64 Mac with Apple developer tools installed.

```sh
/usr/bin/clang -std=c17 -arch arm64 -mmacosx-version-min=11.0 \
  -fvisibility=hidden -DBADGE_BUILD -dynamiclib \
  -install_name @loader_path/libbadge.dylib badge.c apple.m \
  -fobjc-arc -fobjc-arc-exceptions -fblocks -framework Foundation \
  -o libbadge.dylib
```

Use this layout in the package. The author keeps the C and Objective-C
sources. The consumer receives the Meo wrapper and the native pair.

```text
badge/
  meo.toml
  badge.h
  libbadge.dylib
  src/badge/main.meo     (badge.meo)
```

```toml
[package]
name = "badge"
kind = "library"

[native]
headers = ["badge.h"]
libraries = ["libbadge.dylib"]
```

With a local dependency named `badge`, the application can use the wrapper
from its entry thread.

```meo
// requires: macOS SDK and local provider
module addapp;
import std.console { print };
import badge;

void main() {
    print(badge.snapshot("Meo", 7));
}
```

Place `libbadge.dylib` next to the executable before launch, including
the debug executable when applicable. The install name resolves relative
to the loading image. Check the dylib's exported C names and deployment
dependencies when preparing each release. Frameworks required only by the
dylib stay out of the application's manifest.

Each successful factory returns one owner. The [private C declarations](../../tests/platform/apple/objc152f/badge.h)
use synchronous borrows. The adapter copies the label before returning,
dispatches its own native block on the entry thread and revokes its event
ticket before releasing the payload. Only a number can survive close.
Handle errors and Objective-C exceptions inside the adapter. Never unwind
an exception through Meo or retain a managed pointer.

The verification record covers the
test-only counters and injected failures. These hooks belong to this
example. Omit them from a production adapter. Direct Objective-C calls,
background event delivery and a window loop are outside this example.

### Private typed dispatch trial

The [experimental package test](../../tests/platform/apple/native_objc_dispatch_tests.py)
uses the same `headers` and `libraries` settings. On macOS arm64 an
author can compile the [private dispatch library](../../scripts/objc/dispatch.m)
into the provider with hidden visibility, manual reference counting and
Objective-C exceptions enabled. The consumer sees the package's
[C interface](../../tests/platform/apple/objc152fb/trial.h) and
[Meo wrapper](../../tests/platform/apple/objc152fb/trial.meo). Only the author
needs the Objective-C sources. The sample includes test-only fault inputs.

The [dispatch interface](../../scripts/objc/dispatch.h) requires a reviewed
fixed scalar or void signature, a sealed receiver with stable methods and
main-thread use. Bind only package constants. Keep entries within the
native owner's lifetime and keep the provider loaded. Runtime encodings
cannot establish ownership, deployment availability or the absence of
variadic arguments. A match alone never authorizes a new selector.
The trial exposes only copied scalar results. See the verification record
for the six signatures, rejected cases and the two guarded calls.

### Generate reviewed Objective-C bindings

Use [native_review.py](../../scripts/native_review.py) on the author's
Mac. The two Objective-C commands are separate from C inspection and
generation. They require a trusted local input tree and a selected Apple
developer toolchain. The experimental profile targets macOS arm64 with a
deployment minimum of 11.0. No package build hook runs the generator.

Start with the [author configuration](../../tests/platform/apple/objc152fc/config.json).
`headers` lists the declaration headers in import order. `include_dirs`
lists package-local paths in search order and `defines` maps macro names
to integer values. `module` names the Meo library. Use `wrapper` for
the handwritten Meo module, `support` for its self-contained C declarations
and `implementation` for the author's Objective-C code. These paths
are relative to the review root. Keep the native implementation and its
dependencies under source control. The optional `control` file is for
portable testing. These settings belong to the author file, outside
`meo.toml`.

For the [sample](../../tests/platform/apple/objc152fc), run the inspection from
the repository root. Give each inspection a fresh output name.

```text
python -B scripts/native_review.py --compiler <meo> --root tests/platform/apple/objc152fc inspect-objc config.json draft.json
```

1. Save a copy of `draft.json` as `review.json`. Keep `inventory` intact.
   Locate each method by its `id` in `inventory.declarations`. Review the
   original source, expanded types, method family, attributes, receiver,
   lifetime, thread, error handling and target availability.
2. Set every decision's `action` to `bind` or `exclude` and supply a
   nonempty `reason`. A binding accepts the complete proposed `contract`.
   Exclude a method if its inputs, result or behavior need another
   contract. A method with blockers cannot be enabled through the file.
   Resolve conflicting declarations in the selected headers first.
3. The sample implements the six approved operations on `DemoButton`.
   Bind `+defaultValue`, `-value`, `-setValue:`, `-add:to:`,
   `-matchesNumber:` and `-scale:by:`. Exclude all other methods.
   Generated names include the class, `c` or `i` and every selector
   component. For example, `-add:to:` becomes `mb_DemoButton_i_add_to_`.
   Choose distinct `mb_` names in `binding` if normalized names collide.
   Keep the [Meo wrapper](../../tests/platform/apple/objc152fc/buttons.meo) in
   sync with the chosen names.

```text
python -B scripts/native_review.py --compiler <meo> --root tests/platform/apple/objc152fc generate-objc config.json releases --review review.json
```

The [generated calls](../../scripts/objc/bindings.py) use the private
dispatch trial above. For each scalar-only session class, supply an internal
`void *mb_borrow_ClassName(void *session)` function as in the
[sample provider](../../tests/platform/apple/objc152fc/button.m). It borrows
the exact live receiver from a package-owned session for one synchronous
call. Keep the matching acquisition and release private to the package.
Use a strong `NativeResource` in Meo, pass it only inside `unsafe` and
check `MbAnswer.statusValue` before reading the copied integer or floating
result. This scalar profile never returns a native object to Meo.

Read `releases/current.json` once and open the named `image`. Its
`author/` directory contains the generated Objective-C source, the
complete review and the mapping from generated lines to header spans.
Ship only the module directory, `buttons/` in this example. It contains
ordinary Meo sources, C headers, a native library and a package manifest.
Place the matching dylib beside each executable as in the badge example.
New generations leave earlier images intact. Keep an earlier image
until its consumers have switched. Reinspect and review changed inputs.

Windows and Linux can inspect freestanding headers with the bundled
Clang frontend. They require `--portable-control` for generation and
link the explicitly provided C control. Those results cannot validate
Apple dispatch. See the verification record
for platform coverage and failure cases.

### Review Objective-C object ownership

The optional `owners` entry in the [author JSON](../../tests/platform/apple/objc152fd/config.json)
enables typed owner generation. It leaves the package manifest unchanged.
For the [ticket example](../../tests/platform/apple/objc152fd/ticket.h), bind the
twelve `DemoTicket` methods and exclude the four `UnknownTicket` methods.
The same inspection, review and generation commands apply.

```json
{
  "owners": {
    "DemoTicket": {"release": "release", "snapshot": ["bytes", "length"]}
  }
}
```

For an ordinary object, select a sealed direct subclass of `NSObject`.
The generator checks the
declared method family, ownership attributes, explicit nullability, exact
receiver and target method encoding. It accepts same-class factories,
fresh allocation plus initialization, independent copies, explicit
retention and a class method taking one consumed object and returning
a C `int`. Object producers accept zero arguments or one `long` where
supported. Exclude uncertain ownership, weak results, custom releases,
unverified exceptions or lifetime rules and unreviewed signatures.

Prepare a closed [typed resource](native-resources.md#native-resource-ownership)
before calling a factory. A nonzero status leaves it closed. A successful
nullable factory can also leave it closed. Check both conditions.

```meo
unsafe {
    own NativeResource itemOwner = new NativeResource(null, mb_release_DemoTicket);
    own NativeResource aliasOwner = new NativeResource(null, mb_release_DemoTicket);
    if (mb_DemoTicket_c_newTicket_(7, itemOwner) == 0 && itemOwner.isOpen()) {
        if (mb_retain_DemoTicket_i_alias(itemOwner, aliasOwner) == 0 && aliasOwner.isOpen()) {
            itemOwner.close();
            MbAnswer resultValue = mb_DemoTicket_i_value(aliasOwner);
            if (resultValue.statusValue == 0) { print(resultValue.integerValue); }
        }
    }
}
```

- Each published handle owns one native obligation. Its typed release
  consumes that handle exactly once, including a reported close failure.
  The alias above shares identity. Use `mb_DemoTicket_i_copyTicket` for
  independent state. Review copy semantics even when the returned address
  differs. The generator rejects a copy that returns the original object.
- A reviewed `mb_retain_` operation retains a borrowed or autoreleased
  object inside the pool. Never use this for a weak reference. A fresh
  initializer consumes its allocated receiver even on nil, replacement
  or exception. Only its returned object can be published.
- `mb_DemoTicket_c_accept_(transfer itemOwner)` returns `-4294967296` on
  rejection before dispatch. The source stays open. After native entry
  the callee owns the obligation whatever the result. A normal return
  preserves the full C `int` value. `-4294967295` means a consumed
  exception. Both reserved values fit `int64` and lie outside C `int`.
- The optional `snapshot` pair requires a stable unsigned-long length
  followed by a borrowed byte pointer. Approve both selectors. Only
  the copy operation is exposed. Prepare an owner with `mb_free_bytes`
  and use `mb_byte_count` before making a [view](native-views.md#bounded-native-views).
  The writable copy preserves embedded zeros and outlives the pool.
  Never construct a byte view over an object handle.
- Review stable classes, main-thread calls and cleanup, ordinary
  nonthrowing retain, release and pool drainage, and consumption on all
  native exits. Native methods may not retain unowned arguments or call
  back into Meo. Break native strong cycles explicitly. Use
  [resource dependencies](native-resources.md#resource-dependencies) where one
  handle requires another to remain open. These are provider promises
  that header inspection alone cannot establish.

See the [Meo wrapper](../../tests/platform/apple/objc152fd/tokens.meo) and
ownership evidence.

### Bind an inherited method or native delegate

The [panel example](../../tests/platform/apple/objc152fe/config.json) adds two
optional entries to a reviewed owner in the author JSON. This example
shows the entry for one class.

```json
{
  "owners": {
    "StrongPanel": {
      "release": "release",
      "superclass": "PanelBase",
      "delegate": {
        "protocol": "MEOListener",
        "attach": "install:",
        "detach": "remove:",
        "retention": "retained",
        "reply": 42
      }
    }
  }
}
```

Select the [declaration header](../../tests/platform/apple/objc152fe/panel.h)
containing the superclass and sealed subclass. One reviewed superclass
between the subclass and `NSObject` is supported. Review each inherited
fixed-signature instance method on the subclass, including property
accessors. Exclude standalone base and protocol entries. The generated
calls borrow the subclass's existing typed owner. The runtime checks
the superclass relationship and both signatures, then dispatches to the
actual receiver. A subclass override can call its superclass as usual.

For delegates, declare one required `void` notification taking a `long`
and one optional zero-argument `int` reply. Write the protocol in the
literal form shown in the header. Unsupported protocol inheritance,
macros between declarations, uncertain optionality and mismatched
signatures stop generation. The generator checks the runtime protocol,
conformance and required implementation before registration. A numeric
`reply` supplies a native constant. Use `null` to omit the optional
selector. The provider must check availability before sending it.

The box owns the generated delegate. Specify `weak` for a non-owning
provider or `retained` for an additional provider reference released
during removal. Bind both registration methods. The class must provide
a fresh exclusive instance and permit a staged registration alongside
the old one. A failed attachment must leave the old one intact and
retain no access to the candidate. Each successful attachment can be
replaced by another call.

```meo
unsafe {
    own NativeResource panelOwner = new NativeResource(null, mb_release_StrongPanel);
    if (mb_StrongPanel_c_newWithValue_(7, panelOwner) == 0 && panelOwner.isOpen()) {
        if (mb_StrongPanel_i_install_(panelOwner) == 0) {
            MbAnswer answerValue = mb_StrongPanel_i_emit(panelOwner);
            if (answerValue.statusValue == 0) { print(answerValue.integerValue); }
        }
    }
}
```

Callbacks can start inside the attach method. The candidate stays
inactive until attachment succeeds and the previous delegate has been
revoked and removed. The active delegate stores a copied integer in
native memory. Inactive delegates ignore notifications and return zero
for an implemented reply. Removal is synchronous, nonthrowing and
allocation-free. Call `mb_StrongPanel_i_remove_` for early removal.
Closing or unwinding the resource removes any remaining registration.
Queued native work must hold its own reference until its last use and
release it even when delivery has been revoked.

Keep calls, notification delivery and cleanup on the entry thread.
These private delegates never enter Meo. Packages requiring background
delivery, synchronous Meo replies, or asynchronous removal need another
contract. See the delegate verification record.

### Bridge a reviewed block

Use the same inspection and generation commands with the
[notification fixture](../../tests/platform/apple/objc152ff/config.json).
The author's JSON describes class methods. Add a `blocks` entry for
each provider with the exact Objective-C selectors, including colons.

```json
{
  "blocks": {
    "Feed": {
      "reply:":   {"kind":"sync","response":42},
      "newOnce:": {"kind":"once","cancel":"invalidate","last_use":"final-copy-release"},
      "newFeed:": {"kind":"repeated","cancel":"invalidate","last_use":"final-copy-release"}
    }
  }
}
```

The supported signature is one non-null `int (^)(long)` block on a
sealed direct subclass of `NSObject`. A synchronous class method returns an `int` and must use
the block only during the call. Its reply is a reviewed native C integer
constant. For an escaping block, require a nullable `new` family result
with one owned provider reference and a private, parameterless `void`
disarm method. Check these promises in the implementation before
accepting the generated contract. The header alone cannot prove them.

The generator emits a start and stop pair for the existing executable
[NativeCallback contract](callbacks.md#retained-native-callbacks).
Keep both private. The [Meo wrapper](../../tests/platform/apple/objc152ff/notices.meo)
can use a noncapturing handler inside an unsafe boundary.

```meo
unsafe {
    own NativeCallback once = new NativeCallback(
        mb_Feed_c_newOnce_, mb_Feed_c_newOnce__stop, receiveValue);
    if (!once.isOpen() || !once.dispatchAsync()) { return -2; }
    once.close();
}
```

- Start, synchronous replies, disarm and provider release run on the
  entry thread. Keep the callback on its owning task. Never reenter the
  bridge during registration or disarm. A worker can post a copied
  integer. Only the owning task runs the handler.
- Each escaping user must own a block copy until its final invocation
  returns. Capture only native-owned state and the opaque runtime
  callback token. The four pending slots preserve order. Handle accepted
  (0), full (1) and closed (2) immediately. A one-shot operation spends
  its single attempt even if delivery fails.
- A failed start must synchronously abandon every copy and possible
  post. There is no stop or acknowledgement after failure. Successful
  starts may post during registration. Close revokes delivery first.
  Stop must disarm without waiting, allocating, throwing or needing a
  free queue slot. It drops the owned provider reference. Final capture
  destruction acknowledges last use once, even if the block never ran.
  An in-flight copy can delay acknowledgement after close.
- Reject APIs that need an immediate Meo reply, arbitrary captures,
  unchecked payloads, a throwing release or an unbounded last use.
  Never transfer a scoped byte pointer into asynchronous storage.

See the block and cancellation checks
and thread checks.

### Select Apple framework providers

The [desktop example](../../tests/platform/apple/objc152fh/config.json) adds
`"frameworks":["AppKit","Metal"]` to the author's configuration.
Foundation is linked by default. Only those two optional names are
accepted, once each. The author builds the library on macOS arm64.
Ship only the generated Meo package, C headers and library. Consumers
use the ordinary package path. The provider still needs the relevant
system frameworks, hardware and session on the target Mac.

The framework checks use
handwritten native code for multi-step UI and GPU work. The [ordinary example](../../tests/platform/apple/objc152fi/ordinary.meo)
uses generated entry points for all eleven reviewed operations.
A nullable byte input is a presence flag and a copied byte valid
only during the call. For a reviewed borrowed result the adapter tests
for nil or identity with the receiver before its pool drains. It
rejects a distinct object. Neither case exposes an unowned pointer.
Review the verification and rollback record
before publishing an update.

## Swift through a C provider

The [Meter example](../../tests/platform/apple/swift152g) uses the Apple Swift
compiler on the author's Mac. The author emits private `@c` declarations
and a Clang header. A small [C facade](../../tests/platform/apple/swift152g/bridge.c)
includes that generated header and the reviewed header. A symbol list
limits the library to four C names. The Swift object, Swift symbol
names, throwing functions and ARC operations stay private.

| Public C entry | Contract |
| --- | --- |
| `meter_open` | Return one retained opaque owner or null. A failed initialization publishes nothing |
| `meter_write` | Synchronously borrow both owner and output. Supply the actual writable byte capacity. Return UTF-8 byte count, including any embedded NUL, without appending a terminator. Failure returns a negative result and preserves the output |
| `meter_take` | The only rejection code is -4, which leaves the owner open. Success consumes and releases exactly one retained reference |
| `meter_close` | Release the remaining reference on the entry thread. Meo handles repeated close of its wrapper |

The Meo package uses an incomplete external struct, `c_owned`,
`c_inout`, `nativebuffer`, `c_take_if_ne(-4)` and explicit `transfer`.
The [wrapper](../../tests/platform/apple/swift152g/meter.meo) tests the transfer
status and owner state before reusing a handle. Keep the status contract
exact. Any additional failure code would require review of the transfer
predicate. A non-owning Swift back reference prevents a cycle. Bytes
belong to the caller and stay valid after the Swift object is released.
A Meo view into the output expires on a size-changing resize.

Use [the author build](../../tests/interop/projects/native_desktop_tests.py) with
Apple Swift 6.4.2 and the macOS SDK. Target arm64, set a relative
`@loader_path/libbindings.dylib` identity and check the Swift runtime
dependencies before publishing. Deliver `meo.toml`, the two Meo sources,
the public `bindings.h` and the dylib as one package. Keep the generated
Swift header, Swift and C sources, object files and audit build at the
author. A consumer needs compatible system Swift libraries and the
installed Meo toolchain. The test builds with an empty tool PATH.
A missing runtime must be repaired on the target, or the author must
supply a provider built for that system. No direct Swift ABI is exposed.

## Window provider lifecycle

The [widget package](../../tests/platform/apple/window152h) uses the same
Objective-C author review for an AppKit window, a software control and
a Meo resource owner. Construct the owner on the entry thread. Draw
synchronously. Poll one copied integer at a time after native dispatch.
The provider handles immediate UI actions itself and admits at most
four pending values. A full queue preserves earlier values and reports
overflow after draining. Closing revokes the current identity, clears
queued work and detaches the observer and target. Drawing cannot
reenter polling. A cancellation during drawing defers detach until
the native drawing frame exits.

Use the candidate record to
distinguish software, offscreen and focused checks. The desktop test
opens visible windows in the active session and injects an action and
a key event within the application. It needs an unlocked test Mac.
A locked or unavailable session leaves that check open. The sample
does not implement a general desktop event loop.

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
