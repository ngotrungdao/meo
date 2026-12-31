# Meow verification

Run from the repository root with an explicitly selected installed Meo compiler.
The [inventory](test_inventory.json) owns Meow command metadata; the shared root
runner includes it without duplicating entries.

```text
python meow/tests/run.py --list
python meow/tests/run.py --id meow-projects --compiler dist/meo.exe
python meow/tests/sessions_tests.py --compiler dist/meo.exe --installed-editor
python meow/tests/memory_tests.py --compiler dist/meo.exe
```

Meow-only fixtures, package/application integration and native host probes live
here. Compiler/runtime conformance, protocol harnesses and mobile-runtime/ABI
integration stay in the shared
[Meo tests](../../tests/README.md). These are explicit test-support dependencies,
not dependencies of the Meow executable. Builds and platform groups remain
serialized; stop on an alarm. SDK/hardware prerequisites are never downloaded by
the runner. See [product ownership](../plans/product-migration.md).
