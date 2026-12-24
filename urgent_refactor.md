# Documentation folder refactor

**Status — active work order.** This plan came from a read-only review of
`docs/` (110 documentation files at the time of review). It changes
documentation organization only; compiler/runtime behavior and language rules
must not change. Historical decisions, evidence, limitation IDs and old
revision records are preserved.

The limitation-ID landing page previously at this path is superseded by the
historical index in this work order. Current limitation references remain in
[phase-11-rules.md](docs/records/phase-11/phase-11-rules.md) and the decision register.

## Problems to fix

- `docs/design` mixes normative language rules, implementation audits,
  phase records, plans and measurements.
- `docs/implementation/platform-support.md` is a 214 KB append-only chronology;
  current platform status is buried in history.
- Roughly 100 local file links across docs are stale after runtime/driver moves.
  `scripts/check_docs.py` currently checks only 14 current documents.
- `docs/README.md` still claims the root README holds current build/test
  commands.
- A compatibility stub lives at repository root.
- Current rules and historical evidence lack uniform authority/status metadata.

## Target layout

```text
docs/
  README.md                    # one navigation page
  guides/
    installation.md
    status.md
    verification.md
  language/
    specification.md           # current V1 spec guide
    syntax.md
    types.md
    ownership.md
    collections.md
    concurrency.md
    classes-and-modules.md
    ... other normative topic documents
  architecture/
    compiler.md
    runtime.md
    platform-support.md
    driver.md
  records/
    phase-9/
    phase-10/
    phase-11/
    *.json, *.tsv
  history/
    decisions.md
    Programming Memory Model.md
    legacy-roadmap.md
    compiler-layout-migration.md
```

Rule: `language/` and `architecture/` describe current rules and
implementation; `records/` and `history/` preserve evidence and old
instructions.

## Steps

- [x] **1. Classify before moving anything.** Build a manifest for every
  documentation file with authority (current rule / architecture / procedure /
  evidence / history), status (active, superseded, historical, deprecated),
  owner/subsystem, desired destination, inbound link count, hash and
  duplicate/overlap candidates. Do not move files in this step. The generated
  manifest is [docs/documentation_inventory.json](docs/documentation_inventory.json);
  it covers 113 files (93 Markdown) plus its own generated-artifact exclusion.
- [x] **2. Move pure history/evidence out of design.** Move `phase-9-*`,
  `phase-10-*`, `phase-11-*` Markdown/JSON/TSV into `records/phase-9`,
  `records/phase-10`, `records/phase-11`. Move `roadmap_LEGACY.md` to
  `history/legacy-roadmap.md`. Move the root `urgent_refactor.md` compatibility
  stub into history after links are rewritten. Keep the large conversation
  export and decision register intact. Add one standard historical banner to
  every record pointing to the installation guide and language specification.
  Completed: 73 records moved; the source→destination map is
  [docs/refactor_move_map_step2.json](docs/refactor_move_map_step2.json).
  The large history files stayed in place. `urgent_refactor.md` is now the
  active refactor work order rather than a stub, so it stays at repository root
  until the link-rewrite step and is not treated as a moved record.
- [x] **3. Move current material into clear areas.** Move `installation.md`,
  `status.md` and current verification material into `guides/`; move
  normative topics from `design/` to `language/`; move `implementation/*` to
  `architecture/`. Update root `README.md` and `docs/README.md` as short entry
  points, not duplicate guides.
  Completed: 31 active files moved (`guides/` 4, `language/` 23,
  `architecture/` 4); empty old `design/` and `implementation/` directories
  removed. The mapping is
  [docs/refactor_move_map_step3.json](docs/refactor_move_map_step3.json).
  Entry-point navigation is intentionally deferred to step 7.
- [x] **4. Split the oversized platform document.** Keep a current platform
  matrix with supported / experimental / feasibility-only states at the top
  of `architecture/platform-support.md`; move detailed append-only evidence
  into `records/platform/`. Split other megadocs such as `syntax.md` only if
  navigation still suffers after the move; avoid changing normative anchors
  unnecessarily in the first pass.
  Completed: current matrix/overview is 50 lines; 3,476 lines were split into
  five records under `docs/records/platform/`:
  `coroutine-platform.md`, `native-runtime-and-abi.md`, `pico-rp2350.md`,
  `macos-backend-and-linker.md`, and `linux-and-android.md`.
- [x] **5. Repair links and anchors.** Generate a source→destination map and
  rewrite relative links across docs and code comments as needed. Fix links
  to moved runtime headers and removed source files. Upgrade
  `scripts/check_docs.py` to check all docs by default, validate heading
  anchors, reject links from current docs into history unless labeled, and
  allow only explicit, reasoned archive exceptions.
  Completed: `scripts/rewrite_doc_links.py` rebased links across all Markdown,
  including moved runtime headers and historical records. Added explicit
  aliases for old README build anchors, legacy-roadmap sections, platform
  anchors and the [limitation-ID landing page](docs/history/urgent-refactor-limitations.md).
  `scripts/check_docs.py` now checks all docs, anchors and current-to-history
  labels, and reports **PASS for 100 Markdown files**. The quick tier also
  passes after the rewrite.
- [x] **6. Normalize document metadata.** Give each document a uniform short
  status/authority/owner header (or compact front matter). Do not add heavy
  taxonomy to every paragraph. Historical records get exactly one uniform
  banner; current docs get current status and ownership; superseded docs stay
  readable but outside primary navigation.
  Completed: all 97 Markdown files under `docs/` have uniform metadata — 34
  current documents have `Status / Authority / Owner`; 63 historical records
  have exactly one standard historical banner pointing to the installation
  guide and language specification. The metadata is reproducible through
  [scripts/apply_doc_metadata.py](scripts/apply_doc_metadata.py).
- [x] **7. Update navigation and instructions.** Rewrite `docs/README.md` with
  Start here / Guides / Language reference / Architecture / Verification /
  Records / History. Keep root `README.md` short with links. Keep
  `AGENTS.md` limited to active instructions and verification links. Update
  `status.md`, work-order/roadmap pointers and current design links.
  Completed: [docs/README.md](docs/README.md) now has the seven-section
  navigation page; root [README.md](README.md) is a short entry point;
  long-form examples and Copilot guidance moved to
  [docs/guides/examples.md](docs/guides/examples.md) and
  [docs/guides/contributing.md](docs/guides/contributing.md).
  `AGENTS.md`, status/roadmap/work-order links and all language/architecture
  links were rebased and validated.
- [x] **8. Validate and keep rollback.** Before committing, confirm all local
  links and heading anchors resolve, no active doc points to old paths, no
  current language rule exists only in a historical record,
  `python -B scripts/check_docs.py --all` passes, and the quick verification
  tier passes. Use a dedicated commit so the move can be reverted cleanly;
  leave redirect stubs or rewrite high-traffic links atomically.
  Completed: `check_docs.py --all` passed for 102 Markdown files; the current
  subset passed for 38 files; all 36 previously-active inventory destinations
  exist and their old source paths are gone. The quick verification tier
  passed. Changes are isolated in a dedicated documentation-refactor commit
  (move maps and rollback steps retained under `docs/`).

## Non-goals

- Do not delete historical evidence or decision records.
- Do not rewrite the huge conversation export.
- Do not merge all normative specs into one giant document.
- Do not move code or alter compiler/runtime behavior during this refactor.
- Do not treat a link-only pass as sufficient without fixing information
  architecture.
