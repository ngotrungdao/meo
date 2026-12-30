# Generate the binding author inputs

Run these commands from `tools/bindgen` in a source checkout. The
generator reads paths relative to this directory and needs only Meo.

```text
meo build --locked --offline
meo run -- --check
```

After reviewing an input change, run `meo run -- --write` and review
the diff under [the binding author](../bind/src/bindtool). Both outputs
are computed before the first write. Each file is published separately.
Check mode never writes generated sources.

| Output | Maintained inputs |
| --- | --- |
| `data.meo` | [Sample recipes](recipes.json) and the Unicode 17 case folding table in [the standard library](../../stdlib/text/native/unicode/unicode_case_data.h) |
| `template.meo` | Support header, worker and event templates in [scripts](../../scripts) |

Keep the recipe keys sorted and preserve the reviewed provider versions,
file contents and hashes. The [quick regression](../../tests/interop/author/bind_generator.py)
reconstructs the recipes independently from the provider fixtures. Update
both when the sample contract changes. The same test checks stale output,
duplicate fragments, overlapping Unicode ranges, invalid JSON and retry.

From the repository root, run `python -B tests/run.py --id bindgen`
with the installed compiler. The [rule audit](../../scripts/check_bind_rules.py)
uses Python syntax trees to compare the reviewed rule sources with the
Meo implementation. Run `python -B scripts/check_bind_rules.py --check`
when changing those rules.
