# Phase 0.983-beta - status

The release label is now `0.983-beta` (`CMakeLists.txt`), up from `0.981-beta`,
and `NIRQOBA_PHASE` is `17`. Compilation is project-aware: a directory with a
`Nirqoba.toml` is built from its manifest and module graph rather than from a
list of files on the command line.

## Manifest: working

`compiler/include/nirqoba/Project/Manifest.h` and
`compiler/lib/Project/Manifest.cpp` read the subset of TOML a project needs:

```toml
[package]
name = "graph"
version = "0.1.0"
authors = ["Muhammad Tahmid Ahnaf"]

[bin]
name = "graph"
path = "src/main.nrqba"

[dependencies]
utils = { path = "deps/utils" }
```

`[lib]` takes a `path` and may publish a `name`; without one the package name is
the module name. Unknown sections and keys are ignored, so a manifest written
for a later feature still loads. A malformed value, a missing `name`, or a
duplicate key is `NRQ5011` with the manifest path and line.

## Project graph: working, with cycle detection

`ProjectGraph::load` resolves the root's `src/` tree, loads each path dependency
recursively, collects every dependency's `src/` tree as a search path, and
records a name-to-file mapping per published module. A dependency that reaches
a project already on the load chain is `NRQ5013`, and the message spells the
chain:

```text
src/beta.nrqba:3:1: error[NRQ3029]: cyclic module dependency detected: alpha -> beta -> alpha
```

A missing `src` tree or entry point is `NRQ5012`. The key in `[dependencies]` is
the module name, so a dependency whose manifest publishes another name is
rejected (`NRQ5011`) instead of being reachable under two spellings.

## Module resolution: one file, one module

`import "name";` is accepted alongside `import name;`
(`Parser::parse_import` reads the literal's value). `ModuleResolver` gained
`add_module_mapping`, which the pipeline fills from the graph and which is
consulted before any directory is searched. Loaded modules are keyed by
canonical path, so a file reached through both a dependency mapping and a
search path is loaded once. A mapping whose file declares a different module
name is rejected, because the manifest named a module the file does not define.

Cross-module generics continue to work: `shared` instantiates `identity<int>`
from `alpha` and `identity<string>` from `main`, and `utils.twice<int>` is
instantiated in `alpha` from the dependency's library.

## Driver: project commands

- `nirqoba build`, `run` and `check` with no source file read
  `./Nirqoba.toml`, use the package name for the artifact, and build the entry
  point the manifest names (or `src/main.nrqba`).
- A library-only project `check`s its `[lib]` entry; `build`/`run` report
  `NRQ5012` ("no binary entry point") rather than failing in the pipeline.
- `--out-dir` creates the directory when it does not exist, so a staged
  artifact never fails on a missing path.
- `nirqoba test` builds and runs every `tests/**/*.nrqba` program from the
  project root, printing `test tests/smoke.nrqba ... ok` and exiting 1 if any
  program fails. Each test is an ordinary program with `main`.
- `nirqoba new` now writes `Nirqoba.toml`, `src/main.nrqba` and
  `src/greeting.nrqba`, and its README uses `nirqoba build` / `nirqoba run`.

## Fixtures

| Fixture | What it pins |
| --- | --- |
| `projects/graph_build` | A manifest, `main` plus `alpha`/`beta`/`shared` in `src/`, and a `utils` path dependency; `run` prints `22`, `42`, `modules` from one linked executable |
| `projects/graph_cycle` | `main -> alpha -> beta -> alpha` fails with `NRQ3029` and the chain, exit 1, no stack overflow |
| `projects/graph_test` | A `[lib]` project whose `tests/smoke.nrqba` and `tests/deep/arithmetic.nrqba` import the library by name; `test` runs both |

`tests/run_tests.py` gained `project_build`, `project_run` and `project_test`
modes. They run from the project directory (optional `project` key) and pass
`--out-dir`, so a project fixture needs no source path or module flags.

## Verification

| Check | Result |
| --- | --- |
| Unit tests | 600 ran, 600 passed |
| Integration suite | 989 total, 989 passed, 0 failed, 0 skipped |
| `nirqoba build` (graph_cycle) | exit 1, `cyclic module dependency detected: alpha -> beta -> alpha` |
| `nirqoba run` (graph_build) | exit 0, `22 / 42 / modules` |
| `nirqoba test` (graph_test) | exit 0, both test programs `ok` |
| `nirqoba --version` | `0.983-beta (Phase 17)` |

Not yet covered: a dependency that itself depends on the root project (a cycle
through a shared third project is covered, but the root-as-dependency case is
only rejected, not tested), and `test` does not build a per-test module
namespace - a test that imports another test's module resolves it from the
`tests/` directory it sits in.
