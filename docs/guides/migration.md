# Migrating classes, records and package calls

> **Status:** current · **Authority:** usage guide · **Owner:** applications

Ordinary Meo `struct` declarations have been removed. Use a class for
application data with several fields. Keep a single value as its existing
type when that expresses the result, such as an integer count or a string.
Use `record` for a [channel message](../concurrency/channels.md#using-channels),
a C library export layout or an ordered reply text row. Use
`extern "C" struct` for header-backed [native types](../interop/README.md)
and opaque C tags.

## Choose who owns the result

A class has identity. A caller that needs a new result creates its owner
and passes a weak argument. A function that selects an existing child can
return a weak reference while its parent remains alive. Returning a weak
reference to a function-local owner leaves the caller with an expired reference.

Here a caller builds a bag, fills it and makes an independent copy.

```meo
// stdout: 1\n2
import std.console { print };

class Bag {
    List<int64> e_items;

    constructor() {
        this.e_items = new List<int64>();
    }

    void add(int64 v_item) {
        this?.e_items?.add(v_item);
    }
}

void fill(Bag w_result) {
    w_result?.add(1);
}

void main() {
    Bag s_original = new Bag();
    Bag w_original = s_original;
    fill(w_original);
    Bag s_copy = new Bag.copy(w_original) ?? new Bag();
    s_copy.add(2);
    print(s_original.e_items?.count() ?? 0);
    print(s_copy.e_items?.count() ?? 0);
}
```

The output is `1` followed by `2`. The copy owns its own list.
Weak observations inside a copy still refer to their original targets.
Use `noncopyable class` when copying a private identifier, registration
or other constructor-established state would violate an invariant.
Existing classes remain eligible under the usual rules until you opt out.
Adding this modifier to a public type can break callers that copy it,
derive from it and copy the subclass, or copy a container that embeds it.
See the [copy rules and eligibility limits](../memory/copying.md).
A strong binding stays with its original owner. To change the data in an
existing object, update fields or call a method.

| Previous use | Migration |
| --- | --- |
| Positional construction | Declare a constructor and call `new T(...)` in an owner slot. Initialize final value fields in every constructor. |
| By-value parameter or return | Keep a value result when possible. For multiple outputs pass a caller-owned class as a `w_` parameter. A Boolean can report whether a result is available. |
| Optional aggregate | Observe an existing object through `T w_item`. Test for null and access it with `?.`. The target can expire. |
| Nested aggregate | Use an `e_` child for ownership or a `w_` field for an observation. A `v_` field holds a value such as a string, number or enum. |
| Collection of records | `List<embed T>` owns entries added with `new T(...)`. `List<weak T>` observes existing objects. Read any needed fields before removing an owned entry. |
| Fieldwise equality or map key | Compare the relevant values explicitly. Use a stable value key for data equality or a managed identity key for object identity. |
| Positional switch pattern | Access named fields. Use a class type pattern where a runtime type test is needed. |
| Channel message | Use a `record` for fields that must travel together. Sending copies the message, including eligible embedded collections. |
| Task or isolate data | Capture an eligible value or channel endpoint. Send records through that endpoint. A record cannot itself be captured or returned as the task or isolate result. |

## Updating class methods and static calls

- Use `Calc.get()` for static calls. Remove `?? 0` when the declared result
  is already non-null. Keep it for nullable results.
- Assign each final field before every successful switch exit, including
  a conditional `break`. Move a read in a copy fallback after initialization.
- Move record receives out of methods, including status-only reads. A
  method may still pass its endpoint to this top-level helper.

```meo
record Row { int64 v_id; }

int64 read(Receiver<Row> v_rx) {
    ReceiveResult<Row> v_read = v_rx.tryReceive();
    if (v_read.status == ChannelStatus.Received) { return v_read.value.v_id; }
    return 0;
}
```

Here zero is the application's fallback. Use a nullable result if zero is
a valid ID that callers must distinguish from an empty channel. See the
[project cases](../../tests/language/semantic_rules.json) for complete callers.

## Identify the boundary before choosing a record

A `record` must be used directly or through a nested field by a channel
endpoint, C export or ordered reply text row. A local, parameter or helper
return is permitted for a record with such a use. A helper signature
alone does not qualify. Use `public record` when callers in other modules
need the type.

Records have public value fields (`v_`) and eligible embedded collections
(`e_`). There are no object references, even inside nested collections.
Records have no methods, custom constructors or generic parameters.
Put behavior in functions. The boundary further limits the legal fields.
For example, an [ordered reply text row](../interop/callbacks.md#ordered-reply-abi)
contains only non-null string fields. A [C export](../interop/c-export.md#c-library-exports)
uses the generated header and retains its existing field order and release rules.

Keep conversion in a top-level function. For example, a class can own a
list of entries while a channel transports rows. `apply` builds a new entry
for each received row. Later edits to either side stay local.

```meo
class Entry {
    int64 v_id;
    constructor(int64 v_id) { this.v_id = v_id; }
}
class Cache {
    List<embed Entry> e_entries;
    constructor() { this.e_entries = new List<embed Entry>(); }
}
record Row { int64 v_id; }

void apply(Cache w_cache, Row v_row) {
    w_cache?.e_entries?.add(new Entry(v_row.v_id));
}
Row read(Entry w_entry) { return Row(w_entry?.v_id ?? 0); }
```

The [complete CLI example](../../tests/language/records/struct_data_tests.py)
sends a `Row` through a channel before calling `apply`. A `List<Row>`
field in `Cache` would be invalid, as would `List<embed Entry>` in
`Row`. Keep `Row` out of class method signatures and bodies as well.
The [workbench](../../meow/applications/workbench/database.meo) follows the
same rule when a database reply updates the view.

### Measure the cost of each snapshot

The [note service](../../meow/applications/note_service/src/note_service/main.meo)
uses `readJob` to turn a completed request into a message. The
[notes package](../../meow/packages/notes/src/notes/api.meo) uses `perform`
to read a worker-local database and return a `Snapshot`. The
[workbench](../../meow/applications/workbench/database.meo) uses `apply` to
update a manager from that reply. These top-level functions keep the
database and UI objects on their respective sides of the channel.
A method can still return the scalar or string needed to build a message.

The [copy probe](../../tests/language/records/record_copy.py) keeps the original and
zero, one or four extra copies live together. It measures assignments
without a send or receive. Windows x64 and WSL Linux x64 produced the same measurements.

| Payload | Peak tracked bytes for 0 / 1 / 4 extra copies | Allocation attempts for 0 / 1 / 4 |
| --- | --- | --- |
| Notes `Snapshot` with two short strings | 728 / 783 / 948 | 4 / 6 / 12 |
| One map entry containing a list with one set and one tag | 1,856 / 2,944 / 6,208 | 17 / 26 / 53 |

These numbers depend on the payload and runtime. For a large collection,
build the message once from the fields the consumer needs. Each extra
record assignment recursively copies its owned contents.

## Standard package migration map

Rebuild callers with the matching compiler and standard packages. In the
table, each `s_` result is an existing strong local created with `new`.
Pass it last and read the fields after success. Keep it alive for the
whole operation, including any suspension.

| Package | Updated call and result |
| --- | --- |
| [filesystem](../../stdlib/filesystem/src/filesystem/api.meo) | `filesystem.info(path, s_info)` fills a `filesystem.FileInfo`. For one value use `exists(path)`, `kind(path)` or `size(path)`. |
| [address](../../stdlib/address/src/address/api.meo) | `parse(name, s_ip)` and `resolveAsync(name, family, ms, s_ip)` fill an `Ip`. `endpoint(name, port, s_endpoint)` fills an `Endpoint`. Read `v_text` and `v_family` directly alongside `v_port`. |
| [builder](../../stdlib/builder/src/builder/api.meo) and [text](../../stdlib/text/src/text/tokens.meo) | `scanLine(buffer, at, end, last, s_line)` and `scanWord(buffer, at, limit, s_token)` return a Boolean. On true, read `v_text` and `v_next` from `builder.Line` or `text.Token`. |
| [process](../../stdlib/process/src/process/api.meo) | Append a `Capture` to `capture` or a `TextCapture` to `captureText` after its byte limits. Both expose `v_status`, `v_stdoutBytes` and `v_stderrBytes` directly. `TextCapture` adds `v_text`. |
| [time](../stdlib/utilities.md#time) | Ticks, durations and Unix timestamps are `int64` milliseconds. Offsets are `int64` minutes. `addDays(s_date, days, s_result)` fills a `Date`. `atOffset(stamp, minutes, s_local)` fills a `DateTime` with direct date, clock and `v_offsetMinutes` fields. Use `timestamp(s_local)` to convert back. |
| [TOML](../../stdlib/toml/src/toml/api.meo) | `s_doc.calendarAt(path, s_calendar)` fills a `toml.Calendar`. |
| [HTTP](../stdlib/networking.md) | Append a `Url` to `parseUrl`, a `Request` to `parseHead` and a `Response` to `parseResponse`. `RequestReader.head(eof, s_request)` returns a Boolean. Pass the request weakly to `route` and `upgrade`. `Frames.receive` writes into the `http.Event` passed last. |
| [regular expressions](../stdlib/regex.md) | Pass a `regex.Span` to `find`, `group` and `named` and check the Boolean result. `Results.at` also fills a span. `measure` fills `regex.Stats`. `appendSpans` appends to a `List<embed regex.Span>`. Inspect `v_matched` for each group. |
| [logging](../../stdlib/log/src/log/api.meo) and [ZIP](../../stdlib/zip/src/zip/api.meo) | Pass a `List<embed log.Field>` to `Logger.write` or a `List<embed zip.Entry>` to `zip.store`. Add entries with `new log.Field(key, value, sensitive)` or `new zip.Entry(name, offset, length)`. |

## JSON nodes belong to the document

[Document](../../stdlib/json/src/json/api.meo) owns every node.
`root`, `child`, `at`, `first`, `next` and `requireField` return weak
observations. A missing child yields a null reference. An explicit JSON
null is a live node of kind `json.Kind.Null`. Keep the document alive
through all reads and store cursors in a `List<weak json.Node>` if needed.

```meo
// stdout: null\n42
import std.json;
import std.console { print };

void main() {
    json.Document s_doc = new json.Document("[null,42]", 64, 8, 4);
    json.Node w_root = s_doc.root();
    json.Node w_item = s_doc.first(w_root);
    while (w_item != null) {
        print(s_doc.value(w_item));
        w_item = s_doc.next(w_root, w_item);
    }
}
```

This prints `null` and `42`. The document checks the identity of a node
before reading it. Passing an expired, foreign or independently constructed
node to a live document raises `json.JsonError`. Save a copied string or
an encoded subtree if the data must outlive the document.

---

[Application guides](README.md) · [Documentation index](../README.md)
