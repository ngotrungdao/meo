# Phase 48 — Meow adoption

[Compiler work order](../../plans/phase-48.md) · [Migration guide](../../docs/guides/migration.md)

The stdlib 73 development pin covers Windows x64, Linux x64 and macOS arm64.
Bootstrap, package builds and session checks passed on all three. The installed
VS Code session was tested on Windows only. Device qualification remains separate.

Keep the application framework independent. Language rules, type diagnostics
and generated program lifetimes belong to Meo. Meow owns templates, tools,
package APIs, workflows and project-specific configuration.

| Site | Behavior to preserve |
| --- | --- |
| Commands and services | Distinguish an omitted device, application, default or artifact from an explicit empty option. Read a map once when side effects matter. |
| Bootstrap and SDK adapters | Require explicit decisions for guarded comparisons. An unavailable lock or owner must never silently authorize a write. Keep lease, rollback and cleanup tests. |
| SQLite | Keep SQL NULL distinct from zero and empty text. Bind NULL explicitly. Never convert a provider failure to a missing column. |
| Note service | Preserve incomplete request, completed empty body, complete data and failure as separate states. Never enqueue a job until its body is complete. Keep cancellation and channel delivery proofs. |
| JSON and REST | Preserve missing field, explicit JSON null and value separately. Keep the empty string a valid key. Separate root/array emission from object-field emission. |
| GUI and native packages | Initialize class children on every successful path. Preserve resource dependency order, disposal on partial setup, weak callback expiry, and prior live resources on failed replacement. |

Migrate commands, bootstrap, host sources, packages, applications, examples
and generated templates with both package tools. Check pinned rebuilding and
installed direct use separately. Test original-source LSP, breakpoint,
watch, cancellation and VS Code launch against newly scaffolded projects.
Use offline fixtures for transport. Report actual host and device coverage.
Never add platform recipes to the compiler.
