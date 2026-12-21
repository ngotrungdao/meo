# Generic catalog

From the `app` directory, run `vo4c build` and then `./build/app`
(`build\app.exe` on Windows). The manifest imports the sibling
`catalog` library through a local package dependency.

`Entry<K, V>` requires a hashable key and a copyable value. The application
owns both maps. The library receives weak access and inserts a copy.
Editing the original entry leaves the saved title intact. The first call
infers both types and the second supplies them explicitly.

`Selection<T>` keeps a weak reference to the selected book. Leaving the
block releases the book and the selection. The saved weak result expires.

Expected output

```text
Dune
3
Dune
true
```
