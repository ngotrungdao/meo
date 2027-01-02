# Records and boundary data

> **Status:** current · **Authority:** language rules · **Owner:** language design

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Represent recoverable outcomes with concrete status and payload fields. Keep record declarations non-generic, preserve channel and C boundaries and check ordinary result status explicitly.

## Replacing ordinary structs

An ordinary `struct` declaration is a source error, including `public`
or generic declarations. The compiler reports the keyword even when no
code uses the declaration. Native records follow the
[scoped C pointer rules](../interop/native-types.md#scoped-pointers-to-c-structs).

### Boundary records

Use `record` for a concrete top-level function result, a channel message, a [C export](../interop/c-export.md#declaring-an-exported-c-layout)
or an [ordered reply text row](../interop/callbacks.md#ordered-synchronous-replies). A declaration
must participate in at least one of these uses. A nested record qualifies
through a field, collection member or supported C array. A typed
`Channel<T>`, `Sender<T>` or `Receiver<T>` supplies a channel use.
Add `public` before `record` for cross-module use.

```meo
record Item { final int64 idValue; string textValue2; }
record Envelope { Item itemValue; embed List<Item> itemsChild; }

Envelope payload(int64 idValue) {
    Item itemValue = Item(idValue, "original");
    Envelope rowValue = Envelope(itemValue, new List<Item>());
    rowValue.itemsChild?.add(itemValue);
    return rowValue;
}
```

The [complete example](../../tests/language/records/struct_data_tests.py) sends
`Envelope` through a channel and then clears the sender's list. The receiver
still reads the original entry. See [channel snapshots](../concurrency/channels.md#using-channels)
for the byte budget, cancellation and receive rules.

* A public value field holds a scalar, string, enum, flags or another record. An `embed` field owns a list, map or set.
  Check every element, key and value recursively. Nested collections use
  `embed`. Ordinary key and element restrictions still apply.
* No weak references, class instances, interface references, native
  pointers, callable handles or channel endpoints can occur anywhere in
  the data. In particular, both `List<weak Employee>` and
  `List<embed Employee>` are invalid. Use an employee ID or a nested
  record of the data to be copied.
* A default value uses the type defaults, including empty embedded slots.
  Positional construction supplies fields in declaration order. A `final`
  value field follows the same initialization rule and rejects later writes.
  Private fields, initializers, methods, custom constructors, static fields
  and generic record declarations are errors.
* Keep classes and records separate in both directions. Class fields,
  including private, static and weak collection fields, cannot contain a
  record at any depth. This includes nested records, map keys and set
  elements. A concrete record field is invalid even in an unused generic
  class. A typed channel endpoint holds a handle and stores no message.
  A receive result includes its payload. Receive a record in a top-level
  function even when checking only status or using a temporary result.
* Use a top-level function to read a record into an object or construct a
  message from an object. Methods and constructors cannot take, return or
  use records or collections of records. This also covers temporary values
  and field initializers. See the [conversion example](../guides/migration.md#identify-the-boundary-before-choosing-a-record).
* A [final record](variables.md#final-records-and-embedded-collections)
  protects its value fields. Its existing embedded list can still be mutated.
* Copying a record copies its owned collections. Records cannot be ordinary
  generic type arguments, closure captures or task or isolate results.
  A closure cannot retain a weak view of a collection of records either.
  Give a worker a typed endpoint and send the record through the channel.
* Each C boundary checks its own narrower representation and release rules.

### Migrating struct behavior

For a group of application fields use a class. Decide who owns it.
For a single number or text result, return that value directly.

```meo
// stdout: 1\n2
import std.console { print };

class Bag {
    embed List<int64> itemsChild;
    constructor() { this.itemsChild = new List<int64>(); }
}

class Holder {
    embed Bag bag;
    constructor() { this.bag = new Bag(); }
    void add() { this?.bag?.itemsChild?.add(1); }
}

void main() {
    own Holder h = new Holder();
    h.add();
    print(h.bag?.itemsChild?.count() ?? 0);
    h.bag?.itemsChild?.add(2);
    print(h.bag?.itemsChild?.count() ?? 0);
}
```

Both accesses reach the stored list and print 1 then 2. Replacing the
bag expires weak observations of the old child. Use
[explicit class copies](../memory/copying.md#class-copies) where independent state is needed.
A caller can create a destination and pass a weak observation for an
operation that updates several fields. See the
[migration guide](../guides/migration.md) for failure behavior,
collection keys and lifetimes.

## Generic structs

Use a [generic class](generics.md#generic-classes-with-embedded-and-weak-fields) with
explicit ownership for aggregate state. An unused generic struct fails at
its declaration. Type parameters constrained to values still work with
scalars, strings and eligible built-in or declared values. See
[generic class copying](../../examples/47_generic_structs/main.meo).

---

[Language reference](README.md) · [Documentation index](../README.md)
