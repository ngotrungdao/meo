# Create and run a first project

> **Status:** current · **Authority:** tutorial · **Owner:** onboarding

## Install and run

Follow the [installation guide](installation.md). Keep the extracted tree together.
From an empty working directory run these commands one at a time.

```text
meo --version
meo doctor
meo --help
meo help build
meo create cli hello
cd hello
meo check
meo run -- Ada
```

Expect `Hello, Ada!`. Edit the greeting in `src/hello/main.meo`, save and run again.
The first `--` separates program arguments, so `meo run -- --help` passes a
literal argument. Compare `meo run --help`. Help and version succeed with 0.
An unknown help topic returns 2. Doctor returns 1 when a required probe fails.
The development version and stdlib revision identify the development series.
Keep the distribution manifest for exact artifact identities.

Doctor checks files and tool discovery. An optional debugger, binding author
tool or Git may be missing on a working application installation. Restore the
matching distribution for missing required files. On macOS check the active
developer tools and SDK. A green result still needs a real build and run.
For mismatched packages follow the distribution verification procedure in the
installation guide. Never bypass a protection alert to make a build pass.

## Replace the generated entry point

Save this as `src/hello/main.meo` in the project you just created.

```meo
// project: hello
// stdout: Hello from Meo!
module hello;
import std.console { print };
void main() {
    print("Hello from Meo!");
}
```

Run `meo check`, then `meo build`, then `meo run` in the folder with
`meo.toml`. The last command prints `Hello from Meo!`. Use `meo build --debug`
for a debug binary. Continue with [projects](projects.md),
[testing](../tooling/testing.md) or [debugging](../tooling/debugging.md).

---

[Getting started](README.md) · [Documentation index](../README.md)
