# Headless Nuklear package

> **Status:** current · **Authority:** package guide · **Owner:** platform integration

The [Meo API](../../packages/nuklear/src/nuklear/api.meo) builds a frame of
indexed triangles. The [example](../../applications/nuklear_headless/src/panel/main.meo)
uses both storage modes and consumes the result without a display. It links no
SDL, window system or graphics library. The renderer belongs to the application.

## Application coverage

Meo can build interactive Nuklear applications today. Use the
[desktop starter](gui-starter.md) for a minimal project with prepared
dependencies. The [workbench](workbench.md#build-and-launch) demonstrates
forms and a table. The package has gaps in application behavior and
does not provide every upstream C entry point.

The [inventory](../../tests/harness/phase25f.py) checks the 173 public
`Context` methods and requires a [review decision](../../tests/fixtures/phase25f/coverage.txt)
for each of the pinned header's 567 distinct `NK_API` function names,
including declarations behind disabled features. Constructors and macros
are outside the counts. The checker rejects missing, duplicate or misplaced
names and references to unknown methods. Run it with `--list` to look up
an operation, its Meo methods and any limitations.

```text
python -B tests/harness/phase25f.py --header dist/phase15.1/inputs/nuklear.h --list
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
The [workflow check](../../tests/harness/phase25_workflows.py) instruments
a temporary package copy and requires all 173 methods to run in real CLI
projects. This measures reachability. Use the per-operation review for
limits and the behavior tests for expected results. The
[readiness work](../roadmap.md#phase-25g--nuklear-application-readiness)
tracks behavioral tests and installation separately.

The [panel](../../applications/nuklear_headless/src/panel/main.meo),
[second consumer](../../tests/fixtures/phase25d/consumer.meo),
[native replay](../../tests/fixtures/phase25d/probe.c),
[SDL replay](../../tests/fixtures/phase25e/replay.meo) and
[allocation tests](../../tests/fixtures/phase25d/lifetime.meo) exercise the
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
| Fonts · 20 | Bitmaps, vector strokes, OpenType grids, measurement and fallback · native replay and composer | [Grid import](#editable-opentype-text) uses copied pixels. Compressed font inputs remain unsupported. |
| Images · 16 | Textures, regions, tint and nine-slice drawing · controls project | Regions share their parent texture. |
| Canvas · 20 | Clipped shapes, curves, text and images · controls project | Polygon fills require strictly convex paths. |
| Output · 33 | `convert`, `batch`, index and vertex copies · allocation tests | Renderer commands, low-level paths and iterators stay private to the frame. |
| Utilities · 73 | Internal helpers · native replay | Strings, buffers, math and hashing support the implementation. They are outside the UI API. |

## Prepare and run

Use Python 3.9+ and an [installed compiler](installation.md#native-c-package-authors)
with the matching `meo-bind` and bundled Clang. The inspection step uses
the compiler's sibling `llvm/bin/clang` on POSIX, even when the driver can
use a system Clang. Supply the original [v4.13.4 header](https://raw.githubusercontent.com/Immediate-Mode-UI/Nuklear/v4.13.4/nuklear.h)
at the path below. Preserve its bytes, including line endings. From the
repository root on Windows run

```text
python -B packages/nuklear/prepare.py --compiler dist/meo.exe dist/phase15.1/inputs/nuklear.h applications/nuklear_headless/vendor/nuklear
cd applications/nuklear_headless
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

The [Phase 15 pin](../records/phase-15/baseline.md) is unchanged. The tag is
v4.13.4, the internal banner still reads v4.13.3 and the SHA-256 is
`96f1383bebb3c0a7eb167a79d3b614c1550dc280f6ba810d3a99f6f9f87409c1`.
Retain the complete upstream header with its MIT notice for Micha Mettke,
public domain alternative and embedded notices when redistributing source.
The upstream font baker and embedded ProggyClean are disabled.

Only [ui.c](../../packages/nuklear/native/ui.c) defines `NK_IMPLEMENTATION`.
It checks the package features and sizes. As in [15.8](../records/phase-15/nuklear.md),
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
`ui.Frame s_frame = new ui.Frame();` and pass it last. Write into it again
when the previous result is no longer needed. These calls return `false`
for a missing or expired destination. On success read status fields such
as `v_open` on the object. For input objects, call `assign(...)` on a fresh or reused
instance, for example `s_box.assign(x, y, width, height);` on a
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
   `bounds(s_box)` describes the next cell. Use `spacing(count)` to skip cells.
   Keep updated checkbox, radio selection, slider and progress values in
   the application. Use one selected value across each radio group. Slider
   steps must divide the range and align with the value. The original
   `slider` accepts 0 through 1,000,000. Use [numeric controls](#numeric-controls-and-color)
   for signed or fractional values. Charts take 2–64 unsigned bytes.
4. Close all scopes and call `convert(1703936, s_frame)` or set a smaller total byte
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

After `endInput()` and before `convert`, use `keyState(Key.Space, s_key)` or
`pointerState(MouseButton.Left, s_pointer)` to inspect `v_down`, `v_pressed`
and `v_released`. A press and release in one bracket set both edges.
Repeating a held key leaves the press edge clear. The pointer snapshot
also includes current and previous positions, last press and release
positions, movement, wheel deltas and cancellation. Positions use
integer logical pixels. Wheel deltas retain their fractions.
The key enum includes application shortcuts. Querying Undo or Redo
does not supply an edit history.

Use `hitTest(s_box, button, s_hit)` for a screen rectangle and `widgetHit(button, s_hit)`
before submitting a widget for the next visible cell. The latter
respects clipping, window focus and disabled scopes. Both fill a caller-owned
`Hit` with current and previous hover, press and release inside, any
button release inside, and `v_held` for a drag that began inside.
Use `v_released && v_hovered` to require both a release and the current
pointer position inside. To delay a hover, start each target with
`ui.Hover s_timer = new ui.Hover();`. Call
`hoverDelay(s_hit, s_timer, elapsedMs, delayMs, still, untilClick, s_timer)`
once per frame. Check `v_ready`. The last two switches reset the timer on motion and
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
the origin. `beginPanel(title, s_box)` creates a
movable, resizable and closable window. The bounds initialize a new panel.
End it with `end(Scope.Window)` only when it returns true. Windows are
siblings in the same frame and share a renderer, input and frame limits.
They do not create SDL windows. The stock SDL session opens its own
single root before calling the view. Use a context with an application
frame loop when submitting several top-level panels. For an example see the
[two-panel CLI regression](../../tests/fixtures/phase25d/consumer.meo).

- Between frames call `focusWindow`, `setWindowBounds`, `collapse` or
  `closeWindow` by name. Read `isFocused`, `isCollapsed` and `isClosed`.
  A missing window counts as closed. Stop submitting a closed panel until
  the application wants to open it again. If there is no visible content
  left to convert, clear the frame. Read `windowBounds(s_box)` inside an
  open window. `scrollTo(x, y)` sets pixel offsets from 0 through 16,384
  on that window. Layout can clamp them to its actual content.
  Read both axes with `windowScroll(s_scroll)` and the clipped content rectangle
  with `contentBounds(s_box)`. Use `showWindow(title, false)` while idle to
  hide a panel. Keep submitting its begin each frame to retain its state.
  It returns false while hidden. Check `isHidden(title)` and pass true to
  show it again. Use `hasFocus()` and `windowHovered()` in an open window.
  `anyWindowHovered()` includes popups and `anyItemActive()` reports
  Nuklear's combined window hover or last-widget modification.
- For a scrolling group, call `scrollGroupTo(id, x, y)` before
  `beginGroup(id, title)`. Use an empty title for no header and end
  successful begins with `end(Scope.Group)`. Read `groupScroll(id, s_scroll)` after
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
- Use `beginFree(height, count)`, then `place(s_box)` before each
  widget. Positions are local pixels. Supply up to 96 placements, end
  with `Scope.FreeLayout` and start a new row. Keep the free layout flat.
  Inside it, `freeBounds(s_box)` writes the pinned layout space bounds.
  `toScreen(s_box, s_out)` and `toLocal(s_box, s_out)` account for the current row origin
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
window with a strong `s_panel` context and an application-owned `v_selected`
index, use the following pattern.

```meo
s_panel.row(144, 0, 1);
ui.VisibleRows s_rows = new ui.VisibleRows();
s_panel.beginList("Records", 24, 10000, s_rows);
if (s_rows.v_open) {
    List<int64> s_widths = new List<int64>();
    s_widths.add(0);
    s_widths.add(72);
    s_panel.columns(24, s_widths);
    int64 v_row = s_rows.v_first;
    while (v_row < s_rows.v_end) {
        bool v_on = s_panel.selectable("Record", ui.Alignment.Left, v_selected == v_row);
        if (v_on) { v_selected = v_row; }
        else if (v_selected == v_row) { v_selected = -1; }
        s_panel.alignedLabel(v_row.toString(), ui.Alignment.Right);
        v_row = v_row + 1;
    }
    s_panel.end(ui.Scope.ListView);
}
```

- `v_first` is zero-based and `v_end` is exclusive. Only submit widgets for
  that range. The record data and selection stay in the application. Use
  record IDs for selection if ordering can change. The returned range is a
  snapshot with no native references.
- A clipped list returns `v_open == false` and needs no end. An open list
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
For example, with `import nuklear as ui` and a live `s_panel` context,

```meo
NativeBuffer s_name = new NativeBuffer(64);
NativeBuffer s_notes = new NativeBuffer(256);
int64 v_name = 0;
int64 v_notes = 0;
s_panel.beginInput();
s_panel.focusField(1);
s_panel.insertText("Café");
s_panel.endInput();
if (s_panel.beginWindow("Form", 480, 320)) {
    s_panel.row(32, 0, 1);
    ui.EditResult s_edit = new ui.EditResult();
    s_panel.field(1, s_name, v_name, ui.FieldMode.SingleLine, ui.InputFilter.Text, s_edit);
    v_name = s_edit.v_length;
    s_panel.row(96, 0, 1);
    s_panel.field(2, s_notes, v_notes, ui.FieldMode.Multiline, ui.InputFilter.Text, s_edit);
    v_notes = s_edit.v_length;
    s_panel.end(ui.Scope.Window);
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
  skipping clipped and disabled fields. Use `v_active` to check focus.
- `Key.Enter` commits a single line or inserts LF in multiline mode.
  `Key.Commit` commits either mode. `Key.Escape` restores the focused
  writable field's original prefix. Check `v_committed` and `v_cancelled`.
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

All five methods take a final `bool v_enabled`. Pass false to draw a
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

## Text, style and atlas

`edit(buffer, length, focus)` borrows one 1–1,024 byte `NativeBuffer` per
frame. Supply the valid UTF-8 prefix length in bytes. Use true once to put
the caret at the end. Keep the returned length and buffer for the next
frame. Only the new prefix is meaningful. The adapter edits a private copy
and validates the result before copyback. This compatibility method has
one implicit ID. Use `field` for multiple editors and explicit commit events.

The original 5 × 7 bitmaps shipped with this project use the
[repository license](../../LICENSE). They cover space, A–Z, lowercase as
capitals, digits, `! ? . , : - + / =` and é. Missing glyphs display as `?`.
`hasGlyph` checks actual coverage. `measure` rounds the total advance to
pixels at 0.75 times the current height per scalar. This is a fixed-advance
path without shaping, bidirectional layout, grapheme selection
or IME composition. `theme` changes base colors while idle. `pushStyle`
overrides text RGB and height until `end(Scope.Style)` or unwind.

* Start with `font()` at 16 pixels. `copyAtlas` writes 485 × 7 straight RGBA8
  pixels (13,580 bytes) into a caller-owned buffer. Use nearest sampling and
  clamp to edge. The leftmost cell is solid white for untextured triangles.
* To replace it, pass exactly 672 bytes to `bake` and a height of 8–64 pixels.
  Slots 0–94 represent U+0020 through U+007E. Slot 95 represents U+00E9.
  Each slot has seven rows, top to bottom, bit 4 on the left and bits 7–5
  zero. Include a visible question mark. The source borrow ends at return.
* Copy the pending atlas using its returned identity. Upload using the
  external renderer, then call `commitFont(image, uploaded)`. False discards
  the candidate. True activates it and retires the old identity. A rejected
  bake or aborted upload preserves the old font. Both atlas slots belong to
  the context. The backend releases failed uploads, retired textures once
  draws finish, and all remaining GPU objects at shutdown.

## Controls and styling

The [controls project](../../tests/fixtures/phase25d/appearance.meo) builds
a complete frame in both storage modes. Keep application values across
frames. A control returns its current value or an activation for this frame.
Open a row before submitting controls. Only end a conditional scope if it opened.

### Links, selection and popups

- `link(label, alignment, s_style)` with a caller-owned `LinkStyle`
  returns true on activation. Choose `Underline.None`, `Hover` or `Always`
  and supply three RGBA colors. The application decides what to open.
- `repeatButton(label, enabled)` fires each held frame. The next button
  uses ordinary behavior. `colorButton(rgba)` draws a clickable swatch.
  `alignedCheckbox` and `alignedRadio` take separate control and label
  alignments after the label and current value.
- `imageSelectable` and `symbolSelectable` take an icon, label, alignment
  and previous selection. Store the returned selection. `beginImageTree`
  uses a positive tree ID. For caller-owned expansion, pass the previous
  open state to `beginStateTree` or `beginImageStateTree` and retain the
  result. `beginSelectableTree` and `beginSelectableImageTree` take a caller-owned
  `TreeResult` as their last argument. Save `v_selected` even when closed. Render children and
  end `Scope.Tree` only when `v_open` is true.
- `beginSymbolPopup` and `beginImagePopup` take `Scope.Menu` or
  `Scope.Combo`, label, icon, icon-only flag, width and height. Keep a
  nonempty menu label for identity. `beginColorCombo` takes RGBA and size.
  Use 48–8,192 pixels wide and 32–8,192 high. Inside the popup use
  `popupScroll(s_scroll)` and `scrollPopupTo(x, y)` for offsets through 16,384.
  `symbolMenuItem` and `imageMenuItem` take the same arguments as the
  selectable rows. Pass true for the keyboard highlight. Activation
  dismisses the popup. Always end the open scope.
- Feed `hoverDelay` the elapsed time and previous timer, then pass its
  result to `delayedTooltip(label, timer, anchor, x, y)`. Only a ready,
  unblocked timer displays the text. For custom rows, gate
  `beginTooltip(width, anchor, x, y)` on the same timer and balance a true
  result with `end(Scope.Tooltip)`. Choose one of nine `Anchor` positions
  relative to the pointer. Offsets are signed pixels through ±8,192.

### Knobs, charts and colors

`intKnob` and `floatKnob` use the signed slider limits and tick rules.
After the step, specify the zero `Heading`, a dead angle of 0–359 degrees
and an enabled flag. Use a square row cell for the dial.

For per-point events, call `beginChart(count, bars, color, highlight)`.
On true, the first series is zero. `addChartSeries` accepts the same
arguments and returns the next index. Each of up to four series accepts
2–64 points with values 0–255. `chartPoint(index, value, s_hit)` fills a
`ChartHit` with `v_hovered` and `v_clicked`. End with `Scope.Chart`
before changing layout.

Colors are packed `RRGGBBAA`. `packColor` checks each byte.
`parseColor` accepts six or eight hex digits with an optional leading
`#`. Six digits imply opaque alpha. `colorHex(color, includeAlpha)`
returns uppercase digits. `toRgba(color, s_rgba)`, `fromRgba`, `toHsva(color, s_hsva)` and `fromHsva`
use channels from 0 to 1 including hue and alpha. `scaleColor` multiplies
RGB by 0–255, saturates and rounds, preserving alpha. While idle,
`palette` copies 32 consecutive RGBA colors from a 128-byte buffer.
Use `styleColorName(index)` for the order and `defaultStyle()` to reset.

### Texture regions, skins and cursors

Use `registerTexture(width, height)` for a texture of known size
(1–16,384 pixels per axis). `subImage(parent, x, y, width, height)`
creates a nonempty region inside it. Regions cannot nest. Both consume
one registry slot apiece. Draw batches always identify the parent.
`tintedImage(image, color)` works in a row. Drop a region with
`removeSubImage`. Unregistering its parent invalidates every region and
detaches dependent software cursors. Change registrations only while idle.

`loadCursor(kind, image, hotX, hotY)` copies cursor metadata from a sized
image or region at most 256 pixels per side. The hotspot must be inside it.
Select with `setCursor(kind)` during layout. `showCursor` controls the
Nuklear overlay. The host manages the operating system pointer separately.

`pushButtonLayout(alignment, padX, padY)` accepts 0–64 pixels of padding.
End with `Scope.ButtonLayout`. `pushImageSkin`, `pushHiddenSkin` and
`pushNineSliceSkin` replace the normal, hovered and active button backgrounds
until `end(Scope.ButtonSkin)`. For nine-slice images, supply positive
`Insets` fields set with `s_edges.assign(left, top, right, bottom)` that leave a nonempty center.
Allow space for those borders in the destination.

## Scoped controls and canvas

`pushButtonStyle(background, ink, rounding)` changes the normal button
fill, text and corner radius (0–32 pixels). Use packed RGBA and pair each
push with `end(Scope.ButtonStyle)`. Nested pushes restore in reverse order.
`clear` unwinds styles and open canvas clips after an exception.
`symbolButton` and `imageButton` accept optional label text (empty for an
icon alone) and an enabled flag. `wrappedLabel` accepts up to 1,024 UTF-8
bytes. For `chartSeries(bytes, count, series, bars)` concatenate 1–4 series
of 2–64 byte-valued samples each. Choose columns with true or lines with false.

Reserve a row and call `beginCanvas()`. On true the adapter has intersected
the cell with the panel clip. Draw relative to its top-left corner, then
call `end(Scope.Canvas)`. On false the cell was clipped and needs no end.
The adapter checks signed coordinate limits and the 128-command frame
budget before submission. The frame's ordinary text and output limits apply.

- `drawLine` takes two endpoints, thickness and RGBA. `drawRect` and
  `drawEllipse` take bounds, thickness and RGBA. Use thickness 1–32 pixels
  or zero to fill a rectangle or ellipse. Coordinates run from −8,192 to
  8,192. Widths and heights must be positive through 8,192.
- `drawPath(points, width, rgba, closed)` copies 2–32 local points, each
  encoded as two little-endian unsigned 16-bit pixel coordinates through
  8,192. Use true to join the last point to the first.
- `drawText(bounds, text, rgba)` accepts 255 UTF-8 bytes.
  `drawImage(bounds, image, tint)` takes a registered texture. White
  (4294967295) leaves the colors unchanged.
- `drawRoundedRect` adds a radius up to half the shorter side.
  `drawGradient` takes four colors clockwise from the top left.
  `drawNineSlice` takes bounds, a sized image or region, insets and tint.
- `drawArc` takes a center, radius, start and end degrees, thickness and
  color. Use increasing angles from 0 through 360. `drawTriangle` takes
  three points. Both accept zero thickness for a fill. `drawCurve` takes
  four cubic Bézier points and positive thickness.
- `fillPolygon` accepts 3–32 strictly convex vertices in the `drawPath`
  format. Omit the repeated closing point. Outside a canvas use
  `divider(color, rounded)` in a thin row for a horizontal rule.

## Scalable stroke fonts

The adapter uses the repository's original rasterizer and a caller-supplied
monospaced stroke face. The bitmap and demonstration strokes use the
[repository license](../../LICENSE). The pin's optional TrueType baker,
embedded font and compressed font loaders remain disabled. This avoids
shipping an extra face or parsing untrusted font files. Supply glyphs you
have permission to use and redistribute. For TTF or OTF captions use
[OpenType lines](#opentype-lines).

`bakeStrokes(data, first, count, fallback, height)` rasterizes 1–96
consecutive Unicode scalars at 8–64 pixels. Start at U+0020 or above,
avoid surrogates and supply a visible fallback scalar in the range. Each
glyph starts with a byte giving the number of segments (1–32), then
four bytes per segment for x0, y0, x1, y1. Coordinates 0–255 span the
cell from the top left. Zero segments means a blank. A count of 255
marks a missing glyph. No trailing bytes are accepted. The
[consumer](../../tests/fixtures/phase25d/consumer.meo) shows the complete
copy and commit sequence. Rebake at the desired size for a new resolution.

Query `atlasWidth(image)` and `atlasHeight(image)` for the active or
pending image. A vector atlas uses 16 columns and a reserved white cell,
up to 1024 × 448 RGBA8 pixels (1,835,008 bytes) per slot. A replacement
temporarily retains both slots. Rejecting it frees the candidate. A
successful commit frees the previous pixels. The input borrow ends at
return. The SDL session's `useStrokes` handles upload and commit.

Bitmap and stroke text advances by scalar in logical order. There is no script shaping,
bidirectional reordering or grapheme-aware cursor motion. SDL composition
is a separate preview. IME candidate positioning remains host work.

## OpenType lines

The optional [typography package](../../packages/typography/src/typography/api.meo)
renders a single horizontal line from a caller-supplied TTF or OTF outline
font. Use it for captions and read-only content. It resolves directional
runs and scripts with SheenBidi, shapes with HarfBuzz and rasterizes the
positioned glyphs into one image. It leaves the original string in logical
order. `Font.fallback` copies a second face. A missing glyph triggers a
retry of the whole script span in that face. See [editable text](#editable-opentype-text)
for the separate paragraph editor and fixed-size widget grid.

On each desktop host, put the three source archives in `dist/phase25text`
using the filenames below. Use the GitHub tag archives, including the
version prefix on the SheenBidi tag. The [offline builder](../../packages/typography/prepare.py)
checks all SHA-256 digests and stages a new directory with the upstream
license files. It requires C++17 headers for Clang and an archiver.
Windows uses the installed Meo toolchain. Linux and macOS use host tools.
Windows and Linux link the provider statically. On macOS, copy the staged
`sdk/libmeotext.dylib` next to each executable, including debug builds.

| Source | Cache filename | License |
| --- | --- | --- |
| [HarfBuzz 15.2.0](https://github.com/harfbuzz/harfbuzz/archive/refs/tags/15.2.0.tar.gz) | `harfbuzz-15.2.0.tar.gz` | Old MIT |
| [SheenBidi 3.1.0](https://github.com/Tehreer/SheenBidi/archive/refs/tags/v3.1.0.tar.gz) | `SheenBidi-3.1.0.tar.gz` | Apache 2.0 |
| [utf8proc 2.10.0](https://github.com/JuliaStrings/utf8proc/archive/refs/tags/v2.10.0.tar.gz) | `utf8proc-2.10.0.tar.gz` | MIT and Unicode data notices |

```text
python -B packages/typography/prepare.py --compiler dist/meo.exe --cache dist/phase25text myapp/vendor/typography
python -B tests/harness/phase25text.py --compiler dist/meo.exe --cache dist/phase25text
```

Use the path to the installed compiler on your host. Add
`typography = { path = "vendor/typography" }` under `[dependencies]`.
Use a trusted font you have permission to distribute. No font is bundled.
The [Meo project](../../tests/fixtures/phase25text/main.meo) uses three
test faces from the pinned HarfBuzz source in a temporary directory.
Pass `--vendor applications/workbench/vendor` to the test with matching
[staged GUI packages](workbench.md) to run the
[Nuklear caption example](../../tests/fixtures/phase25text/label.meo) too.

```meo
// With import typography as ty; and import std.filesystem;
NativeBuffer s_file = new NativeBuffer(1048576);
int64 v_n = filesystem.readBytes("Amiri-Regular.ttf", s_file);
ty.Font s_face = new ty.Font(s_file, v_n);
ty.Line s_line = new ty.Line();
s_face.render("abc سلام 123", 36, ty.Direction.Auto, s_line);
NativeBuffer s_rgba = new NativeBuffer(s_line.v_width * s_line.v_height * 4);
s_face.copyPixels(s_line, s_rgba);
s_face.close();
```

`Font` copies up to 16 MiB of input and releases its resources on close
or scope exit. Use one owner per active line. `render` accepts 1–1024 UTF-8
bytes, excluding control characters and line separators, at 8–128 pixels
per em. Choose `Auto`, `LeftToRight` or `RightToLeft` for paragraph direction.
The limit is 2048 glyphs and 4096 × 512 pixels. Width includes advances
and overhang. Baseline counts pixels from the top. `clusterAt(line, index)`
maps a visual glyph index to a logical UTF-8 byte offset. Multiple glyphs
can share one offset. A successful replacement expires prior line IDs.
Failed renders preserve the old image. A small destination stays untouched.
`TextError` reports the operation and a code for invalid input (−1),
capacity (−2), font or rendering failure (−3), expired or closed (−4)
or missing glyph (−5).

`copyPixels` writes top-down white RGBA8 with straight alpha and returns
the byte count. Budget up to 2 MiB per alpha mask, two during replacement,
and up to 8 MiB for caller-owned RGBA pixels, plus font and shaping storage.
Upload while the session is idle, display with `image` at the measured size
or tint with `drawImage`, then `remove` the image when idle. Keep the copy
or render again to upload after renderer loss.

## Editable OpenType text

Use [the composer](../../applications/lettering/src/lettering/main.meo) for
a working example. Create a [GUI starter](gui-starter.md) called `lettering`.
Replace its `src/lettering/main.meo` with the example and add the typography
dependency described above. Launch with `meo run -- regular.otf backup.ttf`
or `./gui.sh run -- regular.otf backup.ttf` on Linux.
The example expects printable Latin glyphs including a visible question mark.
The test uses Source Sans Pro and Amiri.

* For ordinary controls call `Font.grid` and then `Session.useGrid` while idle.
  Use a contiguous range of 1–96 scalars, a visible fallback in that range
  and a cell size of 8–64 pixels. Allocate exactly
  `16 * (count / 16 + 1) * size * size * 4` bytes using integer division.
  Cell zero is reserved. The session copies the atlas. The headless
  equivalent is `bakeGrid` followed by the normal font upload and commit.
  Standard controls keep fixed advances and scalar navigation.
* For shaped editing use one `Font` per editable paragraph. Call `edit` with
  a command and a caller-owned RGBA buffer of at least `width * height * 4`
  bytes. Width is 16–1024, size is 8–64 and height is size through 512 pixels.
  The buffer and edit state are published after layout succeeds. A rejected
  edit leaves the prior text available. `value(false)` copies the logical
  string and `value(true)` copies the selection for clipboard use.
* Use `Preedit` for the temporary IME image, including an empty preview to
  cancel it. Only send `Insert` for committed text. Shift extends selection.
  Left and right follow visual order, up and down seek the nearest column,
  and pointer coordinates are local to the image. The returned caret and
  anchor are UTF-8 byte offsets. Undo and redo retain eight changes.
* A paragraph holds up to 256 UTF-8 bytes. Wrapping uses utf8proc grapheme
  boundaries. There are no explicit newlines, word-boundary guarantees,
  scrolling or color emoji. Carets inside ligatures divide the advance
  evenly. Native IME candidate placement and physical input still require
  the [device checks](workbench.md#device-and-release-checklist).

Run the entry-point check against matching staged packages.

```text
python -B tests/harness/phase25_workflows.py --compiler dist/meo.exe --vendor applications/workbench/vendor
```

## Backend consumption

Register up to 32 external images and regions combined while idle. Keep a renderer-side map from
positive image IDs to textures, including the active font. Use `image` with a
registered value and `unregisterImage` after clearing the last referencing
frame. Contexts reject foreign tokens. IDs are process-local and never reused.
The backend owns the texture and all copied buffers. Snapshot counts remain
values after expiry. Live access always validates the token.

| Copy or lookup | Format |
| --- | --- |
| `copyVertices` | 20 bytes per vertex. Native float32 x, y at offsets 0, 4 in top-left pixel coordinates. Normalized u, v at 8, 12. RGBA8 at 16. |
| `copyIndices` | Four bytes per absolute unsigned vertex index in native order. Draw triangles in groups of three. |
| `batch(s_frame, index, s_batch)` | Zero-based draw order, image ID, first index and count in elements, and clip x, y, width, height. Intersect with framebuffer bounds before drawing. |

Allocate from the returned counts. Copies return bytes written and leave
undersized destinations unchanged. The adapter checks triangle counts,
index bounds, command ranges and image identities before publishing a frame.
The backend can use its own copies after clearing if it also retains the
corresponding textures and batch values.

## Storage and verification

Both modes use a bounded 262,144-byte arena and 1,703,936 output bytes
(128 KiB commands, 1 MiB vertices, 512 KiB indices). The Meo owner explicitly
acquires its storage before opening the context. Native hosts can instead
use [mn_fixed](../../packages/nuklear/native/storage.h) with an exclusive
16-byte-aligned span of at least `mn_fixed_size()` (1,966,080 bytes).
Keep it alive through `mn_drop` then `mn_release`. Release the span yourself.
The adapter never retains a borrowed Meo buffer as an arena.

| Storage mode | Tracked native allocations for open and one conversion | Peak requested native bytes |
| --- | --- | ---: |
| Fixed | 2 at construction, no allocation during conversion | 2,032,711 |
| Dynamic | 3 at construction, 1 per conversion freed at clear | 2,032,696 |

Dynamic mode uses paired allocation and release hooks for whole blocks.
It keeps the same frame limits. Reserving the workspace before entering
Nuklear avoids relying on recovery from failure partway through native panel
creation. The counts include the 66,576-byte owner, both bitmap slots and
the 40-byte storage descriptor. Fixed mode includes 15 bytes for alignment.

Run the [manual harness](../../tests/harness/phase25d.py) from the repository root

```text
python -B tests/harness/phase25d.py --compiler dist/meo.exe --header dist/phase15.1/inputs/nuklear.h
```

It creates a CLI project, builds the demo, [controls project](../../tests/fixtures/phase25d/appearance.meo),
[interaction checks](../../tests/fixtures/phase25d/interaction.meo)
and [consumer](../../tests/fixtures/phase25d/consumer.meo),
runs `meo check`, runs release through `meo run`, launches debug and verifies rollback after a
configuration mismatch. The [native replay](../../tests/fixtures/phase25d/probe.c)
uses the [15.8 cases](../../tests/fixtures/nuklear158/main.meo) for one click,
`aé` (61 C3 A9), collapse, reopen and rejected input. The 25F.1 cases
cover column bounds after resize, selection and deselection, clipping,
scroll retention, shrinking data, empty lists and recovery after widget
exhaustion. The 25F.2 cases check focus across layout changes, selection,
UTF-8 replacement and rollback, read-only and disabled fields, filters,
numeric limits and precision, and RGBA picking. The 25F.3 and 25F.4
cases open two windows, move focus, preserve minimums in a narrow panel,
replay a context click and Escape, unwind nested styles and reject
the 129th canvas command. Font tests deny a candidate allocation,
retry, replace the active face and drop a context with both slots live.
The chart, image and tooltip reference produces six batches, 140 vertices
and 210 indices
in both modes. This harness uses synthetic input without a display, GPU
upload or mobile host. The [SDL replay](workbench.md#verification-and-limits)
checks keyboard and clipboard routing separately with dummy video.

| Host | Build and link | Release and debug launch | Interaction | Cleanup |
| --- | --- | --- | --- | --- |
| Windows x64 | Pass | Pass | Pass | Both ledgers zero |
| WSL Linux x64 | Pass | Pass | Pass | Both ledgers zero, ASan and UBSan clean |
| macOS arm64 (experimental) | Pass | Pass | Pass | Both ledgers zero, ASan and UBSan clean |

The [tracked Meo scenario](../../tests/fixtures/phase25d/lifetime.meo)
counts managed allocation attempts and tests each site under single and
persistent failure. Before the move to caller-owned classes it peaked
at 26,462 managed bytes and exercised 191 sites (382 runs).
The native denial tests ran
16 cases directly and 20 through the Meo owner,
including partial construction, conversion, font baking and clean retry. All tracked
blocks and bytes returned to zero. Native counters cover adapter allocations
including the bounded arenas. They exclude allocator overhead, runtime and
OS internals and any external renderer. Windows used the ledgers without
sanitizers.
