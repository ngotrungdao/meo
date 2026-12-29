# Search a UTF-8 file

Try both modes with the included UTF-8 [sample](sample.txt) from this directory.

```text
meo run -- literal tea sample.txt
meo run -- regex "tea[0-9]+" sample.txt
```

The regex invocation prints `2 7` and `8 12` on successive lines. Each pair
gives the starting and exclusive ending Unicode scalar positions of one
non-overlapping match. Literal mode requires a nonempty query. No match
prints nothing. A bad pattern, unreadable file or exceeded limit exits with
status 2. File size is bounded to 64 KiB and each mode admits at most 64 hits.
