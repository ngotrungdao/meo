# Nuklear rendering and storage

> **Status:** current · **Authority:** usage guide · **Owner:** applications

## Text, style and atlas

`edit(buffer, length, focus)` borrows one 1–1,024 byte `NativeBuffer` per
frame. Supply the valid UTF-8 prefix length in bytes. Use true once to put
the caret at the end. Keep the returned length and buffer for the next
frame. Only the new prefix is meaningful. The adapter edits a private copy
and validates the result before copyback. This compatibility method has
one implicit ID. Use `field` for multiple editors and explicit commit events.

The original 5 × 7 bitmaps shipped with this project use the
[repository license](../../../LICENSE). They cover space, A–Z, lowercase as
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

The [controls project](../../tests/integration/graphics/nuklear/appearance.meo) builds
a complete frame in both storage modes. Keep application values across
frames. A control returns its current value or an activation for this frame.
Open a row before submitting controls. Only end a conditional scope if it opened.

### Links, selection and popups

- `link(label, alignment, styleOwner)` with a caller-owned `LinkStyle`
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
  `TreeResult` as their last argument. Save `selectedValue` even when closed. Render children and
  end `Scope.Tree` only when `openValue` is true.
- `beginSymbolPopup` and `beginImagePopup` take `Scope.Menu` or
  `Scope.Combo`, label, icon, icon-only flag, width and height. Keep a
  nonempty menu label for identity. `beginColorCombo` takes RGBA and size.
  Use 48–8,192 pixels wide and 32–8,192 high. Inside the popup use
  `popupScroll(scroll)` and `scrollPopupTo(x, y)` for offsets through 16,384.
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
2–64 points with values 0–255. `chartPoint(index, value, hit)` fills a
`ChartHit` with `hovered` and `clicked`. End with `Scope.Chart`
before changing layout.

Colors are packed `RRGGBBAA`. `packColor` checks each byte.
`parseColor` accepts six or eight hex digits with an optional leading
`#`. Six digits imply opaque alpha. `colorHex(color, includeAlpha)`
returns uppercase digits. `toRgba(color, rgba)`, `fromRgba`, `toHsva(color, hsva)` and `fromHsva`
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
`Insets` fields set with `edgesOwner.assign(left, top, right, bottom)` that leave a nonempty center.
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
[repository license](../../../LICENSE). The pin's optional TrueType baker,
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
[consumer](../../tests/integration/graphics/nuklear/consumer.meo) shows the complete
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
python -B meow/packages/typography/prepare.py --compiler dist/meo.exe --cache dist/phase25text myapp/vendor/typography
python -B tests/language/text/text.py --compiler dist/meo.exe --cache dist/phase25text
```

Use the path to the installed compiler on your host. Add
`typography = { path = "vendor/typography" }` under `[dependencies]`.
Use a trusted font you have permission to distribute. No font is bundled.
The [Meo project](../../../tests/language/text/text/main.meo) uses three
test faces from the pinned HarfBuzz source in a temporary directory.
Pass `--vendor meow/applications/workbench/vendor` to the test with matching
[staged GUI packages](workbench.md) to run the
[Nuklear caption example](../../../tests/language/text/text/label.meo) too.

```meo
// With import typography as ty; and import std.filesystem;
own NativeBuffer fileOwner = new NativeBuffer(1048576);
weak NativeBuffer fileView = fileOwner;
int64 nValue = filesystem.readBytes("Amiri-Regular.ttf", fileView);
own ty.Font faceOwner = new ty.Font(fileView, nValue);
own ty.Line line = new ty.Line();
weak ty.Line lineView = &line;
faceOwner.render("abc سلام 123", 36, ty.Direction.Auto, lineView);
own NativeBuffer rgba = new NativeBuffer(line.widthValue * line.heightValue * 4);
weak NativeBuffer rgbaView = rgba;
faceOwner.copyPixels(lineView, rgbaView);
faceOwner.close();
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
a working example. Create a [GUI starter](gui.md) called `lettering`.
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
python -B tests/stdlib/packages/packages_workflows.py --compiler dist/meo.exe --vendor meow/applications/workbench/vendor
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
| `batch(frameOwner, index, batchOwner)` | Zero-based draw order, image ID, first index and count in elements, and clip x, y, width, height. Intersect with framebuffer bounds before drawing. |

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

Run the [manual harness](../../tests/integration/graphics/nuklear.py) from the repository root

```text
python -B meow/tests/integration/graphics/nuklear.py --compiler dist/meo.exe --header dist/phase15.1/inputs/nuklear.h
```

It creates a CLI project, builds the demo, [controls project](../../tests/integration/graphics/nuklear/appearance.meo),
[interaction checks](../../tests/integration/graphics/nuklear/interaction.meo)
and [consumer](../../tests/integration/graphics/nuklear/consumer.meo),
runs `meo check`, runs release through `meo run`, launches debug and verifies rollback after a
configuration mismatch. The [native replay](../../tests/integration/graphics/nuklear/probe.c)
uses the [15.8 cases](../../tests/integration/graphics/nuklear158/main.meo) for one click,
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

The [tracked Meo scenario](../../tests/integration/graphics/nuklear/lifetime.meo)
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

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
