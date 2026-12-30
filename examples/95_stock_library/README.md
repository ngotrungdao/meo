# Stock library

This example maintains the quantity of one item per context. `adjust` accepts
positive or negative changes and rejects quantities outside 0–1,000,000
without changing the stock. Each context is independent and in-memory; this
is not a persistent or multi-item inventory.

Run `meo build` here and set `BUNDLE` to the printed directory. On Linux:

```sh
cc -I "$BUNDLE" consumer.c -L "$BUNDLE" -lstock -o consumer
LD_LIBRARY_PATH="$BUNDLE" ./consumer
```

On Windows:

```powershell
$MEO_ROOT = (Resolve-Path '..\..').Path
$CLANG = Join-Path $MEO_ROOT 'dist\llvm\bin\clang.exe'
$SYSROOT = Join-Path $MEO_ROOT 'dist\mingw'
$LINKER = Join-Path (Split-Path $CLANG) 'ld.lld.exe'
$CLANG_ARGS = @(
    '--no-default-config'
    '--target=x86_64-w64-windows-gnu'
    "--sysroot=$SYSROOT"
    "--ld-path=$LINKER"
    '-rtlib=libgcc'
    '-static'
)
& $CLANG @CLANG_ARGS -std=c99 -I $BUNDLE .\consumer.c "$BUNDLE\stock.dll" -o .\consumer.exe
Copy-Item "$BUNDLE\stock.dll" .\stock.dll
.\consumer.exe
```

The output is `widget: 5`. The consumer checks the ABI, isolated contexts,
range errors and extreme inputs, and releases the returned string and both
contexts, including on failure. Buffers belong to the library and must be
released with its `buffer_release`; contexts must be destroyed before
unloading it. See the [C export contract](../../docs/interop/c-export.md#c-library-exports).

The Linux-hosted experimental driver also builds this package for Android API
35 with `--target android-x86_64` or `--target android-arm64` and the matching
NDK backend. The Android driver harness cross-builds this consumer for both
ABIs and runs it when a matching device or emulator is supplied. The Android
sandbox probe can also run the same consumer through JNI using
`--stock-library-bundle`. For a reusable Android Studio project, see the
[Android calculator example](../94_android_calculator).
This stock example has no native providers. If another package uses shared
providers, deploy those separately under their loader names; they are not
included in the Meo bundle.
