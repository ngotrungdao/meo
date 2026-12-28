# Wave C — Standard library revision 59

> **Status:** current · **Authority:** package usage · **Owner:** standard library

The [line sorter](../../tests/fixtures/phase22/utility_c.meo) reads input.txt,
decodes UTF-8 lines, sorts them and emits JSON. Its limits are 4,096 buffered
bytes, 512 lines and 65,536 output bytes. Run the
[installed project harness](../../tests/harness/phase22c_tests.py)
with an installed compiler and its matching standard library.

## Value algorithms

```meo
import std.order;

int64 compare(string v_a, string v_b) { return v_a.compare(v_b); }

void main() {
    List<string> s_names = new List<string>();
    s_names.add("Zoe");
    s_names.add("Ana");
    order.sort(s_names, compare);
    int64 v_first = order.search(s_names, "Ana", compare);
}
```

[std.order](../../stdlib/order/src/order/values.meo) accepts value elements.
Use a consistent negative, zero or positive comparator. Avoid subtracting
arbitrary integers in the comparator because the difference can overflow.
Callbacks must leave participating lists unchanged. External side effects of
callbacks cannot be rolled back.

- sort takes one owned value snapshot and stably merges two lists of indices.
  Each pass swaps scratch storage. Comparisons
  complete before the original list is written. Storage is linear in list size.
- search requires the same ordering and returns the first equal index or
  -1. reverse operates in place.
- find returns the first matching index or -1. any and all stop as soon as
  they can decide. For an empty list any is false and all is true.
- transform appends converted values to a caller-owned list. Failure removes
  the appended suffix. The input count is captured before the first callback.

Embedded objects remain excluded. Sorting them by copying could change weak
identity. No implicit class copy or ownership transfer is introduced.

## Scoped byte transfers

[io.Buffer](../../stdlib/io/src/io/api.meo) owns a bounded queue. It never
retains a native buffer, file, process or socket. Its capacity counts payload
bytes. Revision 59 uses one uint8 per slot. The queue grows on demand
up to its limit and retains allocated capacity for reuse. A scoped weak
reference covers each byte loop. Metadata, caller buffers and transfer
scratch are additional. Use modest chunk sizes.

- writeAll copies a complete source range or rolls back its append. readExact
  checks both ranges before touching the destination or consuming bytes.
  copyTo stages an exact bounded transfer before consuming the source.
- readLine(false) waits for LF by returning null. It strips CR before LF and
  consumes bytes only after successful decoding. Empty lines yield an empty
  string. At EOF call readLine(true) until null. When the queue fills without
  a delimiter, the next refill raises StreamError. Include room for delimiters.
- readFile requests at most the smaller of free space and the requested
  chunk. Zero means EOF. Close the reader explicitly to observe close errors.
  writeFile writes at a byte offset and drains the queue using reported
  progress. It does not truncate a longer file. Use filesystem publication
  helpers when replacement must be atomic.
- [Pipe example](../../tests/fixtures/phase22/pipe_c.meo) uses the child's
  existing readiness and timeout API. readPipe selects stdout or stderr.
  A negative read means EOF and zero means no progress. writePipe consumes
  only bytes acknowledged by the child transport. For larger exchanges,
  service both output streams while feeding stdin to avoid blocking.
- [Socket example](../../tests/fixtures/phase22/sock_c.meo) keeps TcpStream
  and its native scratch buffer in strong locals. peek stages an outbound
  chunk and consume acknowledges the actual write count. After readAsync,
  writeAll copies the received range. Scoped parameters never cross a
  suspension. This example is compiled and checked only.

A transport can advance before a local allocation or write fails. A queue
rollback cannot rewind a pipe, file or socket. Abort or recover using the
application protocol. Avoid concurrent mutation of a queue during a transfer.
