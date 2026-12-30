# Contributing to Meo

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

## Before editing

1. Read [the working guide](../../AGENTS.md) and locate the relevant
   [rule or API](../README.md). Use the [compiler map](compiler.md) to find
   the implementation and tests.
2. Reproduce a behavior change in a project created with `meo create cli`.
   Record the original diagnostic or output before changing the code.
3. Add the regression, update the [handbook](documentation.md), then run
   the [quick tier](verification.md#lightweight-development-suite) and the
   focused checks on each affected host. Report any missing prerequisites.

## VS Code Copilot agents

This repository provides Planner and Coder custom agents. In a new VS Code
chat, select the Copilot harness and **Planner**, then describe the task.
Planner delegates implementation and testing to Coder, reviews the result, and
updates documentation when needed. Review the resulting changes and test
results. Tool availability and approval prompts depend on your VS Code and
Copilot settings; delegation and uninterrupted execution are not guaranteed.
See the [VS Code custom agents guide](https://code.visualstudio.com/docs/agent-customization/custom-agents).

## CI and releases

GitHub Actions runs the quick tier, analysis probes and docs checks on pull
requests and pushes to `main`; the Windows job also runs the real VS Code LSP
extension-host acceptance. Deep platform regressions remain manual workflows.
See [CI/CD and releases](releases.md) for the job table, release tag rule and
artifact list.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
