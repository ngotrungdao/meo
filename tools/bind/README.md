# Building and verifying meo-bind

[Phase 48](../../plans/phase-48.md) removes nullable value storage from tool sources. Keep explicit native pointer policies and binding output compatibility.

Build from this directory with the matching installed compiler and standard packages.

```text
meo build --locked --offline
meo run -- --help
meo run -- generate-support probe.h --prefix Probe --slots 2
```

To build a standalone development executable from the repository root,
use a separate destination. Supply paths appropriate to the host.

```text
python scripts/build_bind.py --compiler dist/meo --output development/meo-bind
```

The builder copies the manifest, lock and Meo source into a fresh directory,
runs the offline locked build and checks help before atomic replacement.
Run `python -B -m tests.interop.author.bind_bootstrap --compiler dist/meo` from the repository root to exercise failures.
Keep the previous executable and matching reviews together for rollback.

The installed Meo tool inspects C prototypes, record
layouts, typedefs, enums and macros. It drafts and checks decisions,
compares reviews, emits scalar declarations, verifies constants and
creates support headers. Project commands include pin, verify, build
and stage. Pointer review does not authorize scalar emission. Generated
packages and delivery archives go through generate-package and
verify-release. The sample command uses pinned database, canvas and widgets
inputs. The development tool reviews records, checked projections, owner
dependencies, events, workers and call-only replies. Never substitute
a candidate approval for a reference approval.

## Inputs and lifetime

Use [bindgen](../bindgen/README.md) to regenerate or verify the embedded
tables and templates. It reads the reviewed sample recipes and Unicode
17 fold data. The regression compares all 1,585 mappings independently
when the host provides Unicode 17. Preserve original filenames for all file I/O.

Each command owns its documents and child output buffers. Source points
and scalar contracts use copied strings. JSON node references are weak.
Keep the document alive through each read. It checks the identity of
each supplied node. A review replays the report and validates decisions
before generating output. Generation compares the entire reconstructed
approval, including the selected executable's digest.

The package driver owns compilation and its lock. Stage rebuilds the
inventory after compilation. It copies files into an owned sibling
workspace, checks digests and identities, moves the complete image and
replaces `current.json` last. Use a trusted private output parent.
An interruption before pointer replacement drops only the unpublished
workspace. After replacement, the publisher keeps the image even if
closing the pointer file reports an error.

Run `python -B scripts/check_bind_rules.py --check` from the repository root
to compare the development inventory with the reference sources. The
inventory records the implementation and regression for exercised paths,
and fails when a rule loses its mapping. A mapping alone cannot
certify complete compatibility. Neither Python nor this file
is consulted by the running candidate.

Run `tests/interop/author/bind_rules.py` with `--compiler`, `--reference` and
`--candidate`. Add `--sanitize` on Linux and macOS. It compares independent
inspections and contracts, reruns the decision engine with allocation
tracking and verifies rollback. It also tests call projections, event
fragments and private binding assembly. The assembly test lowers
the approved inputs in Meo and compares all files and line mappings against
independently generated reference output. Regenerate the
embedded event fragments with `meo run -- --write` from `tools/bindgen`.

By default the instrumented author also checks runtime invariants during
execution. For a separate release comparison, add `--release-probe`.
That mode retains allocation tracking, zero-live-byte checks, output
comparisons and rollback tests. It omits the per-operation invariant
checks. Report each mode separately.

Use `tests/interop/author/bind_commands.py` with `--compiler`, `--reference`
and `--candidate` pointing to separate executables. The candidate harness
runs the core scenarios on the instrumented Meo sources. Run both harnesses
for the full rejection matrix and real static and shared library launches. This includes
a real locked consumer of generated public constants. Pass
`--contracts-only` to `tests/interop/author/bind_candidate.py` to restrict its tracked
command checks to contract and discovery fixtures after a full run.
The normal command harness compares the lifetime example and rejects
33 individual mutations plus duplicate binding names and success codes.

## Command lifetime

The command owns its arguments and ordered option entries. Borrowers access
them only during dispatch. The template is embedded by embed.py from
scripts/native_support.h.in. Regenerate after updating that source.
The command builds the header in memory and passes it to the package's
atomic file writer. Parent directories created for the user may remain on
failure. Do not run against a directory tree being modified concurrently.

From the repository root, run the project regression without a reference build.

```text
python -B tests/interop/author/bind_documents.py --compiler dist/meo --projects-only
```

This builds the Meo author, rejects retired builder flags without replacing
the executable, creates and runs a CLI project, and checks document bytes,
digest and receipt behavior. Omit `--projects-only` for allocation checks.

For an optional historical comparison, supply a previously built executable
with `--reference`. Keep its fingerprint and review files together.
The checkout no longer builds the C++ executable. The differential runner
`tests/interop/author/bind_tests.py` takes `--compiler`, `--reference`,
`--candidate`, `--inputs` and `--report`. It checks sample hashes against
the reviewed recipes and fingerprints the locked Meo sources. Use
`--instrumented` only with the tracked executable from the native matrix.

## Document values

| Reference use | Meo representation and lifetime |
|---|---|
| V::data and Table keys, values and positions | One document owns the flat entries. A node borrows its identity. A table mutation belongs to one builder or command, never a borrowed node. |
| Missing key, JSON null and default argument | A missing child returns null. A present JSON null has a live node and Kind.Null. Apply defaults only at the schema boundary. |
| Tuple, object and list | Named records for fixed tuples such as ReceiptFile. Embedded lists preserve insertion order. A repeated CLI option is a separate Option entry. |
| Set and dictionary membership | Use typed keys. The parser uses the pair of parent index and decoded name for duplicate rejection. The writer sorts only object keys, never arrays. |
| V::Path and strings | Use explicit strings and std.paths at the host boundary. No implicit path coercion in the serializer. |
| TOML arrays and tables | The native document owns its parse tree. Iterative traversal copies supported values into a bounded builder. Escape tilde and slash separately in path components. |

The receipt owner keeps files and empty directories. Encoding stages its
fields in a private builder, parses the snapshot to reject duplicate keys,
then applies the same compact or pretty encoder as a loaded document.
Only the completed string or digest is returned. Byte limits bound each
encoding, not the sum of scratch memory and document storage.

## Exact integer operations

- The parser reads signed decimal text with the reference prefix check of
  2^100 before each digit. Booleans remain Boolean nodes. Integer contexts
  use zero and one. Array indices, slices, repetition counts and source
  positions narrow through the signed 32-bit index check.
- integer.meo stores four low-first unsigned 32-bit words in int64 fields.
  Addition, subtraction and multiplication reject signed overflow.
  Negation and absolute value use subtraction from zero. Compare signs
  first and then compare words from high to low. Numeric intersection uses
  a per-word mask. The reference union is a collection operation.
- The integer operations permit left shifts from zero to 64 and powers of two with
  that exponent range. Doubling checks the signed result at each step.
  Input parsing has a smaller range than computed intermediate values.
- The project reader assembles four 16-bit Clang fragments. Sign extension applies
  to bit 63. Assertion generation projects the low 64 bits to unsigned
  decimal. Inspection and publication use checked indices. Archive byte
  order, CRC and JSON escape shifts operate on bytes or Unicode scalars,
  outside the signed author integer domain.

## Host services

| Reference behavior | Meo owner and boundary |
|---|---|
| Executable discovery | paths.executable locates the author binary. compilerPath chooses its sibling or the explicit override. installedClang resolves the compiler and its bundled llvm/bin/clang. Windows target flags, discovery of the linker and clang.real, target probing and tool digests belong to inspection. |
| Interrupt handling | The command owns one process.InterruptScope. The handler records an atomic flag. Meo code observes it before publication and at capture checkpoints. A child running during interruption remains the responsibility of process.capture. |
| Child processes | runHost borrows a command vector, child directory and three distinct buffers. process.capture owns the pipes, launch copies and job or process group. The caller supplies a positive timeout and reads only returned byte ranges. Each output is limited to 96 MiB. Convert CRLF only for a text consumer. |
| Temporary and replace_file | paths.Workspace registers private entries at creation. Reverse release uses retained identities. filesystem.saveBytes and publishNew stage alongside the destination. VerifiedFile rechecks source identity and SHA-256 using the bytes it publishes. |
| Hashing | std.hash uses the existing platform SHA-256 provider. No bundled cryptographic implementation or script runtime is needed. |

The process package uses Win32 environment, console, process, job and pipe
APIs on Windows. POSIX uses environ (the Darwin accessor on macOS),
sigaction, spawn, process groups, pipes, poll and wait. Scratch entries use
Win32 file handles or directory-relative POSIX descriptors. The application
never installs its own native provider.

Child setup copies the inherited environment and rejects MEO_CLANG for
toolchain review. It omits CPATH, C_INCLUDE_PATH, CPLUS_INCLUDE_PATH and
LIBRARY_PATH. POSIX children get LC_ALL=C. Archive children additionally
get ZERO_AR_DATE=1. Use the instrumented Meo executable to measure
allocations and the publication fault controls to verify rollback. No child setup writes parent environment variables.

Use only trusted, exclusively controlled directories. VerifiedFile accepts
single-component names. It never moves a verified source across volumes.
The final pre-publication check precedes the synchronous filesystem call.
An interrupt during that call cannot roll back an already completed rename.
Treat a reported close error as uncertain until the output digest is checked.
Do not replace workspace entries behind the owner's back. Unexpected names
are preserved and cleanup failures are reported separately.
