# C lowering and generated artifacts

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

Meo translates checked source to C and uses Clang and LLD for the
supported build pipeline. [Semantic analysis](semantic-analysis.md) decides
whether an operation is legal before lowering. The public compiler boundary
stays independent of the driver’s command grammar.

| Change | Source of truth |
| --- | --- |
| Expression order, temporary values, ownership transfer and cleanup | [Lowering](../../compiler/src/lowering) |
| C declarations, type representations, names and source metadata | [C writer](../../compiler/src/codegen/c) |
| Allocation, collections and scheduler behavior | [Runtime sources](../../runtime) |
| Target, compilation and publication | [Driver](driver.md) |

When changing a lowering path, test an ordinary project in release and
debug configurations. Verify evaluation order, optional receiver short
circuiting and cleanup on failed acquisition. Check a raw C emission case
when the emitted interface matters. Edit readable source fragments and
regenerate derived artifacts. See [verification](verification.md).

## Regression coverage

- [Project publication tests](../../tests/tooling/cli/driver_commands_tests.py)
- [Class and record lowering](../../tests/language/records/struct_data_tests.py)

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
