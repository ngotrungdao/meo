# Nuklear application workflow

> **Status:** current · **Authority:** usage guide · **Owner:** applications

The [Meo API](../../packages/nuklear/src/nuklear/api.meo) builds a frame of
indexed triangles. The [example](../../applications/nuklear_headless/src/panel/main.meo)
uses both storage modes and consumes the result without a display. It links no
SDL, window system or graphics library. The renderer belongs to the application.

## Application coverage

Meo can build interactive Nuklear applications today. Use the
[desktop starter](gui.md) for a minimal project with prepared
dependencies. The [workbench](workbench.md#build-and-launch) demonstrates
forms and a table. The package has gaps in application behavior and
does not provide every upstream C entry point.

The [inventory](../../tests/integration/graphics/application_api.py) checks the 173 public
`Context` methods and requires a [review decision](../../tests/integration/graphics/application_api/coverage.txt)
for each of the pinned header's 567 distinct `NK_API` function names,
including declarations behind disabled features. Constructors and macros
are outside the counts. The checker rejects missing, duplicate or misplaced
names and references to unknown methods. Run it with `--list` to look up
an operation, its Meo methods and any limitations.

```text
python -B meow/tests/integration/graphics/application_api.py --header dist/phase15.1/inputs/nuklear.h --list
```

| Decision | Names | Meaning | Example |
| --- | ---: | --- | --- |
| `route` | 310 | The application can perform the operation within the documented package bounds. | Use `windowScroll` to read both axes. |
| `partial` | 134 | The package offers part of the behavior or requires extra application logic. | `beginPanel` uses the title as the identity. |
| `gap` | 2 | The package lacks the corresponding application operation. | Compressed and base85-compressed font inputs. |
| `private` | 121 | The implementation owns this mechanism or keeps it outside the UI interface. | Raw command iterators, native buffers and allocator state. |

These are review decisions by C name. Multiple variants can represent a
single capability. A single Meo method such as `field` can cover several
operations. The check verifies the inventory.
The [workflow check](../../../tests/stdlib/packages/packages_workflows.py) instruments
a temporary package copy and requires all 173 methods to run in real CLI
projects. This measures reachability. Use the per-operation review for
limits and the behavior tests for expected results. The
[readiness work](../../../docs/roadmap.md#open-work-and-approval-gates)
tracks behavioral tests and installation separately.

The [panel](../../applications/nuklear_headless/src/panel/main.meo),
[second consumer](../../tests/integration/graphics/nuklear/consumer.meo),
[native replay](../../tests/integration/graphics/nuklear/probe.c),
[SDL replay](../../tests/integration/graphics/workbench/replay.meo) and
[allocation tests](../../tests/integration/graphics/nuklear/lifetime.meo) exercise the
application operations below. Exclusions apply to this package version.

| Family and upstream count | Meo equivalents and coverage | Boundaries and reasons |
| --- | --- | --- |
| Lifecycle · 7 | `Context`, `clear`, `close` · allocation tests | Storage and allocator callbacks stay private to enforce release order. |
| Input · 30 | Input bracket, mouse, wheel, keys, Unicode · SDL replay | SDL translates events. No borrowed input pointers escape. |
| Windows · 33 | `beginWindow`, `beginPanel`, focus, bounds, collapse, close, scroll · second consumer | Native windows belong to the host. No raw window or panel access. |
| Layout · 45 | Groups, equal, fixed, mixed, ratio and minimum rows, free placement, spacing · native replay | Bounded snapshots replace borrowed ratio arrays. |
| Lists · 23 | Lists, icon selection and tree variants · Records and controls project | Applications own order, filtering and selection. |
| Popups · 69 | Menu bar, menus, context menus, combos, dialogs, tooltips and navigation · native replay | One popup level per window. The application supplies elapsed time for delayed tooltips. |
| Labels · 35 | Labels and links · controls project | Format strings and handle activation in Meo. |
| Buttons · 39 | Text, repeat, color, symbols, images and aligned toggles · native replay | Repeat fires on held frames. |
| Editing · 24 | `field`, `edit`, selection and clipboard · SDL replay | Caller supplies storage. Raw text-edit state and custom C filters would expose mutable pointers. |
| Numbers · 14 | Properties, sliders, knobs, progress · native replay | Knobs and sliders require aligned ticks. |
| Colors · 52 | Packed RGBA, hex, normalized RGBA and HSVA, picker · controls project | Explicit alpha and byte order. |
| Charts · 9 | Byte series and per-point feedback · native replay | Bounded byte samples replace plot callbacks. |
| Style · 25 | Palette, cursor, text and button overrides · native replay | No direct style-field pointers or arbitrary mutable skin structures. |
| Fonts · 20 | Bitmaps, vector strokes, OpenType grids, measurement and fallback · native replay and composer | [Grid import](nuklear-rendering.md#editable-opentype-text) uses copied pixels. Compressed font inputs remain unsupported. |
| Images · 16 | Textures, regions, tint and nine-slice drawing · controls project | Regions share their parent texture. |
| Canvas · 20 | Clipped shapes, curves, text and images · controls project | Polygon fills require strictly convex paths. |
| Output · 33 | `convert`, `batch`, index and vertex copies · allocation tests | Renderer commands, low-level paths and iterators stay private to the frame. |
| Utilities · 73 | Internal helpers · native replay | Strings, buffers, math and hashing support the implementation. They are outside the UI API. |

## Prepare and run

Use Python 3.9+ and an [installed compiler](../../../docs/getting-started/installation.md#native-c-package-authors)
with the matching `meo-bind` and bundled Clang. The inspection step uses
the compiler's sibling `llvm/bin/clang` on POSIX, even when the driver can
use a system Clang. Supply the original [v4.13.4 header](https://raw.githubusercontent.com/Immediate-Mode-UI/Nuklear/v4.13.4/nuklear.h)
at the path below. Preserve its bytes, including line endings. From the
repository root on Windows run

```text
python -B meow/packages/nuklear/prepare.py --compiler dist/meo.exe dist/phase15.1/inputs/nuklear.h meow/applications/nuklear_headless/vendor/nuklear
cd meow/applications/nuklear_headless
../../dist/meo.exe build
../../dist/meo.exe run
```

On Linux and macOS use `python3` and the path to the installed `meo`.
Expect `panel OK`. For another project use the same path dependency as
[the sample manifest](../../applications/nuklear_headless/meo.toml).
[Preparation](../../packages/nuklear/prepare.py) works offline. It requires a
fresh destination, checks the pin, inspects the C interface with `meo-bind`,
maps the reviewed pointer roles and value records to 128 declarations and
publishes the staged directory by rename. Regenerate in a sibling directory
for upgrades. Do not edit the staged files.

### Source and ABI

The Phase 15 pin is unchanged. The tag is
v4.13.4, the internal banner still reads v4.13.3 and the SHA-256 is
`96f1383bebb3c0a7eb167a79d3b614c1550dc280f6ba810d3a99f6f9f87409c1`.
Retain the complete upstream header with its MIT notice for Micha Mettke,
public domain alternative and embedded notices when redistributing source.
The upstream font baker and embedded ProggyClean are disabled.

Only [ui.c](../../packages/nuklear/native/ui.c) defines `NK_IMPLEMENTATION`.
It checks the package features and sizes. As in 15.8,
`NK_INCLUDE_FIXED_TYPES` and `NK_INCLUDE_VERTEX_BUFFER_OUTPUT` are 1.
This package also sets `NK_UINT_DRAW_INDEX` to 1 and disables
`NK_INCLUDE_DEFAULT_ALLOCATOR`. Clients include only the adapter declarations.
The desktop ABI checks require 8-byte handles and sizes, 4-byte runes and
indices, 16-byte rectangles, a 32-byte draw command and an 18,744-byte
context. Recheck these and the vertex offsets on a header or target change.

The handwritten boundary keeps native macros, pointers, nested structs, unions
and callback lifetimes in one translation unit. [ui.h](../../packages/nuklear/native/ui.h)
exposes factories, release functions, call-duration borrows and plain result
records. [widgets.h](../../packages/nuklear/native/widgets.h) validates inputs,
pairs conditional scopes and reserves cells. [editing.h](../../packages/nuklear/native/editing.h)
handles editor state and copyback. [controls.h](../../packages/nuklear/native/controls.h)
checks numeric controls. [components.h](../../packages/nuklear/native/components.h)
handles links, knobs, popups and charts. [appearance.h](../../packages/nuklear/native/appearance.h)
converts colors and manages cursors and skins. [desktop.h](../../packages/nuklear/native/desktop.h)
handles windows, menu navigation and free placement.
[interaction.h](../../packages/nuklear/native/interaction.h) checks frame queries,
group offsets and focus targets. [drawing.h](../../packages/nuklear/native/drawing.h)
checks canvas and widget submissions.
[primitives.h](../../packages/nuklear/native/primitives.h) draws additional shapes and slices.
[atlas.h](../../packages/nuklear/native/atlas.h)
supplies glyph and width callbacks for bitmaps and [strokes](../../packages/nuklear/native/strokes.h).
[output.h](../../packages/nuklear/native/output.h)
manages atlas replacement, conversion, validation and copies.

## Frame and ownership rules

Keep a strong `Context` on the creating thread. Serialize all calls and release
on that thread. It owns storage and a dependent native context. Explicit
`close()` or destruction releases the context first. No callback is registered
with a host event loop. The adapter borrows caller-owned inputs and
buffers only for the duration of the call.

For results with several fields, allocate a local such as
`ui.Frame frameOwner = new ui.Frame();` and pass it last. Write into it again
when the previous result is no longer needed. These calls return `false`
for a missing or expired destination. On success read status fields such
as `openValue` on the object. For input objects, call `assign(...)` on a fresh or reused
instance, for example `boxOwner.assign(x, y, width, height);` on a
`ui.Bounds`. Image handles are `int64` identifiers scoped to the context.

1. While idle, configure the theme, fonts and image identities. Call
   `beginInput()` once, send pointer position and left button state, vertical
   scroll, key transitions or Unicode scalars, then call `endInput()`. A frame
   accepts up to 15 UTF-8 bytes through `unicode`. Pass control keys through
   `key`. The desktop adapter can instead stage one text commit of
   up to 1,024 bytes through `insertText`. It replaces the selection of the
   active editor only if the complete result fits. `copySelection` copies the
   selected bytes during the next input phase. `cancelInput` clears held
   inputs, pending edits and focus. `mouse` takes 0 for motion or a
   `MouseButton` value converted with `toInt64()`. Values 1–6 represent
   left, middle, right, double-left, back and forward. `wheel` takes two axes.
2. Begin each named window once. End a visible window with
   `end(Scope.Window)`. A collapsed window returns false after its own
   required native end. A conditional `begin(kind, title)` needs a matching
   end only on true. Groups create child panels. Trees nest within the
   panel. Combos and dialogs start at window level. Menus can also open
   in a menu bar. To dismiss an
   open popup call `dismiss()` before its end. Pop innermost scopes first.
3. Set `row(height, width, columns)` before widgets in each panel. Zero width
   divides available space evenly. A positive width specifies fixed pixels.
   `bounds(boxOwner)` describes the next cell. Use `spacing(count)` to skip cells.
   Keep updated checkbox, radio selection, slider and progress values in
   the application. Use one selected value across each radio group. Slider
   steps must divide the range and align with the value. The original
   `slider` accepts 0 through 1,000,000. Use [numeric controls](#numeric-controls-and-color)
   for signed or fractional values. Charts take 2–64 unsigned bytes.
4. Close all scopes and call `convert(1703936, frameOwner)` or set a smaller total byte
   budget. A failed conversion discards incomplete data. Consume the result
   before `clear()`, the next `beginInput()` or teardown. Those operations
   invalidate the frame token. On an exception call `clear()` before reuse.
   It balances input, unwinds active scopes and styles in reverse order,
   cancels pending upload and releases the draw buffers. Repeated clear is safe.

This preview supports eight windows per frame, eight stack levels, 96 row
declarations, 96 widget reservations and 4,096 submitted widget text bytes.
Rows have 1–32 columns and heights of 1–1,024 pixels. Window sizes range from
96 × 64 to 8,192 × 8,192. The adapter reserves 64 KiB of workspace for panel
bookkeeping and mandatory end calls. Exhaustion rejects the frame.
`UiError` reports the operation and a code. −1 means invalid state, −2
invalid argument, −3 exhausted capacity or allocation, −4 expired or foreign
identity and −5 invalid generated data or bitmap.

## Interaction and keyboard focus

After `endInput()` and before `convert`, use `keyState(Key.Space, keyOwner)` or
`pointerState(MouseButton.Left, pointer)` to inspect `down`, `pressed`
and `released`. A press and release in one bracket set both edges.
Repeating a held key leaves the press edge clear. The pointer snapshot
also includes current and previous positions, last press and release
positions, movement, wheel deltas and cancellation. Positions use
integer logical pixels. Wheel deltas retain their fractions.
The key enum includes application shortcuts. Querying Undo or Redo
does not supply an edit history.

Use `hitTest(boxOwner, button, hit)` for a screen rectangle and `widgetHit(button, hit)`
before submitting a widget for the next visible cell. The latter
respects clipping, window focus and disabled scopes. Both fill a caller-owned
`Hit` with current and previous hover, press and release inside, any
button release inside, and `held` for a drag that began inside.
Use `released && hovered` to require both a release and the current
pointer position inside. To delay a hover, start each target with
`ui.Hover timer = new ui.Hover();`. Call
`hoverDelay(hit, timer, elapsedMs, delayMs, still, untilClick, timer)`
once per frame. Check `readyValue`. The last two switches reset the timer on motion and
suppress it after a click until the pointer leaves. The caller supplies
elapsed time and owns the timer.

Use one positive ID per focus target across the context, up to
2,147,483,647. Keep it stable across frames and reserve a different ID
for each different control. The [counter](../../packages/nuklear_sdl/starter/main.meo)
uses `focusButton(id, label, enabled)` to draw a focus outline and accept
mouse, Space and Enter. For a custom control, call `focusStop(id, enabled)`
immediately before its cell and use the returned focus flag to handle
its keys and draw its focus indicator. Fields join the same order.
Use up to 96 stops including fields. Tab and Shift+Tab wrap through the
previous completed layout, skipping disabled or clipped entries.
`focusId()` returns zero when no named target has focus. Escape drops
button focus. A missing target expires when the frame clears.

Wrap controls in `beginDisabled()` and `end(Scope.Disabled)`. Nested
scopes and per-widget flags restore the enclosing disabled state.
Leave free placement, chart and canvas scopes before opening a disabled scope.
Explicit raw input queries remain available for application commands.
On blur, minimize or touch cancellation, the SDL session cancels input
without inventing key or pointer releases.

## Desktop panels and navigation

`beginWindow(title, width, height)` follows the supplied dimensions at
the origin. `beginPanel(title, boxOwner)` creates a
movable, resizable and closable window. The bounds initialize a new panel.
End it with `end(Scope.Window)` only when it returns true. Windows are
siblings in the same frame and share a renderer, input and frame limits.
They do not create SDL windows. The stock SDL session opens its own
single root before calling the view. Use a context with an application
frame loop when submitting several top-level panels. For an example see the
[two-panel CLI regression](../../tests/integration/graphics/nuklear/consumer.meo).

- Between frames call `focusWindow`, `setWindowBounds`, `collapse` or
  `closeWindow` by name. Read `isFocused`, `isCollapsed` and `isClosed`.
  A missing window counts as closed. Stop submitting a closed panel until
  the application wants to open it again. If there is no visible content
  left to convert, clear the frame. Read `windowBounds(boxOwner)` inside an
  open window. `scrollTo(x, y)` sets pixel offsets from 0 through 16,384
  on that window. Layout can clamp them to its actual content.
  Read both axes with `windowScroll(scroll)` and the clipped content rectangle
  with `contentBounds(boxOwner)`. Use `showWindow(title, false)` while idle to
  hide a panel. Keep submitting its begin each frame to retain its state.
  It returns false while hidden. Check `isHidden(title)` and pass true to
  show it again. Use `hasFocus()` and `windowHovered()` in an open window.
  `anyWindowHovered()` includes popups and `anyItemActive()` reports
  Nuklear's combined window hover or last-widget modification.
- For a scrolling group, call `scrollGroupTo(id, x, y)` before
  `beginGroup(id, title)`. Use an empty title for no header and end
  successful begins with `end(Scope.Group)`. Read `groupScroll(id, scroll)` after
  the end to save the clamped offsets. A group ID is a nonempty UTF-8
  string of at most 48 bytes. Group setters accept 0–16,384 per axis.
  The context allows 192 group offset reads and writes per frame.
- `minimumRow(height, columns)` applies a minimum to a single dynamic
  row of 1–32 columns and restores the normal row minimum afterwards.
  `pixelRatio(width)` divides a nonnegative width by the current content
  width and caps the result at 1.0.
- Use `ratios(height, weights)` for relative shares such as 1 and 3.
  `minimumColumns(height, widths)` keeps every minimum and splits positive
  surplus equally. Both take 1–16 positive integers with the same width
  and sum limits as `columns`. The panel never borrows a Meo array.
- Use `beginFree(height, count)`, then `place(boxOwner)` before each
  widget. Positions are local pixels. Supply up to 96 placements, end
  with `Scope.FreeLayout` and start a new row. Keep the free layout flat.
  Inside it, `freeBounds(boxOwner)` writes the pinned layout space bounds.
  `toScreen(boxOwner, outOwner)` and `toLocal(boxOwner, outOwner)` account for the current row origin
  and scrolling. Use zero width and height to transform a point.
- `beginMenuBar()` must immediately follow the window begin. Set a row,
  call `begin(Scope.Menu, title)` for each menu, then end the bar with
  `Scope.MenuBar`. `beginContextMenu(trigger, width, height)` uses a
  right-click trigger in screen coordinates. `beginDialog(title, bounds)`
  uses window-relative coordinates. Both need a current row. End successful
  begins with `Scope.ContextMenu` or `Scope.Dialog`.
- `navigate(index, count)` returns the caller's new zero-based index.
  Up and Down wrap, Home and End jump. Set a row and call
  `menuItem(label, highlighted)` once per item. Click or Enter activates
  and dismisses, Escape dismisses. Balance the popup even after dismissal.
  `beginTree(label, id, expanded)` uses a stable positive ID through
  2147483647 so equal labels keep independent expansion state. End an
  open tree with `Scope.Tree`.

Keep the total of all visible forms and lists within the shared budget.
For example, the [Records view](workbench.md#records) caps its viewport
at 600 pixels. At a row height of 24 it submits at most 25 two-cell rows
even before allowing for spacing and borders. This leaves room for filters
and headers inside the 96 reservations. Virtualize larger views or page
across frames. Always clear an interrupted layout before reuse.

## Selectable data lists

| Meo method | Pinned Nuklear operations |
| --- | --- |
| `columns` | `nk_layout_row_template_begin`, static or dynamic pushes, `nk_layout_row_template_end` |
| `alignedLabel` | `nk_label` with a checked alignment |
| `selectable` | `nk_select_label` |
| `beginList`, `end(Scope.ListView)` | `nk_list_view_begin`, `nk_list_view_end` |

The [headless example](../../applications/nuklear_headless/src/panel/main.meo)
displays a slice of 10,000 records. Reserve a cell for the viewport using
`row`. Call `beginList` with a stable, distinct name, the height of one
record in pixels and the total record count. For example, in a visible
window with a strong `panelOwner` context and an application-owned `selectedValue`
index, use the following pattern.

```meo
panelOwner.row(144, 0, 1);
own ui.VisibleRows rowsOwner = new ui.VisibleRows();
weak ui.VisibleRows rowsView = &rowsOwner;
panelOwner.beginList("Records", 24, 10000, rowsView);
if (rowsOwner.openValue) {
    own List<int64> widths = new List<int64>();
    widths.add(0);
    widths.add(72);
    weak List<int64> widthsView = &widths;
    panelOwner.columns(24, widthsView);
    int64 rowValue = rowsOwner.firstValue;
    while (rowValue < rowsOwner.endValue) {
        bool on = panelOwner.selectable("Record", ui.Alignment.Left, selectedValue == rowValue);
        if (on) { selectedValue = rowValue; }
        else if (selectedValue == rowValue) { selectedValue = -1; }
        panelOwner.alignedLabel(rowValue.toString(), ui.Alignment.Right);
        rowValue = rowValue + 1;
    }
    panelOwner.end(ui.Scope.ListView);
}
```

- `firstValue` is zero-based and `endValue` is exclusive. Only submit widgets for
  that range. The record data and selection stay in the application. Use
  record IDs for selection if ordering can change. The returned range is a
  snapshot with no native references.
- A clipped list returns `openValue == false` and needs no end. An open list
  needs one end even for zero records. If filtering removes the current
  first row, the viewport returns to the start. Call `clear()` on an
  interrupted frame to unwind the list and any active styles.
- Use `row` or `columns` at the declared record height inside an open list.
  A template repeats when its last cell is consumed. Emit one complete
  row per record. Nested lists, groups, trees and popups inside a list
  are rejected. A list can itself be inside a group.
- `columns` accepts 1–16 widths. Positive values fix pixel widths up to
  8,192 each and 16,384 total. Zeros share the remaining space equally.
  The call copies the widths into a temporary buffer of at most 32 bytes.
  Nuklear stores the template in the panel, so the caller can immediately
  change or release its list. A rejected width leaves the layout unchanged.
- `alignedLabel` and `selectable` accept `Alignment.Left`, `Center` or
  `Right`. A selectable returns its updated boolean value. Both controls
  accept up to 255 UTF-8 bytes each.
- A list name uses 1–48 UTF-8 bytes. A list can represent up to 1,000,000
  rows with a total height of at most 16,777,216 pixels including vertical
  spacing. The frame limits still apply to the submitted cells. The list
  itself consumes one widget reservation and one scope.

## Editing and forms

Use one caller-owned `NativeBuffer` and UTF-8 byte length per field. Give
each field a stable ID from 1 through 2147483647, unique in the frame.
Keep the ID with its record when the layout changes. The
[sample form](../../applications/nuklear_headless/src/panel/main.meo)
edits a name and multiline notes, traverses focus and commits the notes.
For example, with `import nuklear as ui` and a live `panelOwner` context,

```meo
own NativeBuffer nameOwner = new NativeBuffer(64);
own NativeBuffer notes = new NativeBuffer(256);
int64 nameValue = 0;
int64 notesValue = 0;
panelOwner.beginInput();
panelOwner.focusField(1);
panelOwner.insertText("Café");
panelOwner.endInput();
if (panelOwner.beginWindow("Form", 480, 320)) {
    panelOwner.row(32, 0, 1);
    own ui.EditResult editOwner = new ui.EditResult();
    weak NativeBuffer nameView = nameOwner;
    weak NativeBuffer notesView = notes;
    weak ui.EditResult editView = &editOwner;
    panelOwner.field(1, nameView, nameValue, ui.FieldMode.SingleLine, ui.InputFilter.Text, editView);
    nameValue = editOwner.lengthValue;
    panelOwner.row(96, 0, 1);
    panelOwner.field(2, notesView, notesValue, ui.FieldMode.Multiline, ui.InputFilter.Text, editView);
    notesValue = editOwner.lengthValue;
    panelOwner.end(ui.Scope.Window);
}
```

Keep the buffers and returned lengths across frames. Finish the frame with
`convert` and `clear` as above. A field accepts a 1–1,024 byte buffer.
Only the returned prefix is meaningful. An edit is validated on a private
copy before publication. Invalid UTF-8, invalid filter input and a replacement
that exceeds capacity leave the caller's bytes unchanged. A successful
field call publishes immediately, so clearing a later failed layout does
not undo earlier successful calls.

- Call `focusField(id)` during input. Zero clears focus. `Key.Tab` and
  `Key.BackTab` wrap in the previous completed frame's submission order,
  skipping clipped and disabled fields. Use `active` to check focus.
- `Key.Enter` commits a single line or inserts LF in multiline mode.
  `Key.Commit` commits either mode. `Key.Escape` restores the focused
  writable field's original prefix. Check `committed` and `cancelledValue`.
  A focus change discards the old rollback snapshot. Changing the capacity
  can make the original text too large to restore.
- `FieldMode.ReadOnly` and `ReadOnlyMultiline` allow selection and copying.
  `Disabled` is a non-interactive single line. The adapter stores a copy of
  the active selection for the next input phase. It retains no Meo pointer.
- `InputFilter.Text` allows printable text and LF in multiline mode.
  `Integer` accepts digits and a minus sign, `Decimal` also accepts a dot,
  and `Hex` accepts ASCII hex digits. `Ascii` accepts printable ASCII,
  `Binary` accepts 0–1 and `Octal` accepts 0–7. Parse
  and range-check the final string before using it as a number. Multiline
  fields require `Text`. Other control bytes, including CR, are rejected.
- The [SDL session](workbench.md#images-clipboard-and-interruption) translates
  Tab, Shift+Tab, Escape and Control/Command+Enter and routes selection,
  cut and paste to the focused field. `Key.Undo` and `Key.Redo` (Control or
  Command with Z and Y) keep up to eight changes while focus and the caller's
  value agree. An edit after undo replaces the redo branch.

### Numeric controls and color

All five methods take a final `bool enabled`. Pass false to draw a
disabled control and keep its current value. The application owns the
returned value. The old nonnegative `slider` remains available.

| Method | Contract |
| --- | --- |
| `intProperty(label, low, value, high, step, enabled)` | Signed values with increment, decrement, drag and a bounded numeric editor. Use a distinct label of 1–64 UTF-8 bytes without a leading `#`. |
| `floatProperty(label, low, value, high, step, enabled)` | Double-valued property with the same label rules. The pinned native editor displays and parses at most two fractional digits. The minimum step is 0.01. |
| `intSlider(low, value, high, step, enabled)` | Signed integer ticks, including negative values. |
| `floatSlider(low, value, high, step, enabled)` | Minimum step 0.000001. The adapter sends integral tick positions to Nuklear and preserves the original double when the thumb stays put. |
| `colorPicker(rgba, enabled)` | Packed `int64` from 0 through 4294967295 in red, green, blue, alpha order, red in the high byte. Reserve a cell at least two font heights plus two pixels wide and two pixels high. |

Numeric bounds are inclusive within ±1,000,000. The step must be positive
and at most the range. Sliders require a whole number of steps up to
1,000,000 and a value aligned to a tick, allowing 0.00000001 tick of
floating-point error. Property text entry conservatively budgets the
existing text plus input before replacement, up to 9 bytes for integers
and 24 for decimals. Use a filtered field and explicit parsing when the
application requires more control over validation or precision.

Continue with [rendering and storage](nuklear-rendering.md).

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
