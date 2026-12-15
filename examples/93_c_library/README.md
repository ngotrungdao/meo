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
The program prints `42`. See the [C export contract](../../docs/design/syntax.md#c-library-exports)
for lifecycle, error, and concurrency requirements.
