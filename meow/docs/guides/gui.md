# Desktop GUI

> **Status:** current · **Authority:** usage guide · **Owner:** applications

Use the external Meo GUI kit to create an editable
[counter](../../packages/nuklear_sdl/starter/main.meo). Each kit contains
the [Nuklear package](nuklear.md), [SDL3](sdl.md), their Meo session
adapter, the native runtime for one host, and notices. The starter uses
the built-in bitmap font. See the [workbench](workbench.md) for a
larger application and the [coverage review](nuklear.md#application-coverage)
for missing features.

## Create a project

Install [Meo](../../../docs/getting-started/installation.md) and put `meo` on PATH. Use Python 3.9+
to run a trusted kit directly, without extracting it. The commands below
expect the matching 0.4.0 kit in the current directory. The kit checks the
host and the compiler version string, including the standard library
revision. No package author tools, downloads or binding generation are
needed at project creation.

**Windows x64** in PowerShell

```powershell
$kit = (Resolve-Path .\meo-gui-0.4.0-windows-x64.pyz).Path
python $kit create tally
Set-Location tally
meo run
```

**Linux x64** with an X11 display

```sh
kit="$PWD/meo-gui-0.4.0-linux-x64.pyz"
python3 "$kit" create tally
cd tally
./gui.sh run
```

**Experimental macOS arm64** with the matching Apple toolchain

```sh
kit="$PWD/meo-gui-0.4.0-macos-arm64.pyz"
python3 "$kit" create tally
cd tally
meo run
```

Click **Add** or press Space when no button has focus. Tab and Shift+Tab
cycle through enabled buttons. Enter or Space activates the outlined
button. **Reset** clears the counter and becomes disabled at zero.
Escape or the window close control exits. Edit `src/tally/main.meo` and run again.
See [interaction and keyboard focus](nuklear.md#interaction-and-keyboard-focus)
to add controls to the same tab order.
The view owns the counter and borrows the UI context only during
`layout`. The session closes in `finally`. For a one-frame check, pass
`run -- --demo` and expect `counter ready`.

For a compiler outside PATH, set `MEO` to its absolute path or pass
`--compiler PATH` before the kit command. Invoke that same compiler for
subsequent Meo commands. The [kit helper](../../packages/nuklear_sdl/kit.py)
calls `meo create cli`, adds the path dependencies and runs `meo check`
in a temporary sibling directory. It publishes only a successful project.
Use an unused project name. The packages are host-specific. Create a new
project on each target and share your Meo sources.

## Build and debug

Run `meo check`, `meo build` and `meo build --debug` as usual. The kit
places the DLL or dylibs next to both executables. On Linux, use
`./gui.sh run` and `./gui.sh debug --dap` to supply the local SDL loader
directory to the child process. The launcher forwards arguments directly
to the installed compiler. Linux paths containing loader separators
`:` or `;` are unsupported. The launcher sets `LD_LIBRARY_PATH` to the
bundled runtime directory for that invocation.

For source debugging, install [LLDB DAP](../../../docs/getting-started/installation.md). Configure
a DAP client to launch `meo debug --dap` from the project, using the
launcher above on Linux. Set a breakpoint at `s_app.theme(false)`.
The standard Meo debug command builds and publishes the debug artifacts.

Keep `vendor`, `gui.lock` and `LICENSE` with the project. The lock records
the kit version, target and SHA-256 digests. Digests check consistency
and do not authenticate a download. Restore and deploy verify the package
inputs. Ordinary compiler commands use Meo's own project checks.
To recover missing Windows or Mac runtime copies after cleaning the
build directory, run `python "$kit" restore` in the project. Use
`python3` on POSIX. Restore refuses to overwrite mismatched runtime
files. Linux uses the original library under `vendor/sdl/sdk`.

## Deploy and upgrade

From the project root, use the same kit and a new destination under an
existing parent.

```text
python "$kit" deploy "../Tally release"
```

The helper runs `meo build` and stages the executable, SDL runtime files
and Meo, SDL and Nuklear notices. Keep the whole output folder together.
Launch `tally.exe` on Windows, `./start.sh` on Linux or `./tally` on
macOS. The deployed counter requires neither Python nor the Meo toolchain.
Additional application assets and dependencies are the author's
responsibility. This local deployment does not sign a distribution
package or establish support on other OS versions.

For upgrades, keep the previous kit, project and release. Create the same
project name under a new parent with the new kit, port your sources and
any additional dependencies, then deploy to a new directory. The helper
does not update an existing project or release in place.

## Package maintainers

Use the [workbench build prerequisites](workbench.md#build-and-launch),
including the pinned Nuklear header and SDL archives. From the repository
root, run the [kit builder](../../packages/nuklear_sdl/make_kit.py) once
on each host. Substitute the installed compiler path on POSIX.

```text
python -B meow/packages/nuklear_sdl/make_kit.py --compiler dist/meo.exe --header dist/phase15.1/inputs/nuklear.h --cache dist/phase25c dist/gui
python -B meow/tests/integration/graphics/gui.py --compiler dist/meo.exe --kit dist/gui/meo-gui-0.4.0-windows-x64.pyz --debugger
```

The builder reuses the pinned offline package recipes. Choose a fresh
output name by using a new directory for another build of the same
version. The [regression](../../tests/integration/graphics/gui.py) runs a
temporary project with SDL dummy video, checks debug and release,
relocates the deployed app, and injects stale packages, missing libraries,
source errors and allocation failures. The optional `--debugger` flag
requires a real source breakpoint, continue and zero exit status.
The separate [device checklist](workbench.md#device-and-release-checklist)
covers physical input, scaling, accessibility and release checks.

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
