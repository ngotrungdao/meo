# Phase 16.3 — Private call plans and staged construction

> **Historical record.** See the [author guide](../../guides/native-review.md#generate-private-calls-and-child-constructors)
> for current usage, the [V1 rules](../../language/specification.md#which-rule-governs)
> for precedence and the [host reports](call-plans.json) for measurements.

## Decision and boundaries

The package author's [binding planner](../../../scripts/native_bindings.py)
selects fixed prototypes. Its [call generator](../../../scripts/native_calls.py)
takes typed parameters and a closed set of projections. The generator
checks dependencies before emitting a function. Clang verifies the
provider signatures, selected types, array extents and constant ranges
in the configured translation unit. A changed plan or header must pass
the existing package review, staging and publication checks. The private
header is compiled into the LVGL archive or shipped with the source
package. Consumer code uses the same Meo API, package driver and ABI.

Meo [argument evaluation](../../language/syntax.md) and the existing
[native borrow lowering](../../../compiler/src/lowering/emit_c_construction.c)
remain responsible for evaluating source arguments once, left to right,
and checking resource availability after argument effects. Only values
and handles reach the generated C. It uses preflight temporaries for
conversions, selected fields and byte counts before acquisition. No
arbitrary C expression can be supplied as an argument. Pointer lifetime
and transfer contracts are explicit author decisions. A typedef spelling
alone cannot establish those contracts.

## Independent control

The [board provider](../../../tests/fixtures/calls163/provider.c) owns
one item at a time. The [Meo project](../../../tests/fixtures/calls163/api.meo)
holds a strong `NativeResource` with a void close hook. The [reviewed recipe](../../../tests/harness/native_call_plan_tests.py)
narrows a width to C `short`, checks a copied label of at most eight bytes,
selects a generation field and omits a nullable output. An independent
[handwritten reference](../../../tests/fixtures/calls163/reference.c)
exercises the same provider. Digits record operations in execution order.

| Digit | Operation and responsibility |
| --- | --- |
| 1 | Create an independent child. Null acquires nothing. |
| 2 | Set width. The staging function still owns the child. |
| 3 | Copy text into the child. The provider never saves the caller's text address. A failed setter can leave a copy to clean up. |
| 4 | Adopt on nonzero success. On failure the staging function still owns the child. |
| 5 | Seal the attached child. Only success allows publication of the new generation. |
| 6 | The parent detaches the child before disposing of it. This is also the non-failing rollback hook. |
| 7, 8, 9 | Free the copied label, child and parent in dependency order. |

| Outcome | Reference and generated trace including parent close | Published |
| --- | --- | --- |
| Success | `123456789` | One new generation |
| Factory rejected | `19` | None |
| First setter rejected | `1289` | None |
| Copy setter rejected | `123789` | None |
| Adoption rejected | `1234789` | None |
| Seal rejected after adoption | `123456789` | None |

The identical success and final-failure traces have different commit
points. On success the parent retains its item until removal or close.
On failure the rollback finishes before returning null. Tests check the
parent's slot, generation, return value, live allocations and copied bytes
as well as the trace. Closing twice releases once. An expired key cannot
read or remove its replacement.

The C comparison includes null, alias, signed overflow, exact capacity
and oversize checks. The combined trials include one-time and persistent failures at the
parent, child and text allocations. They balance 45 acquisitions with
45 releases. The Meo run records `12` before a throwing second
argument and `1212` after a successful retry. The throw enters no native
factory. The owner also unwinds during an exception and a cancelled task.
The normal instrumented run balances 18 native acquisitions and releases.
All 21 invalid decisions are rejected. A changed author input preserves
the prior package. A mismatched field type fails on the recorded line
of `calls.h` and preserves the prior executable.

## Inventory and remaining package work

| Workflow | Calls moved to shared generation | Manual policy and next decision |
| --- | --- | --- |
| Nuklear initialization and frame | Four lifetime operations and fifteen frame operations. Checked member selection replaces raw pointer expressions, indexed buffers, flags, dimensions, text capacity, filter selection and collapse-state choice. | Panel allocation, buffer acquisition order and interruption checkpoints still belong to the package. A future generalization would need a reviewed multi-buffer initialization and cleanup plan. |
| Nuklear input and edit | Begin, motion, button, Unicode input, end, bounds, window, layout, counter, edit, conversion, clearing and collapse use the same projections. | `panelLength` and `panelByte` validate toolkit UTF-8 and expose a snapshot. Consider a generic bounded copy after reviewing 16.4 and 16.5. Fonts, drawing and frame output remain backend policy. |
| LVGL screen and children | Generate the null-parent screen call, button and label factories, fixed size, centering, copied text forwarding, display and event accessors, removal and destruction. The parent adopts at creation. The size and center calls are void. | `treeBuild` coordinates registration, deletion observers, generation publication and screen activation. Observer failure removes the entire staged tree. Keep that rollback with the provider until a general observer transaction has an independent example. |
| LVGL updates and input | The generated calls handle label copying and descriptor access. | `treeLabel` checks the live key, maximum length and installed copy. `treeDelete` invalidates descendants. Registration keeps callback data until detach, so the two event-subscription calls stay in native hooks. Pointer polling, ticking, flushing and display teardown require synchronous backend state. Revisit retained input and reply policy in 16.5 and 16.6. |

## Counts against 15.11

The [15.11 source hashes](../phase-15/publication.json) match the
pre-migration recipes. Physical lines include comments and blanks.
One-off recipe work includes embedded C and typed decisions. Do not
add those subsets to total recipe lines. Vendor source, consumer Meo,
test probes and desktop presentation are separate.

| Source | 15.11 lines | 16.3 lines |
| --- | ---: | ---: |
| [Canvas provider](../../../tests/fixtures/nuklear158/provider.c) and [renderer](../../../tests/fixtures/nuklear158/render.h) | 106 + 125 | 106 + 125 |
| [Canvas recipe](../../../tests/fixtures/nuklear158/generate.py) | 111 | 110 |
| [Widgets provider](../../../tests/fixtures/lvgl159/provider.c) and [header](../../../tests/fixtures/lvgl159/tree.h) | 340 + 15 | 340 + 15 |
| [Widgets recipe](../../../tests/fixtures/lvgl159/recipe.py) and [archive builder](../../../tests/fixtures/lvgl159/vendor.py) | 83 + 98 | 81 + 98 |
| Shared binding planner and private call generator, including inline C templates | 261 + 0 | 270 + 303 |
| Shared resource and package generators | 156 + 171 | 156 + 171 |
| Shared event generator and event C templates | 126 + 171 | 302 + 468 |
| Shared support C template | 153 | 153 |

The event template increase includes 16.1 and 16.2. The current five
fragments have 29, 91, 58, 166 and 124 lines. The new private call
templates live inside the 303-line generator. Neither GUI consumer
contains handwritten C.

- Canvas previously embedded 9 lines of operand strings (43–51),
  4 lines of interface literals (76–79), one extra vendor prototype
  (81) and an operation-generation block (85–108). Its current recipe
  keeps the eight literal interface lines in four Python lines (79–82)
  and one extra prototype (84). Its 19 operations have no inline C bodies
  or raw argument expressions. Type names, flags and the trace hook
  remain explicit author inputs.
- Widgets previously embedded 16 lines of operation specifications
  (11–26) and a 12-line generation block (35–46) including two constructor
  bodies. Both bodies and the forwarding templates now use shared rules.
  The recipe retains the parent type, symbols, role and constant choices.
  The two registration sites call the provider API directly. Their
  retained contexts are outside the call-scoped forwarding rules.

Generated bytes use the same files as [15.11](../phase-15/publication.md).
The totals include `bindings.c`, `bindings.h` and `bindings.meo`.
Canvas adds `operations.h` and `panel.h`. Widgets adds `calls.h`
and `registry.h`. Counts include author-side files compiled into a
library. They measure generated source, not executable or ZIP size.

| Host | Canvas 15.11 | Canvas 16.3 | Widgets 15.11 | Widgets 16.3 |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 11,055 | 21,317 | 20,882 | 21,127 |
| WSL Linux x64 | 11,055 | 21,317 | 20,882 | 21,127 |
| Experimental macOS arm64 | 11,055 | 21,317 | 20,882 | 21,127 |

The independent fixture adds a 2,163-byte generated private header.
The larger canvas header comes mainly from the checks and typed
temporaries for fixed members. The reduction is in toolkit-specific
call generation. Total handwritten provider lines are unchanged.

## Verification and scope

Use the pinned [15.1 inputs](../phase-15/baseline.md) and a matching
Meo installation. Run the quick tier first, then the following commands
sequentially in the checkout.

```text
python -B tests/harness/native_call_plan_tests.py --compiler <meo> --report calls.json
python -B tests/harness/native_nuklear_tests.py --compiler <meo> --header <nuklear.h> --report nk.json
python -B tests/harness/native_lvgl_tests.py --compiler <meo> --archive <lvgl.tar.gz> --report lv.json
python -B tests/harness/native_resources_tests.py --compiler <meo> --report resources.json
```

Add `--sanitize` on the POSIX hosts. All three workflows use real
`meo create cli` consumers, release builds, `meo run` and debug builds.
The GUI checks include matching counter and glyph pixels, UTF-8 editing,
collapse, four tree replacements with stale-key rejection, copied clicks,
ten LVGL and nine Nuklear partial setup exits, interruption and shutdown
inside the display flush. Both frames matched their saved 15.11 RGB
hashes. Invalid input and build tests retained prior artifacts.

| Host | Constructor peak bytes | Canvas peak bytes | Widgets peak bytes | Final tracked bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 965 | 1,192 | 1,368 | 0 |
| WSL Linux x64 | 1,973 | 2,200 | 2,376 | 0 |
| Experimental macOS arm64 | 1,197 | 1,424 | 1,600 | 0 |

The table shows the highest tracked peak among each workflow's probes.
The Meo failure sweeps deny each allocation once and persistently in
fresh processes. There are 32 positions for construction, 28 for canvas,
14 for widgets and 47 for the existing resource group. The native fixture
also denies three positions in both modes, and canvas and widgets exercise
five and two provider allocations respectively in both modes. LVGL tests
a failed descriptor allocation and verifies its fixed pool and shutdown
scratch counters. The existing resource group releases in order 3, 2, 1.

Windows uses explicit allocation and lifetime counters. The instrumented
Linux probes use ASan, UBSan and leak detection. Experimental macOS uses
ASan and UBSan with leak detection disabled. Counters cover the observed
providers and runtime. The probes do not establish coverage of every
internal vendor allocation or guarantee correct behavior from a provider
that violates its lifetime promises. Desktop presentation, stress,
live TCP and 10.10 were outside the run.

For rollback restore the previous complete package image, including
the matching provider source or archive, and re-review before regenerating.
No language or runtime change is required.
