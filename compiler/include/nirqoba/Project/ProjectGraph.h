// Project/ProjectGraph.h — the build graph of a multi-file project.
//
// A project is one manifest plus everything it can reach: its own `src/` tree,
// every path dependency (and the dependencies those name), and the module
// mapping each dependency contributes. The graph is the answer to "which files
// belong to this build", so the driver, the resolver and the test command all
// read one structure instead of walking the manifests again.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Project/Manifest.h"

namespace nirq {

struct ProjectModule {
  // The module name the dependency exposes: its key in `[dependencies]`.
  std::string name;
  // The module's library entry point.
  std::filesystem::path file;
};

// A resolved path dependency with the metadata and content pin the graph
// verified. `tree_sha256` is the deterministic digest of the dependency's
// manifest plus its `src/` and `lib/` trees (see SupplyChain/Lockfile.h).
struct ProjectDependency {
  std::string name;
  std::string version;
  std::string tree_sha256;
  std::filesystem::path root;
};

struct ProjectGraph {
  std::filesystem::path root;
  Manifest manifest;
  // The binary entry point. `[bin]` names it, or `src/main.nrqba` does when it
  // exists; a library-only project has none.
  bool has_bin = false;
  std::filesystem::path bin_entry;
  // The library entry point for a project that publishes one.
  bool has_lib = false;
  std::filesystem::path lib_entry;
  // `import <name>;` resolves to `file` for each entry, ahead of the search
  // paths: a dependency is named, not discovered. A library's sibling modules
  // are also registered under dotted names (`package.module`), so
  // `import package.module as alias;` names one file directly.
  std::vector<ProjectModule> modules;
  // Every loaded path dependency, once, with its actual version and digest.
  std::vector<ProjectDependency> dependencies;
  // Every directory under the project's and its dependencies' `src/` trees. A
  // module in a subdirectory is reached by its own file name.
  std::vector<std::string> module_search_paths;
  // Linker libraries and extra linker flags aggregated from the project's and
  // its dependencies' `[build]` sections.
  std::vector<std::string> link_libs;
  std::vector<std::string> link_search_paths;
  std::vector<std::string> link_args;
};

// Reads `<project_dir>/Nirqoba.toml`, every path dependency it names, and the
// `src/` trees under all of them. Reports `NRQ5011` for an unusable manifest,
// `NRQ5012` for a missing entry point, `NRQ5013` for a dependency cycle and
// `NRQ3077` when a declared `version` or `sha256` pin does not match the
// dependency or two paths pin the same dependency inconsistently.
bool load_project_graph(const std::filesystem::path& project_dir,
                        ProjectGraph& out, DiagnosticEngine& diagnostics);

}  // namespace nirq
