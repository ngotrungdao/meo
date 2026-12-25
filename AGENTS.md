# Active working instructions

- Test on Linux through WSL and on macOS at `daongo@192.168.1.27`; keep
  Windows, Linux and macOS test runs sequential. Do not run stress tests, live
  TCP tests or the 10.10 rerun.
- From now on, every user-facing change or bug fix must add or update a
  regression test that creates a real project with `vo4c create cli <name>`,
  builds and runs it through `vo4c run`, and checks its arguments, working
  directory, output or exit status as applicable. Do not rely only on raw
  single-file `vo4c file.vo4` or `--emit-c` fixtures. Low-level
  compiler/runtime tests remain required when the raw interface is the
  subject, but an end-to-end test through a created CLI project is mandatory
  for CLI-affected work; extend
  [driver_commands_tests.py](tests/harness/driver_commands_tests.py) or add a
  focused harness that follows the same project-created-through-`create cli`
  rule.
- Respect the current language design and the
  [V1 rule hierarchy](docs/language/specification.md#which-rule-governs).
  Compare against the documented rule, current source and tests before changing
  either design or implementation. Keep the public compiler API and ownership
  and ABI contracts stable unless the work order explicitly changes them.
- Never hide or tolerate a memory leak. Keep compilation serialized. Require
  zero live tracked allocations after success and rejection, preserve an
  existing executable/library after a failed build, and retain the first failure
  and cleanup evidence. Keep the Windows package guard single and stop on an
  alarm.
- Update the [roadmap](docs/roadmap.md)
- Put invocation state in
  [CompilerContext](compiler/src/core/context/compiler_context.h); never retain
  a callback, source or graph pointer across compilations. Restore borrowed
  state before freeing scratch or arena storage.
- For current setup use the [installation guide](docs/guides/installation.md), not
  commands copied from historical phase records. Current implementation and
  platform scope are in [status](docs/guides/status.md) and the
  [platform matrix](docs/architecture/platform-support.md#current-platform-matrix).
