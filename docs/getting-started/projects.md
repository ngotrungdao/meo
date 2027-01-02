# Projects and libraries

> **Status:** current · **Authority:** tutorial · **Owner:** onboarding

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Match project templates and library revisions to the compiler. Rebuild generated examples before upgrading project dependencies. The earlier examples below describe the Phase 47 baseline.

## Write a source package and try the consumer

```text
cd ..
meo create package arithmetic
cd arithmetic/example
meo test
meo run
```

Expect one passing test and then 42. Tests require an application package. Read the parent library's public
`doubleValue`, the example's test module and the example's relative path in
`meo.toml`. Change the test's expected result, check that the failure names
the test, then restore it. Keep source, tests, manifests and reviewed locks
under version control. To clean, stop builds and debug sessions, confirm each
project root and inspect its own generated `build/` directory. Remove only that
directory after verifying its resolved location, contents and absence of links
or junctions. Keep dependencies, user files, locks and other projects intact.
Rebuild from source. There is no recursive workspace clean command.

## Ownership recipes

- Keep plain data in values. The arithmetic example passes and returns
  integers by value. Checked multiplication can fail on overflow.
- Create an owner with `own` in the smallest scope that covers each use. Pass a
  `weak` observation to code that does not own it. Handle expiry with the
  language's checked nullable access. See the
  [generic consumer](../../examples/97_generic_catalog/app/src/app/main.meo)
  for a map, a caller-owned book and expiry after scope exit.
- Use an `embed` child when the enclosing object owns the lifetime.
  Keep independent objects under separate owners. Never cache a borrowed
  address or rely on a weak reference to extend a lifetime.
- For native integrations document who releases each handle, failed
  initialization and cancellation. Exercise success and rejection with
  tracked allocations and check external resource counters separately.
  Follow the [language rules](../language/principles.md).

### Package manifests

`meo create package <name>` creates a reusable source package (`kind = "package"`).
It has no standalone binary artifact: build a consuming application instead,
or run `meo test` and `meo run` inside its generated `example/` application.
`meo check` works directly on the source package. Inside an existing CLI project,
create the package and explicitly add its relative path under `[dependencies]`;
creation does not edit the parent manifest.

`meo create lib <name>` creates a native shared-library project
(`kind = "library"`), producing a DLL on Windows and the corresponding shared
library on other supported hosts. Existing library path dependencies remain
compatible. Source packages cannot declare an application entry or an artifact.

Packages add a local-only layer over the directory-module and import rules above. Each package has a `meo.toml` manifest and a required `src` directory at its root. A library may have an empty `src`; an application still requires its selected entry file. A package explicitly declares whether it is an application, source package or native library.

For platform-specific application and shared library support see the [platform matrix](../internals/platforms.md) and [C export requirements](../interop/c-export.md). Git dependencies require explicit [shared-tool acquisition](../tooling/dependencies.md#git-source-packages); builds never fetch them.

For local-only applications, `meo update` can create or refresh a `meo.lock` graph. If one exists, builds reject dependency-graph changes until it is updated; local source edits do not make it stale. `meo build --locked` requires a current lockfile, and `--offline` is accepted for local-only builds. The legacy graph-update command does not select remote revisions. Use the [shared package tool](../tooling/dependencies.md#git-source-packages) for Git acquisition and targeted source updates.

Package names follow Meo module-identifier rules, including supported Unicode identifiers. Package and module names are case-sensitive; module declarations must match directory names exactly. The build tool reports an error if the host filesystem cannot represent or distinguish required names, including case-insensitive path conflicts, or if a required directory or output name is invalid.

Discover modules in immediate subdirectories of `src`; a directory is a module only if it directly contains at least one `.meo` file. Empty directories and directories without directly contained `.meo` files are not modules; importing one reports a missing module. Nested module discovery is deferred. For example, `.meo` files directly inside `src/geometry` belong to `module geometry;`. Discover visible module names to detect collisions, but compile and validate only the entry module and modules reachable from it through imports.

For reachable modules, every directly contained `.meo` file must declare the directory's module name. Missing or mismatched declarations are errors identifying the file. A missing import reports the importing file and requested module; a visible-name collision reports both package locations. Non-`.meo` files and nested directories are ignored for module discovery.

Process a module's source files in lexicographic UTF-8 filename byte order, without locale-dependent sorting. This is compiler processing order, not an initialization order.

After resolving symbolic links, the application entry and module source files must remain within their package's canonical `src` directory. Dependency paths may point to other packages.

The following illustrates the manifest shape:

```toml
[package]
name = "shop"
kind = "application"
version = "0.1.0" # optional metadata
# entry = "src/shop/main.meo" # optional override

[dependencies]
geometry = { path = "../geometry" }
```

An application defaults to `src/<package-name>/main.meo` and can override its entry with a `.meo` file directly inside one of its own `src/<module>/` directories. An override must be relative to the declaring manifest; absolute paths are rejected. A library declares `kind = "library"` and has no application entry. The optional version is release metadata and does not participate in dependency matching. Installed standard library packages must declare the positive integer `package.stdlib_revision`. Applications omit it. See [compiler compatibility](../stdlib/packages.md).

The reader supports TOML 1.0 syntax and then validates the Meo schema. The `[package]` table is required, with required string fields `name` and `kind` (`application`, `package` or `library`); `version` and application `entry` are optional strings. The `[dependencies]` table is optional; each dependency entry requires a `path` string. Equivalent TOML table forms are accepted.

Manifest validation is strict: invalid TOML, missing required fields, unknown fields, incorrect field types, invalid package kinds, dependency-name mismatches and library application entries are errors. Diagnostics identify the manifest path and offending field where possible. Version-format rules are deferred.

A library may select `artifact = "c-source"` in `[package]` instead of the
default `"native"`. The ordinary `meo build` pipeline then publishes an immutable
`.meoc` directory containing `program.c` and the package's public C header.
`meo build --debug` also includes `source.meodbg.json`; generated C debug
directives name the published C file. Package resolution, locking, verified inputs,
diagnostics and failure cleanup use the same pipeline as native artifacts.
This initial export requires self-contained sources: native provider headers,
libraries and translation units are rejected. Meow recipes compile that source with the approved Clang backend and explicit
flags, including `MEO_LIBRARY_RUNTIME`. Source export does not add
target/runtime support or qualify a mobile application. Platform compilation,
packaging and deployment recipes belong to Meow.
Source artifacts require atomic publication at their final path; unsupported
filesystem operations fail explicitly.

Each dependency `path` is a nonempty string naming a package directory containing `meo.toml`, not the manifest file itself. Paths must be relative to the declaring manifest and may use `..` to reach other packages; absolute paths are rejected. A missing directory or manifest is an error. A dependency key must match the target package's declared name. Dependencies must be source packages or compatible library packages. A package's identity is its canonical filesystem location, including resolved symbolic links. Within a build, a shared dependency at the same canonical location is built once; different locations remain distinct even if their package names match. Missing packages and dependency cycles are errors; dependency and source resolution must be deterministic.

A package can import its own modules and those of its directly declared dependencies, but does not automatically gain access to transitive dependencies. Module identities are package-scoped, so different packages can each have a `helpers` module when those modules are in separate visibility scopes. If two different modules named `helpers` are visible to the same package, that collision is an error even if neither module is imported. For example, an app directly depending on two libraries that each expose `helpers` has a collision. Existing import syntax is retained.

---

[Getting started](README.md) · [Documentation index](../README.md)
