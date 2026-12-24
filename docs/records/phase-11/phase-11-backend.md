# 11.13 — Simplify the C backend

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

The extension-export ABI adapters moved out of
[emit_c.c](../../../compiler/src/codegen/c/emit_c.c) into
[emit_c_library.c](../../../compiler/src/codegen/c/emit_c_library.c). Function
bodies remain in the function lowerers, declarations and program assembly keep
their existing owners, and runtime selection stays in `emit_c_runtime.c` and
the guarded runtime fragments. The library adapter exposes only the shared
helpers needed by declarations (`library_export`,
`native_struct_field_type`, `emit_native_transfer_literal_checks` and
`emit_pack_level`).

The old duplicate suspension legality implementation was removed from
[emit_c_suspension.c](../../../compiler/src/lowering/emit_c_suspension.c). The
writer now keeps only call/dispatch fact recording and resource-target
enumeration; language legality comes from semantic analysis. C naming and
formatted symbols keep `emit_c_names.c` as their owner, and quoted source
origins keep the single `emit_c_quoted_source_path` helper. No public symbol
was renamed.

## Reproduction and results

Before the split, four representative programs were emitted with the 11.12
compiler and their C hashes recorded. After rebuilding:

| Program | C bytes | SHA-256 |
| --- | ---: | --- |
| phase96_scalar | 237,245 | `A284B629B00377A480E4E14B2E4C66519C9929F5789A73C51D6082A275A8F9A9` |
| static_atomic | 352,215 | `B65F8D37FE3D1E95101B1F1D944ABA7B2615583D08E6DBCDE9EABD17581FA5E9` |
| suspend_proofs | 283,568 | `86AEFD06B44622298E2B0A8E2A071601DDA90703A0069AE515FAA5825E05A808` |
| suspension_cleanup | 364,563 | `947D04F9265A8098EB4B2DC112CDD16EE970CAC3123EC40D5F0F9E0C0F1755D2` |

All four candidate outputs matched byte for byte. A Windows Clang build of
both the baseline and candidate `phase96_scalar.c` linked successfully,
exited 0, and produced the same executable size (82,432 bytes); the executable
hash differs only because the temporary output directories were embedded in
the linker image. Reachable helper selection, executable behavior, output
size and the native linking path therefore remain unchanged. No C output
difference is intentional. Architecture passed 254 inputs, 5,150 dependencies
and 662 policy entries.

[Measurements](phase-11-backend.json).
