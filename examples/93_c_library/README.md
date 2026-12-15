# C library example

Run `vo4c build` in this directory. The printed bundle contains
`calculator.h` and either `calculator.dll` or `libcalculator.so`.

On Linux, using the printed directory as `BUNDLE`:

```sh
cc -I "$BUNDLE" consumer.c -L "$BUNDLE" -lcalculator -o consumer
LD_LIBRARY_PATH="$BUNDLE" ./consumer
```

On Windows, with `$BUNDLE` set to the printed directory and `$TCC` set to the
bundled `tcc.exe`:

```powershell
& $TCC -I $BUNDLE .\consumer.c "$BUNDLE\calculator.dll" -o .\consumer.exe
Copy-Item "$BUNDLE\calculator.dll" .\calculator.dll
.\consumer.exe
```

Deploy `calculator.dll` alongside the executable.
The program checks UTF-8 and binary buffer results, releases them, and prints `42`. It also
shows how to inspect exception details. See the [C export contract](../../docs/design/syntax.md#c-library-exports)
for lifecycle, error, and concurrency requirements.

For Android, build this package with the Linux-hosted driver and an Android NDK
API 35 backend, selecting `--target android-x86_64` or `--target android-arm64`.
The [Android sandbox probe](../../tests/harness/run_android_sandbox_probe.py)
can package the resulting bundle in a disposable app, call it through JNI,
check the result, and uninstall the app. Pass `--library-bundle` with the
printed bundle directory, plus `--ndk`, `--sdk`, `--java-home`, `--adb`,
`--serial`, and the appropriate `--abi`. Use `--help` for the remaining options.
