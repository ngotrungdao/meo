# Standard library revision 56 — Wave A

> **Status:** current · **Authority:** package usage · **Owner:** standard library

Revision 56 adds four explicit imports. The [installed project fixture](../../tests/fixtures/phase22/wave.meo)
exercises them together. The [test harness](../../tests/harness/phase22_tests.py)
also compares debug and release programs with independent calendar and binary vectors.

## Conventions for package authors

- Prefer value inputs and returned values for numbers and calendar data. Construct
  managed owners in the caller. Borrow a buffer only for the duration of a call.
  Never retain its address. A copied string is an independent value.
- Sizes, limits and error offsets below are in bytes unless otherwise specified.
  Lengths are nonnegative. A caller-provided limit includes padding and escapes.
  A destination is caller-owned. These APIs replace a prefix, never append or
  resize it. The returned count identifies the valid prefix. The suffix stays
  untouched. For append APIs name the operation explicitly and document partial
  writes, aliasing and retry behavior.
- Check ranges before allocation or mutation. Stage fallible decoding and OS
  output in private storage before copying into the destination. On rejection
  the original destination remains unchanged. Do not infer this guarantee for
  older streaming I/O APIs. In-place shuffle mutates an existing integer list.
- Use a package exception for invalid inputs and provider failures. Preserve
  ordinary checked arithmetic and allocation failures. Do not turn them into
  a default result or silently truncate output. Release temporary storage on
  every exit. Avoid hidden mutable global state.

## Mathematics

[std.math](../../stdlib/math/src/math/api.meo) uses signed 64-bit integers
and binary64 floating-point values. Convert narrower inputs explicitly.
Functions with the same arity use distinct names for integer operations.

| Inputs | Operations |
| --- | --- |
| int64 | `absInt`, `signInt`, `minInt`, `maxInt`, `clampInt`, `gcd`, `lcm`, `integerSqrt` |
| float64 | `abs`, `sign`, `min`, `max`, `clamp`, `copySign`, `floor`, `ceil`, `round`, `trunc` |
| Powers and logs | `sqrt`, `cbrt`, `pow`, `exp`, `exp2`, `log`, `log2`, `log10` |
| Angles in radians | `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2(y, x)` |
| Other | `hypot`, `lerp`, `near`, `isFinite`, `isNaN`, `isInfinite`, `v_pi`, `v_tau`, `v_e` |

`integerSqrt` returns the floor for nonnegative inputs. GCD and LCM are
nonnegative, including zero for two zeros. Unrepresentable magnitudes such
as the absolute value of the minimum int64 raise `MathError`. Reversed clamp
bounds also raise it. `round` rounds halfway cases away from zero.
`near(a, b, tolerance)` uses absolute error and a finite nonnegative tolerance.
Nonfinite operands compare false. Classification functions accept nonfinite
values. Other floating operations reject nonfinite arguments or results with
`MathError`. The [host math adapter](../../stdlib/math/native/meo_math.h)
uses the platform math library. Allow for last-bit differences across hosts.

## Time

[std.time](../../stdlib/time/src/time/api.meo) uses milliseconds. Read
`monotonic()` before work and `elapsed(start)` afterwards. A monotonic tick count
has a host-specific origin. Never persist it as wall time. Clock resolution
can be coarser than a millisecond and short operations may measure zero.

```meo
import std.time;
import std.console { print };

void main() {
    int64 v_stamp = time.parseIso("1970-01-01T05:30:00+05:30");
    print(time.formatIso(v_stamp, 0));
}
```

This prints `1970-01-01T00:00:00.000Z`. `now()` produces a signed Unix
timestamp. Use `seconds`, `plus`, `add` and `between(start, end)` for checked
duration arithmetic. Ticks, timestamps and durations use `int64` milliseconds.
Pass a caller-owned `time.DateTime` to `atOffset(stamp, minutes, s_local)`.
Use `timestamp(s_local)` for the reverse conversion. Read the date and clock
fields directly on the object. `v_offsetMinutes` is signed and ranges up to
14 hours in either direction. `addDays(s_date, days, s_result)`, `isLeapYear` and `daysInMonth` use
the proleptic Gregorian calendar. Calendar conversion accepts years 1–9999.
Validate user-constructed fields through conversion before relying on them.

The ISO 8601 profile requires YYYY-MM-DD, uppercase T, hours, minutes and
seconds, optionally one to three fractional digits, and uppercase Z or a
signed HH:MM offset. Formatting emits three fractional digits and Z for
zero offset. Named time zones, daylight-saving rules and leap seconds are
outside this profile. Invalid calendar fields, syntax and clock failures
raise `TimeError`. Checked integer arithmetic still applies at extreme values.

## Randomness

[std.random](../../stdlib/random/src/random/api.meo) separates replayable
sampling from [OS randomness](../../stdlib/random/native/meo_random.h).

```meo
random.Generator s_rng = new random.Generator(0);
int64 v_die = s_rng.nextInt(1, 7);
```

The generator uses two multiplicative sequences with moduli 2147483563
and 2147483399 and multipliers 40014 and 40692. The initial states are
one plus the nonnegative seed remainder modulo each modulus minus one.
A fresh seed of zero followed by a 12-byte `fill` gives
`03DD875E4873698129368516`. This generator is for reproducibility only.
Use one owner per sequence. `nextInt(lo, hi)` uses rejection sampling on
a half-open interval. `nextFloat64()` returns a value in [0, 1).
`nextBool()` returns a Boolean. `sample` and Fisher–Yates `shuffle` operate
on int64 lists. Empty sampling and reversed or empty ranges raise `RandomError`.

Use `secureBytes(s_out, n)` for OS-provided bytes. Each call is limited to
16 MiB and destination capacity. It stages output and raises `RandomError`
on invalid size or provider failure. It never substitutes deterministic bytes.
The providers are Windows BCrypt, Linux getrandom and macOS arc4random_buf.
These are ordinary buffers with deterministic release, without a guaranteed
memory wipe.

## Encoding

[std.encoding](../../stdlib/encoding/src/encoding/api.meo) accepts arbitrary
bytes including zero. Encoders read the first n bytes. The last argument is
the maximum ASCII output size. Decoders return the number of bytes written.

| Encode | Decode | Format |
| --- | --- | --- |
| `hex(s_src, n, limit)` | `decodeHex(text, s_out)` | Uppercase output, either case accepted, complete pairs required |
| `base64(s_src, n, false, limit)` | `decodeBase64(text, false, s_out)` | Standard alphabet with required padding |
| `base64(s_src, n, true, limit)` | `decodeBase64(text, true, s_out)` | URL-safe alphabet without padding |
| `percent(s_src, n, limit)` | `decodePercent(text, s_out)` | Escape all but ASCII letters, digits and - . _ ~ |

Both Base64 modes reject whitespace, the other alphabet, malformed padding
and nonzero unused bits. Percent decoding preserves literal plus signs.
`EncodingError` carries a reason and a zero-based byte offset. Use
[std.bytes.Cursor](../../stdlib/bytes/src/bytes/api.meo) for unsigned
fields one through eight bytes wide with explicit byte order. Use
`std.text.decodeUtf8` when decoded bytes must be valid text.
