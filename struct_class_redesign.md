# Meo struct and class redesign

> **Status** · Option A implemented for standard library revision 69.
> The [data-only milestone](#completed-milestone-data-only-structs) records
> the earlier design and its own verification results.

## Removing ordinary structs (Option A)

Use classes for all user-defined aggregates that hold application state.
An employee, a coordinate and a parser result all follow the same rules for
construction, identity and ownership. Remove ordinary `struct`, `public struct`
and generic struct declarations. Keep the existing built-in value types,
enums, flags, exceptions, callable aliases, interfaces and native C records.

The motivation is the [class and struct boundary](docs/language/syntax.md#struct-values).
In the previous design, `this?.v_bag.e_items?.add(1)` could mutate a temporary copy while
`s_holder.v_bag.e_items?.add(1)` changed the stored list. Under Option A,
`Holder` owns a `Bag e_bag` and `Bag` owns a list. Both paths observe the
same live list. A weak receiver can still expire.

**Migration order matters.** Port the library, binding tools, generated
packages and their consumers while the compiler accepts both existing
classes and structs. Reject ordinary struct declarations only after those
builds pass and the public compatibility decisions below are settled.

### Target ownership rules

| Use | Rule after migration |
| --- | --- |
| Scalars, strings, enums, flags and their supported nullable forms | Keep `v_`, value returns, copying and `final` rules. |
| Local object | Construct a fresh `s_` owner with `new`. An existing object may be observed through `w_`. |
| Class instance field | Use `e_` to own a child or `w_` to observe one. Keep `s_` restricted to eligible roots, including the existing static exception. |
| Former nested record | Initialize a required child in the constructor. An empty embedded slot starts at `null`. Replacing a child expires observations of the displaced object. |
| Object parameter or result | Pass a weak observation. A returned `weak T` needs a surviving owner to remain useful. Never return a local owner as a way to transfer ownership. |
| Independent duplicate | Use [explicit class copying](docs/language/class-copy-and-field-prefixes.md) where eligible. Weak fields keep their original targets. Review uniqueness and registration invariants before using a constructor-bypassing copy. |
| Object in a collection | Choose `List<embed Employee>` for ownership or `List<weak Employee>` for observation. Make the same choice separately for map keys, map values and set elements. |
| Equality and keys | Use a stable value key or explicit comparison when field equality matters. Weak and embedded object keys use identity. |
| Generic code | Keep `T : value` for eligible values. Use object constraints and explicit ownership for classes. Review uses of `unmanaged`, `hashable` and `message` individually. |

Keep class visibility, inheritance, constructor restrictions, weak
revalidation, deterministic cleanup and the current prohibition on managed
ownership transfer. This plan introduces no new return syntax, hidden copy,
automatic promotion, general-purpose record replacement or implicit boxing.

### Caller-owned results

For an operation that formerly returned a record, first consider returning a
single existing value. When several fields belong together, the caller can
create a destination and pass a weak observation to the function. This
example uses existing Meo syntax.

```meo
module records;
import std.console { print };

class Point {
    int64 v_x;
    int64 v_y;
}

bool offset(Point w_result, int64 v_x, int64 v_y, int64 v_delta) {
    if (w_result == null) { return false; }
    int64 v_nextX = v_x + v_delta;
    int64 v_nextY = v_y + v_delta;
    w_result?.v_x = v_nextX;
    w_result?.v_y = v_nextY;
    return true;
}

void main() {
    Point s_result = new Point();
    Point w_result = s_result;
    if (offset(w_result, 10, 20, 5)) {
        print(s_result.v_x);
        print(s_result.v_y);
    }
}
```

The output is `15` and `25`. The caller keeps the owner alive. Both checked
additions finish before the first write. Here `false` means an absent
destination. An ordinary weak parameter gives no general guarantee of
successful output or atomic multi-field publication. For each migrated API,
define missing-result, expiry, aliasing and failure behavior. Preserve the old
result if preparation fails. For fallible managed updates, stage the whole
replacement before publishing it. Revalidate after any invalidating call or
suspension. Prefer direct construction for required immutable fields.

### Migration inventory

The planning scan counted ordinary declarations starting a line in tracked
`.meo` files. It excludes native declarations, inline declarations and
programs embedded in other languages. These counts are starting points.

| Area | Declarations | Files | First concern |
| --- | ---: | ---: | --- |
| [Standard library](stdlib) | 45 | 23 | 24 public types, 14 packages affected |
| [Additional packages](packages) | 29 | 6 | All 29 declarations are public |
| [Binding author](tools/bind/meo) | 21 | 16 | The tool also generates ordinary declarations |
| [Applications](applications) | 3 | 2 | Includes messages sent across isolates |
| [Examples](examples) | 17 | 15 | Includes generic values, nullable containers and patterns |
| [Tests](tests) | 196 | 145 | Includes intentional rejections and positive programs |

### Compatibility decisions

The selected design uses a single [`record` declaration](docs/language/syntax.md#boundary-records)
for typed channel snapshots, C export layouts and ordered reply text rows.
It supersedes the proposed `export "C" struct` spelling. Records have
public `v_` fields and eligible `e_` collections. No class instance, weak
reference or native pointer may occur anywhere in a record, including
nested list elements, map keys and values, or set elements. A record has
to participate in one of these boundaries, directly or transitively.
Top-level functions can construct, accept and return these values. Class
fields, method and constructor signatures and bodies exclude records and
collections of records. The field rule also applies to unused generic
classes and closure captures, including weak views of collections.
Generic type arguments and task or isolate results exclude records.
Use a top-level function to copy the relevant data between a message and
an object. The workbench and note service follow this convention.

1. **C exports and callback layouts.** Keep [imported C records](docs/language/syntax.md#scoped-pointers-to-c-structs)
   under `extern "C" struct`. [Library exports](docs/language/syntax.md#c-library-exports)
   and [ordered replies](docs/language/io-and-native.md#ordered-reply-abi)
   continue using their respective layout, lifetime, validation and
   release contracts. A channel-compatible record can still fail an ABI check.
2. **Channels, isolates and tasks.** [Notes](packages/notes/src/notes/api.meo)
   uses `Command` and `Snapshot`. [The note service](applications/note_service/src/note_service/main.meo)
   uses `Job` and `Result`. The typed protocols, queue capacities and byte
   budgets are unchanged. Workers capture endpoint tokens. Sending copies
   a snapshot, including the contents of owned collections.
3. **Public API migration.** Use standard package revision 69 with
   [caller-owned results, scalar returns and owner-backed views](docs/guides/class-migration.md).
   Keep older clients paired with the revision 68 compiler and library
   until their source has been migrated.

### Implementation sequence

1. **Establish the baseline.** Inventory inline declarations, template
   strings, C and Python probes, JSON fixtures, generated source, editor
   snippets and documentation. Track each producer and consumer, including
   references in files with no declarations. Capture executable outputs, first errors,
   C client fixtures, allocation counts, peak memory and representative
   timings for regex, JSON, numerical and UI workloads. Keep a known-good
   compiler and installed packages for comparison and rollback.
2. **Prove the class replacements.** Add project tests using
   [the CLI harness pattern](tests/harness/driver_commands_tests.py).
   Create, check, build and run the example above and the class-only
   `Holder → Bag → List` case. Require counts `1` then `2` after method and
   direct additions. Check caller-owned results, weak expiry, skipped
   updates, replacement failure and cleanup. Cover the known generated-C
   failure when a copied subclass declares its own embedded child or list
   before relying on those copies. Keep unrelated class redesigns separate.
3. **Port the standard library in dependency order.** Start with
   [stream decoding](stdlib/native/src/native/native.meo) and
   [text tokens](stdlib/text/src/text/tokens.meo). Migrate the remaining
   packages and callers together. Preserve [date arithmetic](stdlib/time/src/time/api.meo)
   and failure behavior. Keep [JSON node](stdlib/json/src/json/api.meo)
   document identity, index validation and expiry. Replace structural
   duplicate detection with equivalent value keys. For the [regex matcher](stdlib/regex/src/regex/matcher.meo),
   benchmark bounded scalar storage before allocating an object per entry.
   Reconcile the compiler revision, manifests, provider index and default
   bindings. Regenerate from readable sources with `python scripts/embed_basic.py`
   and check `python scripts/sync_toml.py --check`.
4. **Port the tools and native boundaries.** Implement the agreed export and
   reply strategy. Update the [Meo binding generator](tools/bind/meo/src/bindtool/render.meo)
   and [Python reference](scripts/native_bindings.py) together. Retain the
   [native record path](tools/bind/meo/src/bindtool/record_policy.meo).
   Rebuild [meo-bind](scripts/build_bind.py) offline against the migrated
   library. Generate and compile a real package. Exercise existing C and C++
   consumers, layout checks, copyback, token release and failure rollback.
5. **Migrate remaining callers.** Update packages, applications, examples,
   tests and generated projects. Exercise [workbench](applications/workbench/database.meo)
   and the note service with the agreed channel protocol. Replace positional
   construction, record patterns, implicit copies, `T?` results and structural
   keys according to intent. Recheck closures and static lifetime. For
   snapshots, distinguish independent state from a weak view. Each changed
   positive test must retain a behavioral assertion or have an explicit
   replacement. Verify a clean build with the current grammar before removal.
6. **Remove ordinary declarations and operations.** In the
   [parser](compiler/src/frontend/parser.c), reject ordinary, exported and
   unused generic declarations at the source keyword with a migration hint.
   Keep `extern "C" struct` working. Remove obsolete ordinary generic
   inference, fieldwise construction, patterns, equality, hashing, copy,
   cleanup and lowering paths. Retain the operations needed for boundary
   records and compiler-defined value types. Audit [shared type metadata](compiler/src/core/compiler_internal.h),
   [capability checks](compiler/src/sema/sema_capabilities.c) and
   [C helpers](compiler/src/codegen/c/emit_c_struct.c) by use. Preserve
   enums, flags, exceptions, callable aliases, channel endpoints, native
   records, class copy helpers, debug type tags and the public compiler API.
   Never silently reinterpret a declaration as a class.
7. **Update the developer experience.** Align `check`, `build`, `run`,
   direct compilation and LSP diagnostics. Remove ordinary struct suggestions
   and examples from completion, hover, snippets and tutorials. Keep native
   records and class field inspection working. Update the
   [specification](docs/language/specification.md), [syntax](docs/language/syntax.md),
   [ownership rules](docs/language/ownership.md), [capability tables](docs/language/type-capabilities.md),
   architecture, migration guide, [test inventory](tests/test_inventory.json)
   and [roadmap](docs/roadmap.md). Preserve historical evidence.
8. **Verify a clean distribution.** Build the compiler, installed packages,
   binding author and downstream projects from the same revision after
   removal. Run the verification below. Publish only a matching set. On
   failure retain the last good executable, library and distribution.

### Acceptance checks for Option A

Use the [installation](docs/guides/installation.md) and [verification](docs/guides/verification.md)
guides. Run Windows x64 first, then Linux x64 through WSL. Serialize compilation,
retain locking and the Windows guard, and stop on an alarm. Start with the
quick tier on each host. Use the matching Linux compiler and Clang paths in WSL.

```powershell
python tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python tests/harness/final_tests.py --compiler dist/meo.exe
python tests/harness/phase20_tests.py --compiler dist/meo.exe
python tests/harness/class_copy.py --compiler dist/meo.exe --save "$env:TEMP\meo-class-copy"
python -B tests/harness/check_architecture.py
python scripts/distribution.py --verify dist --source-root .
python scripts/check_docs.py
```

- [x] All public API replacements and native compatibility decisions are recorded.
- [x] No positive program, installed package, tool or generated example depends
  on ordinary structs. A clean rebuild needs no previous Meo binary.
- [x] Real CLI projects cover both successful migrations and rejected old
  syntax, with correct paths, spans, exit status and unchanged prior outputs.
- [x] Copy, expiry, exceptions, cancellation and allocation failure tests finish
  with zero live tracked allocations. Compare measured costs with the baseline.
- [x] Native records, C and C++ clients, reply providers, test discovery, LSP,
  debugger, channels, tasks and isolates pass applicable regression suites.
- [x] Record passed, failed, skipped and unsupported checks per host. Exclude
  stress, live TCP and the 10.10 rerun unless specifically requested.

### Option A verification results

| Host | Passed |
| --- | --- |
| Windows x64 | Clean staged build of the compiler, revision 69 packages and offline binding author. All 24 quick entries, final values, class copies, 15 installed-package projects, 19 migrated examples, C and C++ consumers, ordered text replies, debugger view, evaluation, ownership and task pages. The five data applications passed release, debug and rollback checks. |
| Linux x64 through WSL | Clean compiler and binding author build, bundled toolchain with an empty search path, quick and final-value suites, class copies, the same 15 projects, 19 examples and five data applications, C and C++ consumers, ordered text replies and the four debugger suites. The rejection suite passed 773 cases. The generic matrix accepted 622 and rejected 1,273. |

Windows compared the binding author against its reference in release mode,
including errors, output bytes, rollback, retries and a zero final allocation
ledger. With ownership validation at every statement the approved owner
report exceeded the initial 120-second deadline. The harness keeps this
validation enabled by default and allows 600 seconds per replay. The
targeted 49,349-byte replay passed in 129.03 seconds with full validation.
The output matched all 7,561 reference bytes. The ledger counted 85,421
allocation attempts and ended at zero. The remaining binding comparisons
ran with the release ledger. The whole instrumented comparison suite was
not repeated under the longer deadline.

The [ownership index](docs/architecture/runtime.md#ownership-validation)
test kept 257 objects and their weak keys live together and ended with
zero tracked bytes on both hosts.

**Coverage limits.** The database workbench used a dummy display. Live
TCP, stress tests and the 10.10 rerun were excluded. macOS, mobile hosts
and an interactive editor installation were outside this run. Linux
AddressSanitizer warned about partial support for `makecontext` and
`swapcontext` on coroutine paths. Those tests passed and their allocation
ledgers ended at zero.

The [project suite](tests/harness/struct_data_tests.py) checks caller-owned
results, class mutation through a weak receiver, derived class copies and
typed channel snapshots. The same projects exercise `check`, `build`,
`run` and debug execution. All 63 invalid programs retained the previous
executable on both hosts. The compiler cleanup probe recovered after
154 injected failures on Windows and 153 on Linux. The runtime recorded the following Windows x64
measurements with validation enabled.

| Case | Allocation attempts | Peak tracked bytes | Final tracked bytes |
| --- | ---: | ---: | ---: |
| Ownership, expiry and cancellation | 104 | 1,892 | 0 |
| Send and receive a nested record | 58 | 1,933 | 0 |
| Derived class with an owned child, list, map and set | 115 | 2,964 | 0 |

The two copy cases also passed one-time and persistent allocation failures
at each reported site. The [nested collection channel](tests/fixtures/channel_collections.meo)
uses an isolate, a pending task, a map of lists of sets and explicit
sender and receiver mutations. It passed 229 fault positions on Windows.

**Migration costs.** These are individual Windows samples, including
startup. They describe the measured runs and do not establish a speedup.
The [project profiler](tests/harness/phase26_profile.py) used the same
local dependencies and a dummy display in both runs.

| Application | Revision 68 ms | Revision 69 ms | Peak process bytes, 68 → 69 | Executable bytes, 68 → 69 |
| --- | ---: | ---: | ---: | ---: |
| Notebook | 903.932 | 717.044 | 5,926,912 → 5,926,912 | 1,401,344 → 1,401,344 |
| Numerical | 749.295 | 505.769 | 5,050,368 → 5,050,368 | 175,104 → 176,640 |
| Inference | 720.527 | 536.770 | 5,234,688 → 5,234,688 | 275,456 → 279,552 |
| Workbench | 2,140.416 | 1,669.321 | 14,012,416 → 14,127,104 | 2,289,152 → 2,374,144 |

During migration the JSON sample used 147 allocation attempts, down
from 158. Peak tracked bytes grew from 3,852 to 4,828. The 32-iteration
regular expression sample used 1,476 attempts, up from 1,265. Its peak
grew from 5,480 to 5,856 bytes and median time from 9.763 to 10.642 ms.
Both samples ended with zero live bytes. These measurements precede
the [validation index](docs/architecture/runtime.md#ownership-validation),
which adds bookkeeping only to instrumented builds.

---

## Completed milestone (data-only structs)

The sections below describe the implementation before Option A.
Their completion marks and verification results apply only to that milestone.

### Goal

Keep structs as inline data aggregates. Move behavior to ordinary functions
and classes. A class can store a struct alongside its other fields, own
objects, enforce invariants and provide methods. It does not need a separate
state declaration.

Previously the compiler inferred whether a struct method operated on a
snapshot or the original storage. Reading an embedded list's count could
change that decision and therefore change which list a later write updated.
Removing user-defined struct methods eliminates that choice. Ordinary field
access and value copying remain.

This is a source-breaking change. See the
[adopted decision](docs/language/specification.md#decision-on-data-only-structs)
and [migration guide](docs/language/syntax.md#migrating-struct-behavior).

### Target contract

| Capability | Ordinary struct | Class |
| --- | --- | --- |
| Storage and identity | Inline value without object identity | Managed object with identity |
| `v_` fields | Values, including strings, nullable values and nested structs | Existing value fields |
| `w_` fields | Eligible weak observations | Existing weak observations |
| `e_` fields | Copyable lists, maps and sets | Eligible embedded objects and collections |
| `s_` instance fields | Prohibited | Prohibited |
| Construction | Type defaults and generated positional fieldwise construction | Existing class construction rules |
| User-defined constructors and methods | Prohibited, including generic and static methods | Supported |
| Generic types | Supported under existing constraints | Supported under existing constraints |
| Inheritance and interfaces | Neither | Existing class rules |
| Duplication | Automatic value copy | Explicit `new Class.copy(source)` for eligible classes |
| Function results | Return by value | Existing weak result rules |
| Cleanup | Deterministic | Deterministic |

Keep direct writes to writable fields, nullable structs, pattern matching,
fieldwise equality and existing eligibility checks for hashing, messages,
task results and native interchange. A struct containing strings is still a
managed value. A weak field still prevents channel transfer. An embedded
collection cannot own class instances, even through nested collections.

#### Example

```meo
import std.console { print };

class Manager {}

struct Department {
    string v_name;
    List<string> e_employees;
    Manager w_manager;
}

void main() {
    Department v_b;
    {
        Manager s_manager = new Manager();
        Department v_a;
        v_a.v_name = "Engineering";
        v_a.e_employees = new List<string>();
        v_a.e_employees?.add("Alice");
        v_a.w_manager = s_manager;

        v_b = v_a;
        v_b.e_employees?.add("Bob");
        print(v_a.e_employees?.count() ?? 0); // 1
        print(v_b.e_employees?.count() ?? 0); // 2
    }
    print(v_b.w_manager == null);              // true
    print(v_b.e_employees?.count() ?? 0);      // 2
}
```

### Copy and lifetime guarantees

**Copying a department copies its employee list.** Apply the same value
semantics to initialization, assignment, arguments, returns and collection
storage. A copy can allocate in proportion to the owned data.

| Field | Result of copying |
| --- | --- |
| Scalar, enum or flags | Copy the value |
| String | Preserve independent value semantics and existing literal sharing |
| Nested or nullable value | Copy recursively, preserving absence |
| Weak field or weak collection entry | Observe the original target with ordinary expiry |
| Embedded list, map or set | Create an independent collection and recursively copy owned contents in iteration order |
| Absent embedded field | Remain absent, distinct from an empty collection |

Prepare the entire replacement before releasing the destination. Clean up
every partially prepared field on failure. Preserve the original destination
when preparation fails. Never transfer ownership or redirect weak observations
to a new target. Preserve the observable effects of self-assignment, including
expiry of weak references to displaced children. Elide copies only where
observable behavior and cleanup remain identical.

Keep the existing [copy and expiry fixture](tests/fixtures/struct_collection_copy.meo)
and [collection equality fixture](tests/fixtures/struct_collection_equality.meo)
as behavioral references during migration.

### Design decisions

1. **Visibility.** Ordinary struct fields are public. Reject `_v_`, `_w_`
   and `_e_` at the declaration, including in unused generic structs.
   Keep private state in classes. Module visibility still applies to the type.
2. **Initialization.** Allow `final T v_x;` with its type default or one
   positional argument. The same rules apply recursively to nested values.
   Reject declaration initializers on all ordinary struct fields. Retain
   [final write protection](docs/language/syntax.md#final-values) after
   construction, including after a copy.

### Implementation sequence

#### 1. Record the rules and inventory affected programs

- Record the superseding decision in the
  [specification](docs/language/specification.md) and update
  [types](docs/language/types.md), [syntax](docs/language/syntax.md),
  [ownership](docs/language/ownership.md), [capabilities](docs/language/type-capabilities.md)
  and [classes and modules](docs/language/classes-and-modules.md). Update the
  [roadmap](docs/roadmap.md) as the milestone changes. Preserve historical records.
- Recheck source files, generated test programs and snippets. The migration
  covers two examples, Meo fixtures, the [weak return program](tests/runtime/weak_returns/weak_returns.meo),
  [native string cases](tests/fixtures/native_string_cases.json), compiler
  probes and Python harnesses such as [final_tests.py](tests/harness/final_tests.py).
  The standard library, packages, applications and tools required no source changes.

#### 2. Establish regression coverage

- Use [struct_data_tests.py](tests/harness/struct_data_tests.py) following
  [driver_commands_tests.py](tests/harness/driver_commands_tests.py).
  Create a real project with `meo create cli`, build it and exercise it
  through `meo run`. Check output, exit status and working directory.
- Cover default and positional construction, nested and generic values,
  nullable fields, strings, direct mutation, weak expiry, embedded collection
  copies, self-assignment, returns, class fields, collection elements,
  patterns, equality, hashability and channel eligibility.
- Add rejection cases for constructors and instance, generic and static
  methods, including unused generic declarations. Retain rejection of
  strong fields, embedded class ownership and recursive inline layouts.
- Check the first diagnostic and source span. A rejected build must preserve
  the previous executable or library. Exercise allocation faults, exceptions
  and cancellation with runtime validation and zero live tracked allocations.

#### 3. Restrict ordinary struct declarations to fields

Update [parser_struct_body](compiler/src/frontend/parser_declarations.c)
and [generic instantiation](compiler/src/frontend/generic_instances.c).
Reject methods and custom constructors at their declarations. Preserve
generated fieldwise construction, prefix checks and generic field validation.
Distinguish user declarations from any compiler work needed to initialize fields.

Suggested diagnostics include `Structs cannot declare methods. Use a function
or a class instead.` and `Structs cannot declare custom constructors. Use
fieldwise construction or a factory function.`

#### 4. Remove struct receiver analysis

Remove ordinary struct mutation inference from
[sema_structs.c](compiler/src/sema/sema_structs.c), including
`rooted_in_this`, `receiver_path`, `expression_mutates`, `body_mutates` and
`infer_struct_mutation`. Remove obsolete calls and receiver checks from
[semantic analysis](compiler/src/sema/sema.c),
[specialization](compiler/src/sema/sema_specialization.c) and
[lookup](compiler/src/symbols/sema_lookup.c).

Keep layout ordering, recursive layout rejection, managed-field detection,
generic constraints, writable field checks and native pointer restrictions.
Audit shared representations before deleting metadata used by enums,
callables, exceptions or native records.

#### 5. Simplify lowering and C generation

Remove ordinary struct method calls, receiver snapshots, direct method
receiver pointers and user-defined constructor emission. Review
[methods](compiler/src/lowering/emit_c_methods.c),
[field access](compiler/src/lowering/emit_c_fields.c),
[construction](compiler/src/lowering/emit_c_construction.c) and
[dispatch](compiler/src/codegen/c/emit_c_dispatch.c).

Keep writable field paths and the [struct helpers](compiler/src/codegen/c/emit_c_struct.c)
for inline layout, copying, cleanup, weak tracking, equality and hashing.
Preserve debug field information, enum methods, native C records and the ABI.

#### 6. Migrate programs and preserve test intent

Replace custom constructors with fieldwise construction or factory
functions. Replace value-transforming methods with functions returning
the updated value. For simple updates, write directly to the field.

```meo
struct Point {
    int64 v_x;
    int64 v_y;
}

Point moved(Point v_point, int64 v_dx, int64 v_dy) {
    v_point.v_x = v_point.v_x + v_dx;
    v_point.v_y = v_point.v_y + v_dy;
    return v_point;
}

void main() {
    Point v_point = Point(10, 20);
    v_point = moved(v_point, 5, 10);
}
```

For owned collections, remember that a by-value function receives an
independent copy. Use an explicit weak observation when a helper must
update a live collection. Use a class when construction must enforce
invariants or operations require object identity.

Migrate [example 17](examples/17_struct_methods/main.meo) and
[example 70](examples/70_generic_type_methods/main.meo). Rewrite fixtures
to retain coverage of evaluation order, generic inference, error handling
and cleanup. Replace obsolete receiver failures with declaration failures.

#### 7. Update tooling and guidance

Check LSP symbols, completion, hover and definition lookup, debugger field
inspection, VS Code snippets, tutorials and the
[test inventory](tests/test_inventory.json). Remove suggestions for
unsupported declarations while preserving class and enum support.

#### 8. Verify on both hosts

Follow the [installation](docs/guides/installation.md) and
[verification](docs/guides/verification.md) guides. Run Windows x64 first,
then Linux through WSL using the matching compiler and Clang paths. Keep
compilation serialized, retain package locking and the Windows guard, and
stop on an alarm.

```powershell
python tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python tests/harness/struct_data_tests.py --compiler dist/meo.exe
python tests/harness/final_tests.py --compiler dist/meo.exe
python tests/harness/phase20_tests.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
python scripts/check_docs.py
```

Run the new project harness and applicable ownership, generics, nullable,
collection, allocation-failure, C export, editor and concurrency suites.
Exclude stress tests, live TCP tests and the 10.10 rerun. Report passed,
failed, skipped and unsupported checks separately for each host.

### Outside this milestone

Keep class fields, methods, constructors, class copying, weak expiry,
concurrency, the public compiler API and native ABI unchanged. No new
snapshot operation is required. Treat implicit conversion of embedded
arguments to weak parameters as a separate ownership decision because it
also affects classes, packages and existing APIs.

### Verification results

The Windows group ran first. Linux used a separate x64 build of the same
sources under WSL. Both used Clang and LLD.

| Check | Windows x64 | Linux x64 through WSL |
| --- | --- | --- |
| Quick tier, including LSP, debug maps, architecture and distribution | 24 passed | 24 passed |
| Struct projects, release and debug, first errors and executable rollback | Passed, 24 rejections | Passed, 24 rejections |
| Runtime copy faults, one-time and persistent failures | 179 sites passed in each mode | 179 sites passed in each mode |
| Compiler cleanup after rejection and allocation failure | 161 faults passed | 161 faults passed |
| Final values and installed packages | Passed, 14 package groups | Passed, 14 package groups |
| Selected runtime probes and full rejection harness | 57 and 773 passed | 57 and 773 passed |
| Examples 17 and 70, generic packages and type patterns | Passed | Passed |
| Managed copy rollback, scoped buffers, native strings and by-value C records | Passed | Passed |
| C and C++ library consumers, export rollback and debugger field inspection | Passed | Passed |

Tracked runs ended with zero live bytes. The Linux task probe printed
AddressSanitizer's context-switch support warning. The ledger reports this
specific warning and still requires an exact allocation report. The Linux
shared-library tests also passed optimized and sanitizer builds. The Windows
consumer probes used a temporary Clang configuration. Linux debugger checks
used a temporary LLDB 21 adapter.

No final failures or unsupported checks occurred in these groups. Stress,
live TCP and the 10.10 rerun were excluded on both hosts. Experimental macOS
arm64 was outside this verification.

### Definition of done

- [x] Visibility and final field initialization have explicit decisions and tests.
- [x] Ordinary structs accept fields only and preserve eligible `v_`, `w_` and `e_` storage.
- [x] All ordinary struct method and custom constructor forms produce targeted diagnostics.
- [x] Obsolete receiver analysis and lowering are removed without affecting shared features.
- [x] Copy, expiry, equality, cleanup and failed-build preservation regressions pass.
- [x] Examples, fixtures, tooling, current documentation and roadmap agree.
- [x] Windows x64 and Linux WSL verification results are recorded.
