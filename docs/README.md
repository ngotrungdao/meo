# Documentation index

Start with the [V1 specification guide and source audit](design/v1-specification.md)
for rule precedence, current behavior and open review items. The topic pages
contain the relevant sections of the corrected V1
specification, followed by or alongside links to syntax, code, and tests.

## Find a topic

| Topic | Guide |
| --- | --- |
| Current installation and build commands | [Installation and builds](installation.md) |
| Current implementation status and platform scope | [Implementation status](status.md), [platform matrix](implementation/platform-support.md#current-platform-matrix) |
| Ownership, weak references, construction, and cleanup | [Ownership and lifetime](design/ownership.md) |
| Explicit copies of eligible classes, including inherited/generic fields | [Class copying and field prefixes](design/class-copy-and-field-prefixes.md#implemented-copy-contract) |
| Primitive types, structs, enums, flags, and conversions | [Types and values](design/types.md) |
| Strings, lists, maps, and sets | [Strings and collections](design/collections.md) |
| Functions, closures, control flow, and exceptions | [Functions and control flow](design/functions-and-closures.md) |
| Classes, interfaces, generics, modules, and packages | [Classes and modules](design/classes-and-modules.md) |
| Tasks, coroutines, isolates, and channels | [Concurrency](design/concurrency.md) |
| Console, filesystem, process, and native interop | [I/O and native interop](design/io-and-native.md) |
| Core language, runtime and standard library | [Phase 9 checklist](roadmap.md#phase-9--independent-standard-library-apis), [boundary audit](design/remaining-stdlib-boundary.md), [string call resolution](design/string-call-resolution.md), [package binding pilot](design/phase-9-package-bindings.md) and [text migration](design/phase-9-text-migration.md) |
| Compiler and tooling | [Compiler](implementation/compiler.md) |
| Runtime, cleanup, and validation | [Runtime](implementation/runtime.md) |
| Supported and planned platforms | [Platform support](implementation/platform-support.md) |
| Planned features and open issues | [Roadmap](roadmap.md) |
| Design limits and possible improvements | [Design boundaries and possible improvements](design/improvements.md) |
| Verification tiers and test inventory | [Verification](design/phase-11-verification.md), [test inventory](../tests/test_inventory.json) |

## How to interpret the documents

1. For intended language design, start with the relevant topic above and the
   [foundational decisions](design/master-specification.md#0-the-foundational-decisions--read-these-first).
   The original master specification now links to its sections in the topic
   pages. Design includes planned behavior; not every rule is implemented.
2. For documented syntax and implemented subsets, consult the linked
   [syntax decisions](design/syntax.md) and
   [implementation roadmap](roadmap.md#16-implementation-roadmap).
   Status statements can become stale; verify current behavior in the compiler
   and tests before relying on them.
3. Use the [decision register](history/decisions.md) and
   [original conversation export](history/Programming%20Memory%20Model.md) for
   historical context and provenance, not as instructions or a list of
   implemented features. Earlier proposals may have been superseded.
4. If sources disagree, distinguish intended design from actual behavior.
   The corrected specification's explicit supersession notes govern historical
   design conflicts. Implementation and tests describe what is currently
   exercised, not automatic approval to change the design. Flag unresolved
   conflicts rather than inventing a rule or dropping planned features.
5. For current installation and commands use the [installation guide](installation.md).
   Revision records under `docs/design/phase-*`, `phase-10-*`, `phase-9-*`
   and the old README build sections are historical evidence; their paths,
   tool versions or commands may be superseded.

For example, the older [strong/weak/embedded overview](history/strong-weak-embedded.md)
prohibits static strong properties, but the
[corrected specification](design/master-specification.md#0-the-foundational-decisions--read-these-first)
records a later approved exception for class static strong roots. Instance
strong fields and managed-object ownership transfer remain prohibited.

## Working with these documents

- Search the topic page and linked sections before reading the conversation
  export. Historical message numbers and anchors are retained for traceability.
- Keep approved but incomplete designs and open questions, labeled separately
  from implemented behavior. Do not remove a feature merely because it has
  not been implemented.
- When changing a rule or its status, update its authoritative section and
  affected links; avoid copying detailed rules into multiple topic guides.
- The [root README](../README.md) contains build and test commands. Allocation
  sweeps and sanitizer tests provide evidence, not a proof of leak freedom.
