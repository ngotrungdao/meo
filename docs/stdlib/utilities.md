# Math, time, randomness and command tools

> **Status:** current · **Authority:** package API · **Owner:** standard library

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Keep option presence explicit for CLI defaults and repeated options. Avoid substituting an empty string for omission. The earlier examples below describe the Phase 47 baseline.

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
| Other | `hypot`, `lerp`, `near`, `isFinite`, `isNaN`, `isInfinite`, `pi`, `tau`, `e` |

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
// stdout: 1970-01-01T00:00:00.000Z
import std.time;
import std.console { print };

void main() {
    int64 stampValue = time.parseIso("1970-01-01T05:30:00+05:30");
    print(time.formatIso(stampValue, 0));
}
```

This prints `1970-01-01T00:00:00.000Z`. `now()` produces a signed Unix
timestamp. Use `seconds`, `plus`, `add` and `between(start, end)` for checked
duration arithmetic. Ticks, timestamps and durations use `int64` milliseconds.
Pass a caller-owned `time.DateTime` to `atOffset(stamp, minutes, local)`.
Use `timestamp(local)` for the reverse conversion. Read the date and clock
fields directly on the object. `offsetMinutes` is signed and ranges up to
14 hours in either direction. `addDays(date, days, resultOwner)`, `isLeapYear` and `daysInMonth` use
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
own random.Generator rng = new random.Generator(0);
int64 die = rng.nextInt(1, 7);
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

Use `secureBytes(outOwner, n)` for OS-provided bytes. Each call is limited to
16 MiB and destination capacity. It stages output and raises `RandomError`
on invalid size or provider failure. It never substitutes deterministic bytes.
The providers are Windows BCrypt, Linux getrandom and macOS arc4random_buf.
These are ordinary buffers with deterministic release, without a guaranteed
memory wipe.

## Commands, tests and logs

Declare commands, flags and options on a fresh [cli.Parser](../../stdlib/cli/src/cli/api.meo).
Use parse() for process arguments or parseArgs for a list. Options take a
long name, optional short spelling (empty to omit), required and repeatable
flags. Use `optionDefault` to declare a default. `count` counts explicit occurrences.
Use `hasValue(name, 0)` to test availability and `valueOr(name, 0, fallback)` to retrieve it. Use --name=-2 for a leading dash, -- for literal arguments
and -h or --help for help. Short options are separate tokens. The harness
compares a generate-support invocation with meo-bind. Its specialized grammar
remains independent.

[Testing helpers](../../stdlib/testing/src/testing/api.meo) throw AssertionError
with details in message. Use expectThrows for an arbitrary application
exception or a typed catch for a specific failure. Allocation and assertion
errors propagate through expectThrows. fixture runs setup and body in one
owned temporary directory. withTemp runs only the body. Both release the
tree on return or exception. Keep files and handles scoped to that call.

[Logger](../../stdlib/log/src/log/api.meo) filters by minimum level and writes
one synchronous JSON line with UTC timestamp per event. Pass a
`List<embed log.Field>` of fields created with `new log.Field(key, value, sensitive)`.
The byte limit
includes LF. Sensitive field values become [redacted] before encoding.
Keys, ordinary values and messages are public. Avoid secrets in these.
Console output flushes on write. A file destination requires a single writer,
creates a missing file and closes each write. Errors propagate. A failed
append can leave a partial line. There is no automatic retry, rotation or
power-loss durability guarantee.

---

[Standard library](README.md) · [Documentation index](../README.md)
