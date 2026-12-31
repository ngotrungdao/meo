# AI CLI experiments

> **Status:** experimental CLI applications · **Authority:** experiment guide · **Owner:** application experiments

These are ordinary Meo CLI application experiments, outside Meow's framework
packages and roadmap. AI remains a language-use goal; Meow supplies the same
general project/build/debug workflows used by other CLI applications.

`packages/dense/` contains the pure-Meo inference experiment; `packages/genann/`
contains its optional C-library adapter. Their package names and source
contents are preserved. Neither package is bundled as a Meow framework package
or moved into Meo's standard library.
Existing checkout dependencies naming `meow/packages/dense` or
`meow/packages/genann` must use the new experimental paths; imports keep their
original names. Existing project locks must be refreshed through the normal
package workflow when their dependency paths change.

The existing CLI examples remain at
[numerical](../../../meow/applications/numerical/) and
[inference](../../../meow/applications/inference/). Their generic example
preparation helper now obtains AI packages from this experimental tree.

Run the pure-Meo CLI regression from the repository root:

```text
python experiments/cli/ai/tests.py --compiler dist/meo.exe
```

The optional native inference example needs an explicitly provided, pinned
Genann source archive. The [offline experiment preparation](prepare_data.py)
combines that adapter with SQLite by reusing Meow's SQLite author helper.
Ordinary SQLite preparation under `meow/packages/prepare_data.py` has no AI
dependency. Nothing downloads a model, library or SDK automatically.
