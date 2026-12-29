# Classes, abstract classes and inheritance

> **Status:** current · **Authority:** Phase 29 design decisions · **Owner:** language and compiler

These decisions guide [Phase 29](../roadmap.md#phase-29--classes-abstract-classes-and-inheritance).
The [regression project](../../tests/harness/phase29.py) exercises these rules through the CLI.

## Construction and ownership

Allow a concrete subclass to be constructed directly as a strong local,
an embedded field or a class element of a list, map or set declared with a
base class. The base may be abstract. This extends the static root rule to
other destinations. The declared class determines visible members. The
constructor, dynamic dispatch and cleanup use the concrete type. Keep
interfaces weak, generic arguments and mutable collections invariant,
and prohibit adoption of existing objects.

Evaluate arguments once, register unfinished objects before initializing
fields, and publish an embedded replacement only after success. A failed
replacement leaves the original untouched unless user code changed it.
Keep one control block and the existing derived-to-base cleanup path.

## Calls and initialization

Select class constructors and methods by argument count before dispatch.
Keep named labels part of the signature. Labels do not distinguish overloads.
A stored method reference that could designate several argument counts
is ambiguous. Use a wrapper that calls the intended overload explicitly.
Reject duplicate arities. A different inherited arity adds an overload.
At the same arity require explicit override of a virtual method and a
compatible contract. Resolve each base constructor independently and
check final fields for each constructor. Run value field initializers in
declaration order after base construction and before the remaining body.
Do not expose the unfinished receiver.

## Access

Private names belong to the declaring class. Preserve public and protected
name collision checks. Permit an override to expose a protected method
publicly and reject narrowed access. A derived class may access inherited
protected instance members on its own receiver and receivers typed as
that class or a descendant. A base or sibling receiver does not qualify.
Keep static access based on the declaring class and subclass context.

Inside a derived instance method, use `super?.method(...)` for a direct call
to a concrete base implementation. Keep the current weak receiver, skip
arguments on expiry and revalidate after argument evaluation. Reject
abstract targets, constructors and static contexts.

## Copy sources

The pre-change compiler printed 2 then 1 when a derived object whose
overridden method returned 2 was copied through a weak base view and
the same method was called on the copy. Reject silent loss of state.
Require the live source and copied embedded children to match their
declared destination type exactly. A mismatch raises
`InvalidCastException` at the copy site. Never invoke an expiry fallback
on mismatch or allocation failure. Only the absent branch evaluates
arguments to a fresh same-class constructor.

The review considered an inherited opt-out for identity-bearing classes.
The existing layout checks still exclude classes with native resources,
tasks and other fields that cannot be duplicated. A unique identifier in
an ordinary value field does not disable copying. Adding an author-controlled
`noncopyable class` modifier remains a separate syntax decision.

## Example

The [widget fixture](../../tests/fixtures/phase29.meo) combines an abstract
base class, a two-method interface and two concrete widgets. Each row owns
its widget. A weak interface view expires when the row is replaced.

```meo
List<embed Widget> s_rows = new List<embed Widget>();
s_rows.add(new Button(6));
Readable w_view = s_rows[0];
print(w_view?.read(2));
s_rows.replaceAt(0, new Label());
print(w_view == null);
```

The button's override calls the one-argument base implementation with
`super?.read(v_more)`. The base implementation calls `this?.read()`, which
still dispatches to the button. The two printed values are `19` and `true`.

## Verification

Run the [class suite](../../tests/harness/phase29.py) with a freshly built
compiler. The quick tier includes its project checks. The complete command
also exercises the compiler arena and runtime allocation ledgers.

```sh
python -B tests/harness/phase29.py --compiler dist/meo.exe
```

The project builds in release and debug modes. A module boundary separates
private fields of the same name. One call destroys its weak receiver while
evaluating an argument and must skip the base body. Rejected builds preserve
the previous executable. The native fixture expects six releases across one
successful construction, one failed replacement and one cancelled task,
each owning a base and derived resource.

The allocation probes retry after single and persistent failures. They check
zero final tracked allocations independently of the native release counts.
A passing sweep covers the exercised allocation points only.

### Desktop results

The revision 67 installation on each host passed the offline quick tier,
the final-value suite, six inheritance and dispatch fixtures, the existing
class-copy suite and 773 rejection cases. The new project also checked
13 invalid programs through both `meo check` and `meo build`.

| Host | Runtime allocation points | Compiler allocation points | Tracked bytes at exit | Native releases |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 223 | 164 | 0 | 6 of 6 |
| Ubuntu x64 through WSL | 223 | 164 | 0 | 6 of 6 |
| Experimental macOS arm64 | 223 | 164 | 0 | 6 of 6 |

Each allocation point was denied once and then persistently, for 446 runtime
and 328 compiler failure cases per host. The runtime probe peaked at 2,977
tracked bytes on each host. Linux also ran the existing copy cases with
AddressSanitizer and UndefinedBehaviorSanitizer. The Mac checks used a
temporary installation that was removed after verification.
