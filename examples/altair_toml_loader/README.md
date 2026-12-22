# Altair TOML loader example

A self-contained example that loads an `altair.toml` manifest from disk through
the canonical `tomlsupport` standard module, validates the required Altair
manifest schema, walks every target and dependency, and reports either a
source-positioned manifest error or a classified file-loading error.

The manifest schema and semantic checks live in this example; the standard
module only provides TOML parsing, typed lookups and diagnostics. No Altair
compiler model or repository change is included.

## Run

From the repository root:

```powershell
nirqoba run examples/altair_toml_loader/main.nrqba
nirqoba run examples/altair_toml_loader/main.nrqba -- examples/altair_toml_loader/altair.toml
```

With no argument the example loads `examples/altair_toml_loader/altair.toml`.
Pass a path after `--` to validate another manifest. A missing file reports
`kind io` with the filesystem error code, while malformed TOML reports
`kind parse` with the file path, line and column:

```text
<path>:1:1: unable to read TOML file: <reason> (error <code>)
```

A schema violation, such as a target with `kind = "script"`, prints a
`<section>:<line>:<column>: <message>` diagnostic built from the TOML source
location of the offending value.
