# Importing C declarations

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Keep borrowed and owned pointer contracts intact. Resolve guarded input values before native calls. The earlier examples below describe the Phase 47 baseline.

## Supported declarations

The compiler parses external
declarations, checks unsafe calls, validates supplied headers and native-library
providers, emits C, and links native executables on Windows and experimental
Linux targets. External scalar declarations support all signed and unsigned
fixed-width integers with matching C `intN_t`/`uintN_t` types, `bool` with C
`_Bool`, `float32`/`float64` with C `float`/`double`, and non-null `char4` as
C `uint32_t`. The same supported scalar mappings are available to the
experimental Apple Silicon macOS native build paths. `c_in` and `c_inout`
also borrow fixed-width integer, `float32`, `float64`, and `char4` scalar
locals as synchronous C pointers. Focused scalar, struct, and `char4` paths
have been validated on Windows x64, WSL Linux x86-64, and Apple Silicon macOS;
this is not full C ABI certification. Scoped C structs support the C integer
aliases below, fixed-width integer, `bool`, and non-null `char4` fields,
alongside `float32`, `float64`, opaque native pointer fields, borrowed
`cstring`/C `const char *` fields exposed as `NativeConstPtr`, nested
by-value native C struct fields and [fixed arrays](native-types.md#fixed-arrays-in-c-records). Opaque native pointers, call-scoped C strings,
native buffers, local owned native resources, typed list/`NativeBuffer` array
borrows, and explicit type-erased `c_ptr` pointer results and pointer-to-pointer
parameters are also supported. Explicit `NativeResource` transfers with
binding-declared result policies are supported as described below; they do not
provide general ownership transfer. The remaining
scope and native contracts are qualified below.
Borrowed `const char *` returns are supported as nullable `NativeConstPtr` values,
not automatic strings. Imported `c_borrow` scalar pointer results are copied
into nullable Meo values as described [below](native-types.md#borrowed-scalar-results).
There is no generic by-value nullable primitive C ABI; other conventions
require an API-specific wrapper/conversion. Nullable scalar by-value
arguments and exported nullable scalar types remain unsupported. Imported
nullable scalar `c_in`/`c_inout` parameters are supported as described in the
[scoped pointer contract](native-types.md#scoped-pointers-to-scalar-values). Nullable
value-type struct fields, automatic owned-string conversion, callbacks,
exported C struct-by-value ABI, general ownership transfer beyond the typed
`c_owned`/`c_owned_out` contracts (including their implemented conditional
output predicates), and forms beyond the narrow explicit native transfer
contracts remain unsupported or future work.

An external declaration names a precompiled C function, and each call requires an explicit unsafe block:

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" int64 add(int64 aValue, int64 bValue);

void main() {
    unsafe {
        int64 resultValue = add(1, 2);
        print(resultValue);
    }
}
```

External declarations are module-private, non-generic, fixed-arity top-level
functions using the platform's default C calling convention. Other modules
use ordinary public Meo wrappers. Every call still requires `unsafe`.

### Explicit C binding names

Use `as` after the local record name or the parameter
list of an imported function. This decision changes only the spelling of
an import. It adds no ownership, call conversion or export ABI.

```meo
extern "C" struct Point as "VendorPoint" { c_int xValue as "x"; }
extern "C" struct Pair as "struct VendorPair" { Point firstValue as "first"; }
extern "C" c_int readPoint(Point p) as "vendor_read";
```

- Without `as` the function name is the exact C symbol and a record
  name denotes the corresponding `struct` tag. Both must be portable
  ASCII C identifiers.
- With `as` the local name follows Meo rules. The quoted C function
  name is a portable C identifier. For records, `"VendorPoint"` uses
  the header typedef, including a chain ending at an anonymous struct.
  `"struct VendorPair"` uses the named tag. Use exactly one separating
  space. Arbitrary C expressions, pointers and escaped names are invalid.
- Meo lookup and rename use the local name. Native selection, linked symbol
  lists, header checking, calls and releases use the C spelling. Two
  declarations of one C function must agree on the complete contract.
  An explicit alias cannot introduce a second binding for that symbol
  in its module or a competing declaration in another package.
- Use one binding per C record identity. Duplicate tags, duplicate typedef
  names and incompatible declarations fail. Clang also checks whether
  distinct typedefs name the same record. A declaration ending in `;`
  is opaque and usable only through the supported pointer forms. A record
  passed by value needs a complete matching header definition. For
  an opaque typedef, the header author remains responsible for its hidden
  representation. Meo checks the declared pointer signature and never
  inspects the hidden layout.
- Use a [C adapter](README.md)
  when a vendor representation has no direct Meo layout.

Non-null fixed-width integers map to their corresponding C `int8_t`, `int16_t`,
`int32_t`, `int64_t`, `uint8_t`, `uint16_t`, `uint32_t`, and `uint64_t`
types. `bool` maps to C `_Bool`; `float32` and `float64` map to `float` and
`double`. Non-null `char4` maps to C `uint32_t`, not C `char` or `wchar_t`;
supplied-header validation requires the matching `uint32_t` signature.
`NativePtr` maps to C `void *`, and `NativeConstPtr` maps to C `const void *`;
their null values map to null C pointers,
and `void` is allowed as a result. Nullable Meo primitive arguments/results
are deliberately not mapped to one generic C representation. C APIs encode
optionality individually (for example with a pointer, sentinel, or explicit
struct), so crossing that boundary requires an API-specific wrapper/conversion
using the actual C convention. The explicit `c_borrow` result form below
handles one such pointer convention; direct nullable-scalar arguments and
exports and a generic generated option struct remain out of scope.
External declarations may use `cstring` for a C `const char *` result
(represented by a nullable `NativeConstPtr`), or a C `const char *` parameter.
External parameters may also use
`nativebuffer` for C `void *`, or `const nativebuffer` for C `const void *`.
Supplied-header validation checks the declared C signature against these
mappings; the declaration and header must agree. A C function's `char4`
result is checked after the native call. In a generated application, an
invalid scalar triggers the existing fatal runtime cleanup and diagnostic
`MEO invalid Unicode scalar from native function`. If that call occurs while
an exported-library function is executing, the fatal boundary instead returns
`MEO_FATAL` and poisons that context; destroy the context rather than reusing
it. For exported-library `char4` arguments, an invalid scalar is rejected
with `MEO_INVALID_ARGUMENT` before Meo is entered. This leaves result and
error outputs unchanged and the context reusable. Nullable primitive argument
and direct result declarations, including `char4?`, are not accepted.
`c_borrow` results use an explicit pointer convention instead. Other C
optionality conventions require a wrapper/conversion. Scalar `c_in`/`c_inout`
borrows and typed byte-array views are described below. Opaque `NativePtr` remains
nullable, with null represented as C `NULL`. Calls are direct and positional
only, with no default arguments or callable values. Arguments evaluate left
to right. Native calls are synchronous on the calling thread; bounded-worker
integration is later work.

The following C integer aliases are accepted as external function parameters
and results, as `c_in`/`c_inout` and `c_borrow` pointee types, and as `extern "C" struct` fields.
They are ABI declaration types,
not ordinary Meo value types.
The generated declaration retains the exact C type shown; supplied-header
validation checks that type, not just its size.

| Meo alias | Exact C type | Meo parameter and result type | Checked argument range |
| --- | --- | --- | --- |
| `c_char` | `char` | `int64` | `CHAR_MIN` through `CHAR_MAX` |
| `c_signed_char` | `signed char` | `int64` | `SCHAR_MIN` through `SCHAR_MAX` |
| `c_unsigned_char` | `unsigned char` | `uint64` | 0 through `UCHAR_MAX` |
| `c_short` | `short` | `int64` | `SHRT_MIN` through `SHRT_MAX` |
| `c_unsigned_short` | `unsigned short` | `uint64` | 0 through `USHRT_MAX` |
| `c_int` | `int` | `int64` | `INT_MIN` through `INT_MAX` |
| `c_unsigned_int` | `unsigned int` | `uint64` | 0 through `UINT_MAX` |
| `c_long` | `long` | `int64` | `LONG_MIN` through `LONG_MAX` |
| `c_unsigned_long` | `unsigned long` | `uint64` | 0 through `ULONG_MAX` |
| `c_long_long` | `long long` | `int64` | `LLONG_MIN` through `LLONG_MAX` |
| `c_unsigned_long_long` | `unsigned long long` | `uint64` | 0 through `ULLONG_MAX` |
| `c_size_t` | `size_t` | `uint64` | 0 through `SIZE_MAX` |
| `c_ptrdiff_t` | `ptrdiff_t` | `int64` | `PTRDIFF_MIN` through `PTRDIFF_MAX` |
| `c_intptr_t` | `intptr_t` | `int64` | `INTPTR_MIN` through `INTPTR_MAX` |
| `c_uintptr_t` | `uintptr_t` | `uint64` | 0 through `UINTPTR_MAX` |
| `c_intmax_t` | `intmax_t` | `int64` | `INTMAX_MIN` through `INTMAX_MAX` |
| `c_uintmax_t` | `uintmax_t` | `uint64` | 0 through `UINTMAX_MAX` |

Signed aliases use the Meo `int64` source/result range
`-9223372036854775808` through `9223372036854775807`. Unsigned aliases use the
Meo `uint64` source/result range `0` through `18446744073709551615`; a signed
`int64` argument is also accepted when it is nonnegative, and is checked
before conversion. Each argument is additionally limited by the target-C
range shown in the table. The target's limits (including plain `char`
signedness) are used; a target C range wider than the mapped Meo `int64` or
`uint64` range is unsupported for conversions that must represent native
results in Meo values. External `c_int` results check for an unsupported wider
target type; an unrepresentable result fails after the native call, so native
side effects have already occurred. Most struct field conversions also guard
wider types, but `c_int` and `c_size_t` field writes do not; do not use these
field mappings on a wider target. An unrepresentable `c_size_t` result fails
after the native call, so native side effects have already occurred. Guard
failures use normal fatal cleanup.
Values outside the actual target C type's range fail before the native call. Header validation checks
the declared parameter and result types against these exact C types, not just
their sizes.
For typedef-based types, the supplied target header must make the declarations
visible (normally `<stddef.h>` for `size_t` and `ptrdiff_t`, and `<stdint.h>`
for `intptr_t`, `uintptr_t`, `intmax_t`, and `uintmax_t`); the compiler's
target limits determine the checked ranges.
The `c_int` result width guard and `c_size_t` result conversion reject target
results that cannot fit Meo storage; wider-result behavior was simulated, not
run on a wider target. No C integer type wider than 64 bits has been tested
or is claimed here.
`c_char` uses the target's plain C `char` signedness and limits; it is a C
byte type, not Meo `char4`. The tested Windows x86-64 target uses a 32-bit
C `long`, while the tested Linux x86-64 and Apple Silicon macOS targets use
a 64-bit C `long`.

All 17 aliases are also allowed as C struct fields; none is an ordinary
local/value type or a C library export type. The
`c_size_t` mapping uses Meo `uint64` and covers its full range on tested 64-bit
targets, including `SIZE_MAX`. Tests simulate an unrepresentable result using
`unsigned __int128`; this is not evidence from a real wider target. No 32-bit
or greater-than-64-bit target has been tested. See
[platform support](../internals/platforms.md) for focused
cross-platform evidence and its limits.

### C enum calls through integer aliases

A C enum function may be declared with `c_int` or `c_unsigned_int` only
when the target compiler makes that enum compatible with the corresponding C
integer type and supplied-header validation accepts the signature. For example,
given a header declaring `enum NativeMode { N_LOW = -3, N_HIGH = 7 };` and
`enum NativeMode native_mode(enum NativeMode);`, a compatible target can use:

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" c_int native_mode(c_int valueData);
enum Mode : int64 { Low = -3, High = 7 }

void main() {
    unsafe {
        Mode resultValue = Mode.fromInt64(native_mode(Mode.Low.toInt64()));
        print(resultValue == Mode.High);
    }
}
```

The binding author must align numeric values manually; neither C enum mapping
nor member-name validation is automatic. `c_int` returns `int64`, while
`c_unsigned_int` returns `uint64`: convert the latter explicitly to `int64`
where representable before `fromInt64` or `tryFromInt64`. Unknown values are
handled by those existing conversions: `fromInt64` raises
`EnumConversionError`, and `tryFromInt64` returns null. Integer range checks
still apply. Compatibility depends on the target header and compiler, not on
the Meo enum backing type. See platform evidence.

### Native calls and build inputs

To permit a native function inside an [atomic block](../concurrency/atomic.md#using-atomic-blocks),
put `atomic_safe` immediately after `extern "C"`, as in
`extern "C" atomic_safe int64 atomic_increment(int64 valueData);`.
This is an unsafe promise by the declaration author. Calls still require
an `unsafe` block, and the usual C header and signature checks apply.

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" int64 native_read(nativebuffer dataValue, int64 lengthValue);
extern "C" int64 native_write(const nativebuffer dataValue, int64 lengthValue);
void main() {
    own NativeBuffer dataOwner = new NativeBuffer(1024);
    unsafe { print(native_read(dataOwner, dataOwner.count())); }
    print(dataOwner[0]);
    unsafe { print(native_write(dataOwner, dataOwner.count())); }
}
```

```meo
// requires: matching C header and native provider
extern "C" NativePtr native_open(cstring nameValue);
extern "C" void native_close(NativePtr handleValue);

void main() {
    unsafe {
        NativePtr handleValue = native_open("example");
        if (handleValue != null) { native_close(handleValue); }
    }
}
```

This example releases the native handle explicitly; `NativePtr` does not provide automatic or exception-safe resource cleanup.

An `unsafe` block is a normal lexical block for scope, control flow and cleanup. It permits these external calls but does not disable Meo ownership rules or runtime checks. An enclosing unsafe block does not make a separately executed closure body unsafe. C can still crash, corrupt memory or block; a header cannot prove a binary matches its declaration.

Source-file builds accept repeatable `--c-header` and `--native-lib`
for precompiled providers. Each linked function needs a matching header
declaration and exactly one provider. A macro or static inline function
cannot supply an external link symbol. The compiler does not automatically
generate bindings.

Packages can also provide `source` or ordered `sources` for inline C,
`units` for [independent C compilation](native-packages.md#independent-c-units-and-embedded-providers)
and [validation headers](native-packages.md)
without a library. To combine inline C and precompiled providers, declare
[linked symbols](native-packages.md). These
are package inputs, separate from the raw CLI options.

For example, `meo --c-header api.h --native-lib api.dll app.meo` links an executable against a supplied DLL. Users deploy DLLs separately under the supplied filename; the compiler does not copy them. A static library is linked into the executable. `meo --emit-c --c-header api.h app.meo` validates the declarations and compiles the generated C without linking before emitting it; it does not require native libraries. If `--native-lib` is supplied with `--emit-c`, the explicitly listed libraries must provide each external function exactly once.

Desktop package manifests may configure precompiled native inputs:

```toml
[native]
headers = ["native/api.h"]
libraries = ["native/api.a"]
```

Both fields are optional ordered arrays of nonempty file paths. Each path is relative to the declaring package and, after resolving symbolic links, must name a file inside that package. Absolute paths, missing files and paths escaping the package are errors. Application and standalone library builds collect selected inputs from reachable providers and their transitive native dependencies. Packages are ordered deterministically with each dependent before its dependencies, including shared dependencies; entries retain their manifest order within a package. Repeated paths are used once. All collected headers and libraries participate in the same declaration and provider checks as source-file builds. Package-native configuration and local file contents are not pinned by the current local graph lockfile. Native shared providers are not copied into library bundles; consumers must deploy them separately using their platform's loader rules.

The Windows Clang backend reads x64 DLL exports and indexed x64 COFF archives without loading the libraries. Forwarded DLL exports and other archive formats are not yet supported. DLL export tables do not encode C signatures; inspection checks that an export is in an executable section but cannot prove it is callable or matches the header. Header validation treats Clang warnings as errors and supports Unicode header paths.

On Windows, executable builds stage and lock the library bytes before validation and link those same snapshots, without loading the DLLs. Explicit providers take priority over same-named implicit CRT symbols, and the linked executable's imports are checked against the selected providers. Names defined by the compiler's startup or runtime are rejected because overriding them would make startup or generated code unsafe. Repeated paths and hard links to the same library count once. Distinct DLLs with the same filename are rejected because Windows cannot distinguish their deployment names. DLL filenames must have an extension and be representable in the active Windows code page; Unicode parent directories are supported. Libraries are passed in the supplied order, so static-library dependencies must be ordered accordingly. Failed builds preserve any existing executable.

Standalone library builds use the same staged inputs and provider checks. Their
export tables expose only the generated C interface, not symbols contributed by
static providers. A shared provider cannot have the same loader name as the
output library. A failed build leaves previously published bundles unchanged.

On Linux, shared-object inspection uses the dynamic symbol and hash tables and accepts default symbol versions and indirect-function resolvers. It cannot prove the binary function's signature. Source and local package builds link sealed snapshots. For archive providers, they verify that each called function resolves to the inspected provider, including when startup or runtime code defines the same name. Shared providers follow the normal ELF dynamic-loader rules: search paths, interposition, and `LD_PRELOAD` can change the runtime library or function. Sealing protects the build, not the deployed library. Deploy shared objects under their SONAME, or their input basename when no SONAME is present; distinct shared inputs with the same dependency name are rejected. Provider mismatches for archives and unsupported ELF relocation formats, including RELR, fail the build; existing outputs are preserved. Standalone libraries require position-independent static providers and a backend supporting symbolic shared linking; references to definitions inside the resulting library bind locally rather than being interposed. Linux linking requires `memfd_create` sealing, `/proc/self/fd`, and a C backend supporting relocatable links and assembler input. Clang and GCC have been exercised for executables on x86-64 Ubuntu WSL2; provider-linked standalone libraries have been exercised with GCC and Clang.

On experimental macOS source-file and application package builds, native libraries must be compatible
host-architecture dylibs, including standard universal binaries, but not
archives or fat-64 containers. Source builds use `--native-lib` and `--c-header`;
packages use their manifests. Headers and
exports are validated without loading the dylibs; re-exports are rejected.
Executable builds use Clang and validated deferred bindings; this does not
pin the dylib loaded at runtime. Deploy dylibs separately under their install
names. Imported struct-by-value calls use the limited contract above.

Windows with the bundled Clang/LLD toolchain is the primary supported target.
Linux and macOS use Clang/LLVM production backends, with platform validation
continuing. Other targets, including iOS, require their own toolchains and ABI
validation. Broader native linking, platform and asynchronous rules remain as
described in the FFI design.

## Regression coverage

- [Native project tests](../../tests/interop/projects/native_project_tests.py)

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
