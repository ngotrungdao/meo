# Phase 11.15 — Driver and package infrastructure

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Status — complete.**

## Shared CLI definitions

`driver/common/cli_options.h` is the single table of driver option
spellings. Linux and macOS use the UTF-8 matcher; Windows uses the wide
character matcher over the same table. The common commands and feature
options are therefore defined once instead of being independently repeated
in three parsers.

The hosts still own the options whose semantics differ:

| Host | Host-specific behavior |
| --- | --- |
| Windows | Wide command line, executable suffix and reserved device-name check |
| Linux | Host/target selection for `linux-x86_64`, `linux-arm64`, `android-x86_64`, and `android-arm64` |
| macOS | `ios-arm64-simulator` target, `--native-source`, and the macOS snapshot/pinning flags |

`--emit-c`, the feature-disabling switches, header and native-library inputs,
and package command keywords retain the same meanings where the hosts offer
them. Package-only flags remain rejected by ordinary compile invocations.

## Package build plan

`driver/common/package_plan.[ch]` holds the host-independent package build
decisions:

- whether this is an update, a locked/offline build, and which language
  features are disabled;
- whether the package kind is a library;
- the logical output name borrowed from the manifest.

The plan has no paths, file descriptors, locks, child processes, allocation,
or temporary-file operations. Each host still owns those I/O operations and
the platform artifact layout. Linux and macOS keep their executable/library
staging rules; Windows keeps its wide paths and executable suffix/reserved
name policy.

## Preserved contracts

The refactor does not change package preparation, provider identity,
lockfiles, native input ordering, target validation, or artifact revision
checks. The shared plan is initialized from the same manifest and flags that
the host previously used directly. Package compilation still goes through
`package_run_build`, host output still commits only after validation, and a
failed link or build leaves the previously published executable or library
bundle untouched. Temporary output cleanup remains in the host implementation.

## Verification

- Windows, WSL and macOS compiler builds passed after adopting the shared
  option table and package plan.
- Package build tests cover ordinary, locked/offline, native dependency,
  update, failure, and library paths on Windows.
- CLI package paths retain the existing per-host target and option validation.
- Architecture enforcement includes the new common modules.

Architecture audit: **257 inputs, 5,164 dependencies, 662 policy entries**.

See [measurements](phase-11-driver.json) for the recorded counts.
