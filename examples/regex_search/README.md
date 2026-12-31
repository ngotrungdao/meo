# Search UTF-8 files and directories

From this directory, try the [sample](sample.txt) and search the source tree.

```text
meo run -- literal tea sample.txt
meo run -- regex "tea[0-9]+" sample.txt
meo run -- --json --time regex "tea[0-9]+" sample.txt
meo run -- --suffix .meo literal "class Search" src
```

The second command prints `2 7` and `8 12`. Each pair gives the zero-based
start and exclusive end of a non-overlapping match, in Unicode scalars
from the beginning of the file. A literal query must be nonempty.
The third command prints one JSON document on stdout.

```json
{"files":1,"matches":[{"path":"sample.txt","start":2,"end":7},{"path":"sample.txt","start":8,"end":12}]}
```

Directory searches overlap up to two bounded asynchronous UTF-8 reads.
The coordinator consumes them in sorted path order and owns the compiled
pattern and match list. Traversal itself remains synchronous. On error
the remaining task owner leaves scope and requests cancellation.
Use standard library revision 69 with this checkout.

## Options

```text
regex_search [--json] [--time] [--suffix EXT] [--timeout-ms N] literal|regex PATTERN FILE_OR_DIRECTORY
```

* A directory search visits sorted entries depth first. Text output prefixes
  each span with the relative path and a tab. Use `--json` or `-j` for
  machine-readable paths. A single-file JSON result uses the supplied path.
  `files` counts files searched, including those without a match. With no
  matches, text output is empty and the JSON array is empty.
* `--suffix .txt` selects directory entries by exact, case-sensitive suffix.
  Use it to avoid reading binary data. Traversal checks the whole tree
  before filtering. A selected invalid UTF-8 file fails the search.
* `--time` or `-t` writes `elapsed_ms=N` to stderr on success. The monotonic
  interval includes pattern compilation, traversal, reading, matching and
  formatting. It excludes process startup, argument parsing and output I/O.
* `--timeout-ms N` sets a nonnegative millisecond budget. Zero expires
  immediately. Ctrl+C also requests cancellation. Checks run before search,
  between entries and before formatting and publication. A synchronous
  directory walk, file read, match or formatting step can delay cancellation.
* Use `--help` for usage. With options, put `--` before a pattern that starts
  with a dash, for example `meo run -- -j literal -- --help src/regex_search/main.meo`.
  The original three-argument form always treats the last two arguments as data.

## Limits and cleanup

Use a stable tree. [std.paths.walk](../../stdlib/paths/src/paths/api.meo)
rejects links, special entries and nonportable components. It cannot prevent
concurrent replacement. The walk allows 32 levels below the root, 4,096
entries and 1 MiB of relative names. Each file is limited to 64 KiB and
64 matches. The entire search allows 4,096 matches and 2 MiB of formatted
text or JSON before the JSON line terminator. The [regex engine limits](../../docs/stdlib/regex.md)
also apply.

The search owns one compiled pattern in regex mode. Each file's contents
and matching workspace expire before the next read. Paths and spans are
staged until all selected files succeed. Search errors and cancellation
publish no partial matches. Output device failures can still truncate a write.

| Exit | Meaning |
| ---: | --- |
| 0 | Success, including no matches |
| 2 | Invalid arguments, pattern, input, path or search limit |
| 124 | Deadline expired |
| 130 | Interrupted |

Run the [project and allocation checks](../../meow/tests/integration/database/database_search.py)
from the repository root with `python -B meow/tests/integration/database/database_search.py --compiler dist/meo.exe`.
On Linux supply the path to the installed Linux compiler.
