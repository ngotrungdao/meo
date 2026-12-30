# Standard package directory

> **Status:** current · **Authority:** package API · **Owner:** standard library

Import a package explicitly with `import std.console { print };` or use
a module qualifier. Keep the compiler and its bundled packages together.
The [provider manifest](../../stdlib/providers.toml) records the current
standard library revision. The installation checker validates the package
set. Review [migration notes](../guides/migration.md) before upgrading.

| Import | Guide | Declarations |
| --- | --- | --- |
| `std.address` | [Addresses, sockets, TLS and HTTP](networking.md) | [Source](../../stdlib/address/src/address) |
| `std.builder` | [Building values and documents](data.md) | [Source](../../stdlib/builder/src/builder) |
| `std.bytes` | [Ordering, traversal and byte transfers](algorithms.md) | [Source](../../stdlib/bytes/src/bytes) |
| `std.cli` | [Math, time, randomness and command tools](utilities.md) | [Source](../../stdlib/cli/src/cli) |
| `std.console` | [Console input and output](console.md) | [Source](../../stdlib/console/src/console) |
| `std.encoding` | [Building values and documents](data.md) | [Source](../../stdlib/encoding/src/encoding) |
| `std.filesystem` | [Filesystem operations](filesystem.md) | [Source](../../stdlib/filesystem/src/filesystem) |
| `std.format` | [Building values and documents](data.md) | [Source](../../stdlib/format/src/format) |
| `std.hash` | [Building values and documents](data.md) | [Source](../../stdlib/hash/src/hash) |
| `std.http` | [Addresses, sockets, TLS and HTTP](networking.md) | [Source](../../stdlib/http/src/http) |
| `std.io` | [Async I/O](../concurrency/async.md) | [Source](../../stdlib/io/src/io) |
| `std.json` | [Building values and documents](data.md) | [Source](../../stdlib/json/src/json) |
| `std.log` | [Math, time, randomness and command tools](utilities.md) | [Source](../../stdlib/log/src/log) |
| `std.math` | [Math, time, randomness and command tools](utilities.md) | [Source](../../stdlib/math/src/math) |
| `std.native` | [Native memory](../interop/native-views.md) | [Source](../../stdlib/native/src/native) |
| `std.net` | [Addresses, sockets, TLS and HTTP](networking.md) | [Source](../../stdlib/net/src/net) |
| `std.order` | [Ordering, traversal and byte transfers](algorithms.md) | [Source](../../stdlib/order/src/order) |
| `std.paths` | [Building values and documents](data.md) | [Source](../../stdlib/paths/src/paths) |
| `std.process` | [Process arguments and child processes](process.md) | [Source](../../stdlib/process/src/process) |
| `std.random` | [Math, time, randomness and command tools](utilities.md) | [Source](../../stdlib/random/src/random) |
| `std.regex` | [Regular expressions](regex.md) | [Source](../../stdlib/regex/src/regex) |
| `std.testing` | [Math, time, randomness and command tools](utilities.md) | [Source](../../stdlib/testing/src/testing) |
| `std.text` | [Building values and documents](data.md) | [Source](../../stdlib/text/src/text) |
| `std.time` | [Math, time, randomness and command tools](utilities.md) | [Source](../../stdlib/time/src/time) |
| `std.tls` | [Addresses, sockets, TLS and HTTP](networking.md) | [Source](../../stdlib/tls/src/tls) |
| `std.toml` | [Building values and documents](data.md) | [Source](../../stdlib/toml/src/toml) |
| `std.zip` | [Building values and documents](data.md) | [Source](../../stdlib/zip/src/zip) |

---

[Standard library](README.md) · [Documentation index](../README.md)
