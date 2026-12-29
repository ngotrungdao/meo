# Classes, generics, modules, and packages

> **Status:** current · **Authority:** normative language design · **Owner:** classes and modules

**Scope:** classes, inheritance, interfaces, generic specialization,
visibility, modules, package builds, and dependencies.

## Design and syntax

- [OOP, modules, and generics](#8-oop-modules-and-generics).
- [Class inheritance](syntax.md#single-class-inheritance),
  [interfaces](syntax.md#abstract-classes-and-interfaces),
  [generic functions](syntax.md#generic-functions),
  [generic methods](syntax.md#generic-methods), and
  [generic interfaces](syntax.md#generic-interfaces).
- [Modules and imports](syntax.md#directory-modules-and-imports),
  [package builds](syntax.md#packagebuild-milestone), and
  [planned Git dependencies](syntax.md#planned-git-dependencies).
- [Current implementation and remaining work](../history/legacy-roadmap.md#16-implementation-roadmap).

## Implementation and evidence

- [Generic inference](../../compiler/src/sema/sema_inference.c),
  [specialization discovery](../../compiler/src/sema/sema_specialization.c),
  [expression typing](../../compiler/src/sema/sema_expressions.c),
  [module loading](../../compiler/src/core/compiler_modules.c), and
  package builds on [Windows](../../driver/host/windows/package_build.c)
  and [Linux](../../driver/host/linux/package_linux.c).
- [Generic package tests](../../tests/fixtures/generic_package_tests.py),
  [package build tests](../../tests/fixtures/package_build_tests.py), and
  [compiler cleanup probes](../../tests/harness/run_probes.py).

## 8. OOP, modules and generics

- Single class inheritance, multiple interfaces, abstract classes, explicit virtual/override, nonvirtual default. [Fresh subclass construction](syntax.md#single-class-inheritance) supports base-typed owners and class elements. Select class methods and constructors by arity. Static/constructors/struct/enum methods nonvirtual; mixins deferred. One owner and weak block across base/interface views; devirtualization allowed.
- A leading `_` makes a class field or static property private to its declaring class. A protected member requires a subclass context (including the declaring class) and cannot also use the private prefix. See the [receiver and override rules](syntax.md#protected-and-virtual-members). An unprefixed class field has no implicit private restriction. Struct fields starting with `_` are private to their struct. Module exports are a separate visibility check. See [prefixes](syntax.md#ownership-and-visibility-prefixes).
- Direct fields and computed get/set/getter-only; no setter-only or automatic backing. Readonly value fields assign during construction only. Computed properties non-suspending, nonvirtual default, getters return values only; direct embedded field weak view allowed. No new ownership. Compound computed assignment and readonly embed semantics pending.
- Directory modules, explicit declarations, multiple files, package manifests TOML, qualified/alias/selective imports, no wildcard injection or circular module imports, mutual classes within module allowed, no transitive expose, explicit dependencies, incremental build. Imports do not initialize statics. See [directory modules](syntax.md#directory-modules-and-imports) for current resolution rules.
- Local-only packages: a root `meo.toml` declares package name, explicit application/library kind, optional version metadata and local path dependencies; sources are under `src`. Applications default to `src/<package-name>/main.meo`, with an optional entry override. Dependency paths are relative to their declaring manifest, dependency keys match target package names, and only own and directly declared dependency modules are importable. Existing import syntax is retained; missing packages, dependency cycles and duplicate visible module names are errors. Standalone library packages can produce experimental C library bundles; remote dependencies are deferred. See [package/build syntax](syntax.md#packagebuild-milestone) for details.
- Planned Git dependencies, not yet implemented: select a tag or full commit hash, optionally with a repository subdirectory, and record resolved commits in an application-root TOML `meo.lock`. Different commits may coexist with distinct module and named-type identities; matching exact URL, commit and resolved subdirectory share an instance. Updates are explicit and atomic, with whole-graph and targeted forms; builds support locked and offline modes. Local-only builds need not create a lockfile. Existing visibility and collision rules apply. Branches, version-range solving, Git submodules and LFS are deferred. See [planned Git dependencies](syntax.md#planned-git-dependencies).
- Package names follow module-identifier rules, including supported Unicode identifiers; host-invalid required directory and output names are errors. Discover modules in immediate `src` subdirectories and visible module names for collision detection; compile and validate only the entry module and imports reachable from it. Module identities are package-scoped: the same name can occur in separate dependency visibility scopes, but two distinct modules visible to one package cannot share a name.
- A module directory must directly contain at least one `.meo` file. Process each module's sources in lexicographic UTF-8 filename byte order, not as an initialization order. Package and module names are case-sensitive, declarations match directory names exactly, and host filesystem conflicts or unrepresentable required names are errors.
- Package manifests are strictly validated; dependencies must be libraries, are identified by canonical filesystem location including resolved symbolic links, and shared locations are built once per build. Application entries must be `.meo` files directly inside the application's own `src/<module>/` directories. Missing imports and mismatched module declarations identify the source file; visible-name collisions identify both package locations. Ignore non-`.meo` files and nested directories for discovery.
- The manifest reader supports TOML 1.0. Required `[package]` string fields are `name` and `kind`; `version` and application `entry` are optional strings. `[dependencies]` is optional, and each dependency requires a nonempty path string naming a package directory containing `meo.toml`. Incorrect types are errors; version-format rules are deferred. After resolving symbolic links, application entries and module sources must stay within their package's canonical `src` directory.
- Every package requires `src`; a library may have an empty `src`, but an application must have its entry. Application entry overrides and dependency paths must be relative to the declaring manifest; dependencies may use `..`, and absolute paths are rejected. Duplicate module names visible to a package are errors even when unused, including duplicates exposed by two direct dependencies.
- `meo build` creates `build/` if needed, prints the executable path and does not run it. Build to a temporary output and replace the executable only after success; failures return a nonzero status, clean temporary files and preserve and identify any previous executable. Reject concurrent builds of the same package; different packages may build independently. Generated C and other intermediate files are not promised outputs.
- Generic class/struct/function/interface/method, multiple parameters, monomorphization, no mandatory boxing/runtime specialization. Specialized ownership validation/cleanup, equivalent code sharing, reject unbounded specialization recursion.
- Built-in constraints value/unmanaged/object/hashable/message/numeric/integer plus interface/base/multiple constraints; explicit ownership, no bypass of struct rules; user structural constraints deferred. Inference from args/expected result, ambiguity error; invariant all generics, variance deferred, individual weak upcast allowed, no automatic collection conversion. ABI and exact ownership-qualified syntax pending.
- Runtime type checks: implicit upcast, `is`, and weak `as?`/`as` class and interface casts are implemented. `is` returns false for mismatch/null/expired; `as?` returns null and `as` throws `InvalidCastException` for those cases. Casts share the weak control block without extending lifetime, and generic specializations have distinct identities with immutable metadata shared. Direct `if` type tests smart-cast weak locals/parameters in the true branch, with assignment invalidation and conservative control-flow handling. Broader smart-cast flow and surviving suspension if unchanged remain planned; no mutable field/property/collection promotion; weak always `?.`. See [object casts](syntax.md#object-casts).
- Custom operators unmanaged structs only, arithmetic/comparison/bitwise/shift, no mutation/external state/managed allocation/suspend/switch, unmanaged result. No custom assignment/equality/indexing/symbol/precedence; logical/null/type operators not overloadable; ++/-- deferred.
- Compiler effect inference fixed-point call graph, conservative unknowns, module metadata, trusted native declarations. Virtual/interface contracts conservative by default, overrides may only reduce effects. Compile-time restrictions plus runtime fallback; enables safe check elimination.
