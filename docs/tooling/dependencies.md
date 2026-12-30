# Local dependencies and offline snapshots

> **Status:** current · **Authority:** command reference · **Owner:** developer tools

Start with a local path dependency in [a project manifest](../getting-started/projects.md).
The driver rejects direct Git dependencies. The snapshot tool can prepare
reviewed source from a local Git checkout. An offline build needs all
referenced packages and tools available locally.

## Reviewed package catalogue and offline builds

The [catalogue](../../scripts/catalogue.json) pins two source-only teaching
libraries maintained by the Meo project. `mathlib` doubles an integer.
`catalog` demonstrates constrained generic values and weak observation.
The shared Git commit is the version. Both target stdlib revision 64 and have
no native dependencies. Use a complete trusted local Git checkout containing
that commit. No registry account is required. From the repository root run

```text
python scripts/package_snapshot.py seed mathlib --repo . --cache /cache
python scripts/package_snapshot.py seed catalog --repo . --cache /cache
python scripts/package_snapshot.py vendor mathlib --cache /cache --out /work/hello/vendor/mathlib
python scripts/package_snapshot.py verify mathlib /work/hello/vendor/mathlib
```

Copy the cache with its version directories to an offline machine. Keep
the reviewed catalogue independently trusted. Seeding checks Git tree
identity and regular blobs. Verification checks the exact layout and SHA-256
of every file. Preserve raw bytes across checkout and transfer. Vendor to a
new directory only. To evict an entry remove only its verified
`<cache>/<version>/<name>` when idle. Recover a damaged entry by seeding
a fresh cache. A vendored copy is independent of cache eviction.

In the app add this table, or add the entry to the existing table once.

```toml
[dependencies]
mathlib = { path = "vendor/mathlib" }
```

Replace `src/hello/main.meo` with this consumer.

```meo
// requires: vendored mathlib from the catalogue
module hello;
import std.console { print };
import mathlib { doubleValue };

void main() { print(doubleValue(21)); }
```

Run `meo update`, review and commit `meo.lock`.
On a clean copy verify each vendored directory again, then run
`meo build --locked --offline` and `meo run`. Expect 42. The lock checks the
graph. Content verification is a separate required step because path contents
can change without a graph edit. Reproduction here covers the graph, source
and behavior. Toolchain paths and debug metadata may affect binary bytes.

For updates review the upstream diff, package names, licenses, native code,
compatibility and tests before replacing a pin and all corresponding digests.
Build consumers on every supported target. Keep previous pins available for
rollback. Never automatically follow a branch or replace a conflicting pin.

---

[Developer tools](README.md) · [Documentation index](../README.md)
