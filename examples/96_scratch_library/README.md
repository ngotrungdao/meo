# A resource-owning Meo library

`roundtrip` writes one byte to a temporary file and reads it back. The
caller owns a Meo context and passes an integer. The file stays inside Meo.

The constructor transfers a newly opened stream into an embedded resource
field. Methods pass the opaque handle to C synchronously. On success the
wrapper checks the close status. An invalid byte throws after acquisition,
so unwinding must release the stream. The consumer checks that a failed call
preserves its output and that the same context can handle the next call.

## Build and run

From this directory, put `meo` on PATH. On Linux run

```sh
cc -fPIC -c stream.c
ar rcs stream.native stream.o
```

On macOS use a dynamic library with an absolute install name.

```sh
cc -dynamiclib -install_name "$PWD/stream.native" stream.c -o stream.native
```

On either host run

```sh
bundle=$(meo build | tail -n 1)
cc consumer.c -I "$bundle" -L "$bundle" -lscratch -Wl,-rpath,"$bundle" -o consumer
./consumer
```

The consumer checks all 256 byte values and 256 exception paths. Keep the
macOS provider at its install path while running the consumer.

To repeat the same test in a temporary directory with a limit of 64 open
descriptors and the host leak detector, run from the repository root

```sh
python3 tests/interop/providers/native_scratch_tests.py --compiler "$(command -v meo)" --cc "$(command -v clang)" --leaks
```
