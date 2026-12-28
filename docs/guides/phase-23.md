# Phase 23 usability decisions

> **Status:** current · **Authority:** implementation and prototype decisions · **Owner:** language implementation

The [literal reference](../language/syntax.md#literals) specifies the syntax
change. [Ownership](../language/ownership.md) still governs all examples.
Run the [project suite](../../tests/harness/phase23_tests.py) with
`--compiler` pointing to an installed Meo distribution. The lab requires
the host SQLite library. No network service is needed.

## 23.1–23.3 Implemented changes

```meo
final uint8 v_mask = 0b1010_0101;
void main() {
    uint64 v_id = 0XFFFF_FFFF_FFFF_FFFF;
    int64 v_min = -0x8000_0000_0000_0000;
    float64 v_distance = 1_234.5_0e-0_1;
}
```

The lexer supplies decimal magnitude text to existing type checks while
retaining source ranges. The formatter preserves spelling. The generated
VS Code grammar recognizes prefixed integers and separators.

Ownership errors now identify declaration lines for common local
reassignment, capture and weak-field mistakes. A weak handle can expire
when a scope ends or a child is replaced. Use optional access and handle
absence. Returning a class by value is rejected. For a result that must
survive the call, construct in the caller. A weak result needs a surviving
owner. A generic bound failure reports the supplied type, parameter,
requirement and use site. Conflicting arguments may need explicit conversion.
These diagnostics cover selected operations, not a whole-program lifetime
trace.

## 23.4 Collection results

[Value examples](../../tests/fixtures/phase23/values.meo) exercise split and
filter. The [lab](../../tests/fixtures/phase23/lab.meo) adds query rows.

| Pattern | When to use it | Failure behavior |
| --- | --- | --- |
| Caller-owned destination | Reuse storage or preserve a prefix | Validate first, remember the original count and remove only appended elements on failure |
| Constructor-owned result | Keep an independent snapshot with its own lifetime | Stage into an embedded list. Construction failure unwinds the owner |

For an aliasable append, capture the input count before appending and never
traverse the growing suffix. The filter tests alias both input and output.
For split and query, the source is a string or native result and cannot
alias the destination list. A failed query keeps earlier rows. These
patterns require no new return or transfer rule.

## 23.5 Resource composition prototype

The test package owns native handles through deterministic release functions
in [lab.h](../../tests/fixtures/phase23/lab.h). A one-slot pool holds an
embedded connection. Weak leases expire on replacement. One request may
be pending at a time. Cancel finishes it exactly once. Scope unwinding
drains pending work before release. Counters check starts, acknowledgements
and destruction. The HTTP request and response are fixed offline data.
This exercises lifetime transitions only. It does not establish networking,
concurrent callback safety, TLS or HTTP parser compliance.

The [SQLite probe](../../tests/fixtures/native_sqlite_lifetime.c) uses a real
in-memory connection. A progress callback interrupts a statement, unregisters
before its stack state expires and checks the result of finalization.
The connection is reused. The test also covers busy close, failed prepare
or execution paths in the native suites, copied results, and shutdown.
The SQLite handle stays inside the adapter. Only copied bytes cross the
query boundary.

## 23.6–23.7 Syntax evaluation

Collection literals and contextual `var` remain **proposals**.

- Start any future literal design with explicitly typed value collections.
  Evaluate each entry once from left to right, key before value. Reject a
  duplicate map key before evaluating its value. Stage under a fresh owner.
  On failure drop initialized entries, skip remaining expressions and leave
  the destination unchanged. Side effects already executed remain observable.
  Empty literals need a destination type. Defer weak and embedded elements.
  The fixture uses ordinary insertion and explicit duplicate checks today.
- An initialized local may look unambiguous, but an explicit width supplies
  important context. For example, an inferred integer would default to
  int64 and lose the range check provided by the uint8 mask above.
  Keep explicit declarations today. If adopted later, restrict inference
  to uniquely typed initializers, require the existing role prefix, preserve
  final value rules and reject bare null, ambiguous generic results and
  missing initializers. Keep fields and public signatures explicit.

## 23.8–23.9 Numeric capabilities

The generic reduction takes an explicit seed. Addition and multiplication
already work under the numeric constraint. Callers select the width and
identity. Ordering can continue to take typed comparators. No new type
constraint, arithmetic behavior or implicit conversion was introduced.

The matrix lab uses contiguous float32 cells. It validates positive dimensions,
checked byte products, allocation alignment and both axes. Row views store
a weak matrix reference and a row index. Each access rechecks lifetime and
bounds. Native calls borrow the storage only for that operation. The prototype
is deliberately limited to one scalar width and row-major storage. It
does not expose a public tensor package or a raw pointer to application code.

## 23.10 Reproduction and limits

The suite creates CLI projects, checks diagnostics through the CLI and
stdio LSP, tests failed-build rollback and compares debug and release output.
It builds the ABI v2 export fixture twice and compares generated headers
for equivalent decimal and hexadecimal definitions. This is a focused
compatibility check. The [roadmap](../roadmap.md#phase-23--language-usability-and-ownership)
records platform evidence and remaining limits.
