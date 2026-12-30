#include "nirqoba/Project/ProjectGraph.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/SupplyChain/Lockfile.h"

namespace nirq {
using namespace std;
namespace {

namespace fs = filesystem;

// Adds every directory of `root` to `directories`, deepest last, so a module in
// a subdirectory resolves by its file name. The walk is bounded like the
// standard-library search: a pathological tree cannot hang the driver.
void collect_module_directories(const fs::path& root, int depth,
                               vector<string>& directories) {
  if (depth > 8 || !fs::is_directory(root)) return;
  directories.push_back(root.string());
  vector<fs::path> children;
  error_code ec;
  for (const auto& entry : fs::directory_iterator(root, ec)) {
    if (!entry.is_directory()) continue;
    children.push_back(entry.path());
  }
  sort(children.begin(), children.end());
  for (const fs::path& child : children)
    collect_module_directories(child, depth + 1, directories);
}

// A dependency's project directory is the one the manifest meant, whichever
// spelling reached it: `.` and `..` are resolved before it is compared with
// another dependency, so a cycle through two spellings is still a cycle.
fs::path canonical_dependency(const Manifest& manifest,
                              const ManifestDependency& dependency,
                              bool& is_directory) {
  error_code ec;
  const fs::path candidate = fs::weakly_canonical(
      manifest.root / dependency.path, ec);
  is_directory = !ec && fs::is_directory(candidate);
  return candidate;
}

// The root's own directory in the same canonical form a dependency is compared
// in, so a project that depends back on itself is still seen as a cycle.
fs::path canonical_root(const Manifest& manifest) {
  error_code ec;
  const fs::path canonical = fs::weakly_canonical(manifest.root, ec);
  return ec ? manifest.root : canonical;
}

// A library directory's `.nrqba` files are its package submodules:
// `lib/nirqoba_graphics/core.nrqba` is reachable as `nirqoba_graphics.core`
// when the library publishes `nirqoba_graphics`, and files in nested
// directories keep every path segment: `lib/pkg/sub/leaf.nrqba` is
// `pkg.sub.leaf`. The walk is bounded like the module-directory search and
// sorted so the graph is deterministic and independent of directory iteration.
void collect_submodule_files(const fs::path& directory, const string& prefix,
                             const fs::path& library, int depth,
                             vector<pair<string, fs::path>>& modules_out) {
  if (depth > 8 || !fs::is_directory(directory)) return;
  vector<fs::path> entries;
  error_code ec;
  for (const auto& entry : fs::directory_iterator(directory, ec)) {
    if (ec) break;
    entries.push_back(entry.path());
  }
  sort(entries.begin(), entries.end());
  for (const fs::path& path : entries) {
    error_code entry_ec;
    if (fs::is_directory(path, entry_ec)) {
      const string segment = path.filename().string();
      if (segment.empty() || segment == "." || segment == "..") continue;
      collect_submodule_files(path, prefix + "." + segment, library,
                              depth + 1, modules_out);
      continue;
    }
    if (!fs::is_regular_file(path, entry_ec)) continue;
    if (path.extension() != ".nrqba") continue;
    if (path == library) continue;
    const string stem = path.stem().string();
    if (stem.empty()) continue;
    // A direct sibling named after the package would map to `pkg.pkg` and
    // duplicate the package root, so it stays unregistered like before.
    if (depth == 0 && stem == prefix) continue;
    modules_out.emplace_back(prefix + "." + stem, path);
  }
}

void add_submodule_mappings(const string& package_name,
                            const fs::path& library,
                            vector<ProjectModule>& modules) {
  const fs::path directory = library.parent_path();
  if (!fs::is_directory(directory)) return;
  vector<pair<string, fs::path>> files;
  collect_submodule_files(directory, package_name, library, 0, files);
  sort(files.begin(), files.end());
  for (const auto& [name, file] : files) {
    bool exists = false;
    for (const ProjectModule& module : modules) {
      if (module.name == name && module.file == file) {
        exists = true;
        break;
      }
    }
    if (!exists) modules.push_back(ProjectModule{name, file});
  }
}

class GraphLoader {
 public:
  GraphLoader(DiagnosticEngine& diagnostics, ProjectGraph& graph)
      : diagnostics_(diagnostics), graph_(graph) {}

  bool load(const fs::path& project_dir) {
    Manifest manifest;
    if (!load_manifest(project_dir, manifest, diagnostics_)) return false;

    // The root project's own entry points decide what the build produces; a
    // dependency never supplies a binary entry point to its consumer.
    graph_.root = manifest.root;
    graph_.manifest = manifest;
    append_unique(graph_.link_libs, manifest.link_libs);
    append_unique(graph_.link_search_paths, manifest.link_search_paths);
    // Linker flags keep their order and repeats: `-L dir1 -L dir2` is two
    // flags with two operands, so dropping the second `-L` breaks the pair.
    append_all(graph_.link_args, manifest.link_args);

    const fs::path bin_entry = bin_entry_point(manifest);
    if (manifest.has_bin) {
      if (!fs::exists(bin_entry)) {
        diagnostics_.error(diag::kMissingEntryPoint, SourceLocation{},
                           "'" + manifest.manifest_path().string() +
                               "' names '[bin]' entry point '" +
                               bin_entry.string() + "', which does not exist");
        return false;
      }
      graph_.has_bin = true;
      graph_.bin_entry = bin_entry;
    } else if (fs::exists(bin_entry)) {
      graph_.has_bin = true;
      graph_.bin_entry = bin_entry;
    }

    const fs::path lib_entry = lib_entry_point(manifest);
    if (manifest.has_lib || fs::exists(lib_entry)) {
      if (manifest.has_lib && !fs::exists(lib_entry)) {
        diagnostics_.error(diag::kMissingEntryPoint, SourceLocation{},
                           "'" + manifest.manifest_path().string() +
                               "' names '[lib]' entry point '" +
                               lib_entry.string() + "', which does not exist");
        return false;
      }
      graph_.has_lib = true;
      graph_.lib_entry = lib_entry;
      // A project's own library is importable under the name it publishes, so
      // its test programs reach it exactly as a consumer would.
      const string published = lib_module_name(manifest);
      graph_.modules.push_back(ProjectModule{published, lib_entry});
      add_submodule_mappings(published, lib_entry, graph_.modules);
    }

    // A library-only project needs no `src/` tree: its library and tests are
    // the whole project. A project with a binary (or neither section) still
    // needs somewhere for its source modules to live.
    const fs::path source_root = manifest.root / "src";
    if (fs::is_directory(source_root)) {
      collect_module_directories(source_root, 0, graph_.module_search_paths);
    } else if (!graph_.has_lib) {
      diagnostics_.error(diag::kMissingEntryPoint, SourceLocation{},
                         "project '" + manifest.package_name +
                             "' has no 'src' directory beside '" +
                             manifest.manifest_path().string() + "'");
      return false;
    }

    vector<fs::path> chain{canonical_root(manifest)};
    vector<string> names{manifest.package_name};
    if (!load_dependencies(manifest, chain, names)) return false;

    // A name that two dependencies expose would make `import <name>;` depend on
    // the order the manifests were written in, so it is rejected here.
    for (size_t i = 0; i < graph_.modules.size(); ++i)
      for (size_t j = i + 1; j < graph_.modules.size(); ++j)
        if (graph_.modules[i].name == graph_.modules[j].name) {
          diagnostics_.error(diag::kInvalidManifest, SourceLocation{},
                             "two dependencies expose the module '" +
                                 graph_.modules[i].name +
                                 "'; a project can import each name once");
          return false;
        }
    return !diagnostics_.has_errors();
  }

 private:
  bool load_dependencies(const Manifest& manifest, vector<fs::path>& chain,
                         vector<string>& names) {
    for (const ManifestDependency& dependency : manifest.dependencies) {
      bool is_directory = false;
      const fs::path dependency_root =
          canonical_dependency(manifest, dependency, is_directory);
      if (!is_directory) {
        diagnostics_.error(diag::kInvalidManifest, SourceLocation{},
                           "'" + manifest.manifest_path().string() +
                               "' depends on '" + dependency.name +
                               "' at '" + dependency.path.string() +
                               "', which is not a project directory");
        return false;
      }

      // A dependency that is already being loaded is a cycle: the chain names
      // the projects that led back to it, so the diagnostic can spell it.
      if (const auto found =
              find(chain.begin(), chain.end(), dependency_root);
          found != chain.end()) {
        const size_t start =
            static_cast<size_t>(found - chain.begin());
        string cycle;
        for (size_t i = start; i + 1 < names.size(); ++i)
          cycle += names[i] + " -> ";
        cycle += names.back() + " -> " + dependency.name;
        diagnostics_.error(diag::kDependencyCycle, SourceLocation{},
                           "cyclic path dependency detected: " + cycle);
        return false;
      }

      // A diamond (`A -> B -> D` and `A -> C -> D`) reaches the same project
      // twice. Its modules, link flags and transitive dependencies are already
      // in the graph after the first visit, so the second skips registering
      // them again; its pin must still agree with the one recorded first.
      if (const auto loaded = find_if(
              loaded_.begin(), loaded_.end(),
              [&](const LoadedDependency& entry) {
                return entry.root == dependency_root;
              });
          loaded != loaded_.end()) {
        if (loaded->record.name != dependency.name) {
          diagnostics_.error(
              diag::kDependencyPinViolation, SourceLocation{},
              "dependency at '" + dependency_root.string() +
                  "' is named both '" + loaded->record.name + "' and '" +
                  dependency.name + "'; conflicting dependency names");
          return false;
        }
        if (!dependency.version.empty() &&
            dependency.version != loaded->record.version) {
          diagnostics_.error(
              diag::kDependencyPinViolation, SourceLocation{},
              "dependency '" + dependency.name + "' is pinned to version '" +
                  dependency.version + "' here but '" +
                  loaded->record.version + "' on another path");
          return false;
        }
        if (!dependency.sha256.empty() &&
            dependency.sha256 != loaded->record.tree_sha256) {
          diagnostics_.error(
              diag::kDependencyPinViolation, SourceLocation{},
              "dependency '" + dependency.name + "' is pinned to sha256 '" +
                  dependency.sha256 + "' here but '" +
                  loaded->record.tree_sha256 + "' on another path");
          return false;
        }
        continue;
      }

      Manifest dependency_manifest;
      if (!load_manifest(dependency_root, dependency_manifest, diagnostics_))
        return false;

      const fs::path library = lib_entry_point(dependency_manifest);
      if (!fs::exists(library)) {
        diagnostics_.error(diag::kMissingEntryPoint, SourceLocation{},
                           "dependency '" + dependency.name +
                               "' has no library entry point at '" +
                               library.string() + "'");
        return false;
      }
      // The key in `[dependencies]` is the module name, so it has to be the
      // name the dependency's own manifest publishes; otherwise the same
      // project would be spelled two ways depending on who imports it.
      const string published = lib_module_name(dependency_manifest);
      if (published != dependency.name) {
        diagnostics_.error(
            diag::kInvalidManifest, SourceLocation{},
            "'" + manifest.manifest_path().string() + "' depends on '" +
                dependency.name + "', but its manifest publishes module '" +
                published +
                "'; the key in [dependencies] names the module");
        return false;
      }
      // Enforce the declared dependency pins against the loaded project: the
      // version must equal the dependency's own package version and any pin
      // digest must equal the digest of its manifest plus source/library tree.
      if (!dependency.version.empty() &&
          dependency_manifest.version != dependency.version) {
        diagnostics_.error(
            diag::kDependencyPinViolation, SourceLocation{},
            "dependency '" + dependency.name + "' is pinned to version '" +
                dependency.version + "' but '" + dependency_root.string() +
                "' declares version '" + dependency_manifest.version + "'");
        return false;
      }
      std::string tree_sha256;
      std::string digest_error;
      if (!supplychain::compute_tree_digest(dependency_root, tree_sha256,
                                            digest_error)) {
        diagnostics_.error(
            diag::kDependencyPinViolation, SourceLocation{},
            "dependency '" + dependency.name +
                "' could not be digest-verified: " + digest_error);
        return false;
      }
      if (!dependency.sha256.empty() && dependency.sha256 != tree_sha256) {
        diagnostics_.error(
            diag::kDependencyPinViolation, SourceLocation{},
            "dependency '" + dependency.name + "' is pinned to sha256 '" +
                dependency.sha256 + "' but its manifest and source tree '" +
                dependency_root.string() + "' digest to '" + tree_sha256 +
                "'");
        return false;
      }
      graph_.modules.push_back(ProjectModule{published, library});
      add_submodule_mappings(published, library, graph_.modules);
      graph_.dependencies.push_back(ProjectDependency{
          dependency.name, dependency_manifest.version, tree_sha256,
          dependency_root});
      loaded_.push_back(LoadedDependency{dependency_root,
                                         graph_.dependencies.back()});
      append_unique(graph_.link_libs, dependency_manifest.link_libs);
      append_unique(graph_.link_search_paths,
                    dependency_manifest.link_search_paths);
      append_all(graph_.link_args, dependency_manifest.link_args);

      const fs::path source_root = dependency_manifest.root / "src";
      if (fs::is_directory(source_root))
        collect_module_directories(source_root, 0,
                                   graph_.module_search_paths);
      const fs::path lib_dir = library.parent_path();
      if (fs::is_directory(lib_dir) && lib_dir != source_root)
        collect_module_directories(lib_dir, 0, graph_.module_search_paths);

      chain.push_back(dependency_root);
      names.push_back(dependency.name);
      if (!load_dependencies(dependency_manifest, chain, names)) return false;
      chain.pop_back();
      names.pop_back();
    }
    return true;
  }

  static void append_unique(vector<string>& dst, const vector<string>& src) {
    for (const string& item : src) {
      if (find(dst.begin(), dst.end(), item) == dst.end())
        dst.push_back(item);
    }
  }

  // Linker flags are a sequence, not a set: a flag and its operand must stay
  // together, so the same token may legitimately repeat.
  static void append_all(vector<string>& dst, const vector<string>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
  }

  struct LoadedDependency {
    fs::path root;
    ProjectDependency record;
  };

  DiagnosticEngine& diagnostics_;
  ProjectGraph& graph_;
  vector<LoadedDependency> loaded_;
};

}  // namespace

bool load_project_graph(const fs::path& project_dir, ProjectGraph& out,
                        DiagnosticEngine& diagnostics) {
  out = ProjectGraph{};
  GraphLoader loader(diagnostics, out);
  return loader.load(project_dir);
}

}  // namespace nirq
