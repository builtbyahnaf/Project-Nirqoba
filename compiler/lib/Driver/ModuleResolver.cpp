#include "nirqoba/Driver/ModuleResolver.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_set>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"

namespace nirq {
using namespace std;

namespace {

// Canonical identity for a source file. Windows paths are case-insensitive, so
// the key folds ASCII letters there; otherwise the same file reached through
// different spellings would load twice. A failed canonicalization still yields
// a stable absolute lexical key rather than an empty one.
// Returns how many target components a `lib/platform/<selector>` directory
// matches, or -1 when the selector does not apply to this target. `common`
// matches everything with specificity 0. Order inside a selector is free:
// `windows-x86_64-msvc` and `x86_64-windows-msvc` are the same specificity.
int platform_selector_specificity(const string& selector,
                                  const TargetPlatform& target) {
  string lower = selector;
  for (char& ch : lower) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  if (lower == "common") return 0;
  if (lower.empty()) return -1;
  const string os_name(target_os_name(target.os));
  const string arch_name(target_arch_name(target.arch));
  const string abi_name(target_abi_name(target.abi));
  string environment = target.environment;
  for (char& ch : environment) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  int specificity = 0;
  size_t start = 0;
  unordered_set<string> matched_categories;
  while (start <= lower.size()) {
    const size_t dash = lower.find('-', start);
    const string token = lower.substr(
        start, dash == string::npos ? string::npos : dash - start);
    if (token.empty()) return -1;
    if (token == os_name) {
      matched_categories.insert("os");
    } else if (token == arch_name) {
      matched_categories.insert("arch");
    } else if (token == abi_name) {
      matched_categories.insert("abi");
    } else if (!environment.empty() && token == environment) {
      matched_categories.insert("environment");
    } else {
      return -1;
    }
    if (dash == string::npos) break;
    start = dash + 1;
  }
  specificity = static_cast<int>(matched_categories.size());
  return specificity > 0 ? specificity : -1;
}

string canonical_path_key(const filesystem::path& path) {
  error_code canonical_error;
  filesystem::path key = filesystem::weakly_canonical(path, canonical_error);
  if (canonical_error) {
    error_code absolute_error;
    key = filesystem::absolute(path, absolute_error);
    if (absolute_error) key = path;
    key = key.lexically_normal();
  }
  string text = key.generic_string();
#ifdef _WIN32
  for (char& ch : text) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
#endif
  return text;
}

}  // namespace

vector<unique_ptr<ModuleUnit>> ModuleResolver::partial_modules() {
  vector<unique_ptr<ModuleUnit>> result;
  result.reserve(loaded_modules_.size() + failed_sources_.size());
  for (const auto& name : load_order_) {
    auto found = loaded_modules_.find(name);
    if (found != loaded_modules_.end() && found->second)
      result.push_back(move(found->second));
  }
  // Any module not in load_order_ would be an internal bookkeeping error;
  // retain it deterministically by name rather than dropping it.
  vector<string> remaining;
  for (const auto& entry : loaded_modules_) {
    if (entry.second) remaining.push_back(entry.first);
  }
  sort(remaining.begin(), remaining.end());
  for (const auto& name : remaining) {
    auto found = loaded_modules_.find(name);
    if (found != loaded_modules_.end() && found->second)
      result.push_back(move(found->second));
  }
  loaded_modules_.clear();
  loaded_paths_.clear();
  load_order_.clear();
  dependency_edges_.clear();
  parent_module_.clear();
  for (auto& entry : failed_sources_) {
    auto unit = make_unique<ModuleUnit>();
    unit->name = entry.first;
    unit->source_file = move(entry.second);
    result.push_back(move(unit));
  }
  failed_sources_.clear();
  return result;
}

string ModuleResolver::import_chain(const string& module_name,
                                    const string& next) const {
  vector<string> chain;
  string current = module_name;
  unordered_set<string> seen;
  while (!current.empty() && seen.insert(current).second) {
    chain.push_back(current);
    const auto parent = parent_module_.find(current);
    if (parent == parent_module_.end()) break;
    current = parent->second;
  }
  reverse(chain.begin(), chain.end());
  string text;
  for (const string& name : chain) {
    if (!text.empty()) text += " -> ";
    text += name;
  }
  if (!next.empty()) {
    if (!text.empty()) text += " -> ";
    text += next;
  }
  return text;
}

string ModuleResolver::canonical_key(const filesystem::path& path) {
  const string lookup = path.generic_string();
  if (const auto found = canonical_cache_.find(lookup);
      found != canonical_cache_.end()) {
    return found->second;
  }
  string key = canonical_path_key(path);
  canonical_cache_.emplace(lookup, key);
  return key;
}

vector<unique_ptr<ModuleUnit>> ModuleResolver::resolve(
    const vector<filesystem::path>& root_files) {
  loaded_modules_.clear();
  loaded_paths_.clear();
  dependency_edges_.clear();
  failed_sources_.clear();
  load_order_.clear();
  parent_module_.clear();
  canonical_cache_.clear();
  resolution_cache_.clear();

  vector<string> root_module_names;
  for (const auto& root_file : root_files) {
    // Naming the same root file twice compiles it once: a second unit would
    // register every declaration again under a renamed module identity.
    const string root_key = canonical_key(root_file);
    if (loaded_paths_.find(root_key) != loaded_paths_.end()) continue;

    string mod_name;
    if (!load_module(root_file, true, "", mod_name)) {
      return partial_modules();
    }
    loaded_paths_[root_key] = mod_name;
    root_module_names.push_back(mod_name);
  }

  // Iteratively resolve imports of all loaded modules.
  vector<string> queue = root_module_names;
  size_t head = 0;
  while (head < queue.size()) {
    const string current_name = queue[head++];
    const auto it = loaded_modules_.find(current_name);
    if (it == loaded_modules_.end() || !it->second->ast) continue;

    const auto& imports = it->second->ast->imports();
    for (const auto& imp : imports) {
      // A dotted import is a package submodule when the full dotted spelling
      // has an exact module mapping. Without a mapping, a two-segment spelling
      // keeps the legacy meaning of a selective import from the first segment
      // (`import module.item;`); a deeper dotted path cannot name a single
      // item, so report the full module as missing rather than misdiagnosing
      // it as an item of the first segment.
      const bool dotted_import = imp->is_dotted() && !imp->is_path_import();
      const bool submodule_import = dotted_import &&
                                    module_mappings_.count(imp->dotted_path()) != 0;
      const bool nested_dotted_missing =
          dotted_import && !submodule_import &&
          imp->dotted_path().find('.', imp->dotted_path().find('.') + 1) !=
              string::npos;
      const string target_mod = submodule_import || nested_dotted_missing
                                    ? imp->dotted_path()
                                    : imp->module_name();

      const filesystem::path target_file =
          find_module_file(target_mod, it->second->file_path,
                           imp->location());
      if (target_file.empty() && diagnostics_.has_errors()) {
        return partial_modules();
      }

      // A builtin's namespace used to be only virtual (`file` was a set of
      // intrinsics and nothing to import). It stays virtual only while no
      // module file backs it: once `lib/std/file.nrqba` exists, `import file;`
      // is an ordinary module import.
      if (target_file.empty() &&
          module_mappings_.count(target_mod) == 0 &&
          (target_mod == "io" || target_mod == "file" ||
           target_mod == "math" || target_mod == "time" ||
           target_mod == "system")) {
        continue;
      }

      if (target_file.empty()) {
        if (!platform_overlays_.empty()) {
          diagnostics_.error(
              diag::kMissingPlatformModule, imp->location(),
              "module '" + target_mod +
                  "' has no applicable platform implementation for target '" +
                  target_platform_.triple + "' under lib/platform (imported by '" +
                  current_name + "'; import chain: " +
                  import_chain(current_name, target_mod) + ")");
        } else {
          diagnostics_.error(
              diag::kModuleNotFound, imp->location(),
              "module '" + target_mod +
                  "' not found in the project's 'src' tree or its path "
                  "dependencies (imported by '" +
                  current_name + "'; import chain: " +
                  import_chain(current_name, target_mod) + ")");
        }
        return partial_modules();
      }

      // One file is one module however many names reach it: a dependency and a
      // file in the tree can both point at it, and loading it twice would
      // define every declaration in it twice. The canonical key also catches
      // the same file reached through a relative spelling or path casing.
      const string target_key = canonical_key(target_file);
      string loaded_name;
      if (const auto already = loaded_paths_.find(target_key);
          already != loaded_paths_.end()) {
        loaded_name = already->second;
      } else {
        if (!load_module(target_file, false, target_mod, loaded_name))
          return partial_modules();
        loaded_paths_[target_key] = loaded_name;
        parent_module_[loaded_name] = current_name;
        queue.push_back(loaded_name);
      }
      // A dependency exposes the name its `[dependencies]` key gave it, so
      // the file it names has to declare that name. A dotted submodule mapping
      // gives its file a package-qualified identity instead (the leaf has
      // already been checked against the declaration while loading), and may
      // legitimately find the file already loaded under a plain module name.
      if (module_mappings_.count(target_mod) != 0 &&
          target_mod.find('.') == string::npos &&
          loaded_name != target_mod) {
        diagnostics_.error(
            diag::kImportConflict, imp->location(),
            "dependency '" + target_mod + "' declares module '" +
                loaded_name + "' in '" + target_file.string() +
                "'; the key in [dependencies] is the module name");
        return partial_modules();
      }
      imp->set_resolved_module(loaded_name);
      if (submodule_import) imp->mark_module_import();
      auto& edges = dependency_edges_[current_name];
      if (find(edges.begin(), edges.end(), loaded_name) == edges.end()) {
        edges.push_back(loaded_name);
      }
    }
  }

  // Detect cycles and perform topological sort using DFS. Roots and remaining
  // modules are visited in deterministic load order, and each module's
  // dependencies are visited in source import order.
  unordered_map<string, NodeState> states;
  for (const auto& name : load_order_) {
    states[name] = NodeState::Unvisited;
  }

  vector<string> current_path;
  vector<string> sorted_names;

  for (const auto& root : root_module_names) {
    if (states[root] == NodeState::Unvisited) {
      if (!dfs_sort(root, states, current_path, sorted_names)) {
        return partial_modules();
      }
    }
  }

  // Also visit any remaining unvisited modules (for example a root that also
  // appeared as a dependency) in deterministic load order.
  for (const auto& name : load_order_) {
    if (states[name] == NodeState::Unvisited) {
      if (!dfs_sort(name, states, current_path, sorted_names)) {
        return partial_modules();
      }
    }
  }

  // Assemble result in sorted order.
  vector<unique_ptr<ModuleUnit>> result;
  result.reserve(sorted_names.size());
  for (const auto& name : sorted_names) {
    auto found = loaded_modules_.find(name);
    if (found != loaded_modules_.end() && found->second) {
      result.push_back(move(found->second));
    }
  }

  return result;
}

static string sanitize_module_identity(const string& raw) {
  string stripped = raw;
  const string ext = ".nrqba";
  if (stripped.size() > ext.size() &&
      stripped.compare(stripped.size() - ext.size(), ext.size(), ext) == 0) {
    stripped.resize(stripped.size() - ext.size());
  }
  string out;
  out.reserve(stripped.size() + 4);
  for (char ch : stripped) {
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        (ch >= '0' && ch <= '9')) {
      out.push_back(ch);
    } else if (ch == '/' || ch == '\\') {
      if (!out.empty() && out.back() != '_') out += "__";
    } else if (!out.empty() && out.back() != '_') {
      out.push_back('_');
    }
  }
  while (!out.empty() && out.back() == '_') out.pop_back();
  if (out.empty() || (out[0] >= '0' && out[0] <= '9')) out = "mod_" + out;
  return out;
}

bool ModuleResolver::load_module(const filesystem::path& file_path, bool is_root,
                                 const string& import_hint,
                                 string& out_module_name) {
  // Binary mode: a 0x1A byte in a source file must not be read as EOF.
  ifstream file(file_path, ios::binary);
  if (!file.is_open()) {
    diagnostics_.error(diag::kMissingSourceFile, SourceLocation{},
                       "could not open source file '" + file_path.string() + "'");
    return false;
  }

  // Read the file once into the final string when its size is known. The old
  // stream-buffer path copied every byte through an extra ostringstream buffer;
  // unusual or shrinking files still fall back to that path.
  string source_text;
  bool read_directly = false;
  file.seekg(0, ios::end);
  const streamoff end = file.tellg();
  if (end == 0) {
    file.seekg(0, ios::beg);
    read_directly = static_cast<bool>(file);
  } else if (end > 0 &&
             static_cast<uint64_t>(end) <=
                 static_cast<uint64_t>(numeric_limits<size_t>::max()) &&
             static_cast<uint64_t>(end) <=
                 static_cast<uint64_t>(numeric_limits<streamsize>::max())) {
    const size_t size = static_cast<size_t>(end);
    if (size <= source_text.max_size()) {
      source_text.resize(size);
      const streamsize count = static_cast<streamsize>(size);
      file.seekg(0, ios::beg);
      if (file && file.read(&source_text[0], count) &&
          file.gcount() == count) {
        read_directly = true;
      }
    }
  }
  if (!read_directly) {
    source_text.clear();
    file.clear();
    file.seekg(0, ios::beg);
    ostringstream ss;
    ss << file.rdbuf();
    source_text = ss.str();
  }

  auto src = make_unique<SourceFile>(file_path.string(), move(source_text));
  Lexer lexer(*src, diagnostics_);
  auto tokens = lexer.tokenize();
  if (diagnostics_.has_errors()) {
    failed_sources_.emplace_back(file_path.stem().string(), move(src));
    return false;
  }

  Parser parser(move(tokens), diagnostics_, target_platform_, src->text());
  auto ast = parser.parse_program();
  if (!ast || diagnostics_.has_errors()) {
    failed_sources_.emplace_back(file_path.stem().string(), move(src));
    return false;
  }

  string mod_name;
  if (ast->module_decl()) {
    mod_name = ast->module_decl()->name();
  } else {
    mod_name = file_path.stem().string();
  }

  // A dotted module mapping gives the file its canonical, package-qualified
  // identity (`nirqoba_graphics.render`), because a `module` declaration
  // cannot contain dots. The leaf must agree with the declaration so a
  // mismatched mapping is reported instead of silently renaming the module.
  if (!import_hint.empty() && import_hint.find('.') != string::npos) {
    if (module_mappings_.count(import_hint) != 0) {
      const string leaf =
          import_hint.substr(import_hint.find_last_of('.') + 1);
      if (mod_name != leaf) {
        diagnostics_.error(
            diag::kImportConflict, SourceLocation{},
            "submodule mapping '" + import_hint +
                "' names '" + file_path.string() +
                "', which declares module '" + mod_name +
                "'; the final segment of a submodule name must match the "
                "module declaration");
        return false;
      }
      mod_name = import_hint;
    }
  }

  // Two distinct source files (for example `dir_a/util.nrqba` and
  // `dir_b/util.nrqba` imported under separate aliases) may share the same
  // filename stem or short module name. Assign a deterministic unique
  // canonical module identity derived from the import path so their symbols
  // and privacy domains stay completely distinct.
  if (loaded_modules_.find(mod_name) != loaded_modules_.end()) {
    const string seed = !import_hint.empty()
                            ? sanitize_module_identity(import_hint)
                            : sanitize_module_identity(
                                  file_path.parent_path().filename().string() +
                                  "/" + file_path.stem().string());
    string candidate = seed;
    int suffix = 2;
    while (loaded_modules_.find(candidate) != loaded_modules_.end()) {
      candidate = seed + "_" + to_string(suffix++);
    }
    mod_name = move(candidate);
  }

  auto unit = make_unique<ModuleUnit>();
  unit->name = mod_name;
  unit->file_path = file_path;
  unit->source_file = move(src);
  unit->ast = move(ast);
  unit->is_root = is_root;

  out_module_name = mod_name;
  load_order_.push_back(mod_name);
  loaded_modules_[mod_name] = move(unit);
  return true;
}

filesystem::path ModuleResolver::find_platform_overlay_file(
    const string& module_name, const SourceLocation& import_location) {
  if (platform_overlays_.empty()) return {};
  const string ext = ".nrqba";
  const string rel = (module_name.size() > ext.size() &&
                      module_name.compare(module_name.size() - ext.size(),
                                          ext.size(), ext) == 0)
                         ? module_name
                         : module_name + ext;
  struct Match {
    filesystem::path file;
    int specificity = 0;
    string selector;
  };
  vector<Match> matches;
  for (const auto& overlay : platform_overlays_) {
    std::error_code ec;
    if (!filesystem::is_directory(overlay, ec)) continue;
    vector<filesystem::path> selectors;
    for (const auto& entry : filesystem::directory_iterator(overlay, ec)) {
      if (ec) break;
      if (entry.is_directory(ec)) selectors.push_back(entry.path());
    }
    sort(selectors.begin(), selectors.end());
    for (const auto& selector_dir : selectors) {
      const string selector = selector_dir.filename().string();
      const int specificity =
          platform_selector_specificity(selector, target_platform_);
      if (specificity < 0) continue;
      const filesystem::path candidate = selector_dir / rel;
      std::error_code file_error;
      if (!filesystem::is_regular_file(candidate, file_error)) continue;
      matches.push_back({candidate, specificity, selector});
    }
  }
  if (matches.empty()) return {};
  int best = 0;
  for (const Match& match : matches) best = max(best, match.specificity);
  vector<Match> winners;
  for (const Match& match : matches) {
    if (match.specificity == best) winners.push_back(match);
  }
  // The same file reached through one base directory twice is not a conflict.
  sort(winners.begin(), winners.end(), [](const Match& a, const Match& b) {
    if (a.file.generic_string() != b.file.generic_string())
      return a.file.generic_string() < b.file.generic_string();
    return a.selector < b.selector;
  });
  winners.erase(unique(winners.begin(), winners.end(),
                       [](const Match& a, const Match& b) {
                         return a.file.generic_string() ==
                                b.file.generic_string();
                       }),
                winners.end());
  if (winners.size() > 1) {
    string candidates;
    for (const Match& match : winners) {
      if (!candidates.empty()) candidates += ", ";
      candidates += "'" + match.selector + "' (" +
                    match.file.generic_string() + ")";
    }
    diagnostics_.error(
        diag::kAmbiguousPlatformModule, import_location,
        "ambiguous platform implementation for module '" + module_name +
            "': target '" + target_platform_.triple +
            "' matches equally specific selectors " + candidates +
            "; keep one selector or use a more specific directory name");
    return {};
  }
  return winners.front().file;
}

filesystem::path ModuleResolver::find_module_file(
    const string& module_name, const filesystem::path& referencing_file,
    const SourceLocation& import_location) {
  // A named module is resolved by its name: the project graph records which
  // file a dependency exposes before any directory is searched.
  if (const auto mapping = module_mappings_.find(module_name);
      mapping != module_mappings_.end()) {
    return mapping->second;
  }

  // Platform overlay directories take precedence over ordinary source paths:
  // `import platform_file;` picks `lib/platform/windows/platform_file.nrqba`
  // before `src/platform_file.nrqba`, and falls back to `common` when no
  // more specific selector matches. Only the winning file is loaded, so files
  // under directories for other targets are never opened.

  // Lookup order depends on the referencing directory and the module name, so
  // both are part of the key. Only found files are cached; a missing module
  // stops resolution with a diagnostic.
  const string directory = referencing_file.parent_path().generic_string();
  string cache_key = to_string(directory.size());
  cache_key += ':';
  cache_key += directory;
  cache_key += module_name;
  if (const auto found = resolution_cache_.find(cache_key);
      found != resolution_cache_.end()) {
    return found->second;
  }
  const auto remember = [&](const filesystem::path& found) {
    resolution_cache_.emplace(cache_key, found);
    return found;
  };

  auto candidate_in = [&](const filesystem::path& base,
                          const string& rel) -> filesystem::path {
    const string ext = ".nrqba";
    const bool has_ext =
        rel.size() > ext.size() &&
        rel.compare(rel.size() - ext.size(), ext.size(), ext) == 0;
    filesystem::path p = base / (has_ext ? rel : (rel + ext));
    // `exists` without an error_code throws on a malformed import path such as
    // `bad*path:name`; a non-regular file (a directory named `foo.nrqba`) is
    // not a module either.
    std::error_code error;
    return filesystem::is_regular_file(p, error) ? p : filesystem::path{};
  };

  if (const filesystem::path overlay =
          find_platform_overlay_file(module_name, import_location);
      !overlay.empty()) {
    return remember(overlay);
  }
  if (diagnostics_.has_errors()) return {};

  // First, check directory of referencing file.
  if (!referencing_file.empty()) {
    filesystem::path candidate =
        candidate_in(referencing_file.parent_path(), module_name);
    if (!candidate.empty()) {
      return remember(candidate);
    }
  }

  // Then check each configured search path.
  for (const auto& sp : search_paths_) {
    filesystem::path candidate = candidate_in(sp, module_name);
    if (!candidate.empty()) {
      return remember(candidate);
    }
  }

  // Namespaced library module fallback: `<dir>_<stem>` resolves to
  // `<search_path>/<dir>/<stem>.nrqba` (e.g. `vulkan_types` -> `vulkan/types.nrqba`,
  // `win32_vulkan` -> `win32/vulkan.nrqba`), avoiding filename collisions across
  // companion libraries (`lib/win32/types.nrqba` vs `lib/vulkan/types.nrqba`).
  if (const size_t sep = module_name.find('_');
      sep != string::npos && sep > 0 && sep + 1 < module_name.size()) {
    const string sub_dir = module_name.substr(0, sep);
    const string stem = module_name.substr(sep + 1);
    for (const auto& sp : search_paths_) {
      filesystem::path candidate = sp / sub_dir / (stem + ".nrqba");
      std::error_code error;
      if (filesystem::is_regular_file(candidate, error)) {
        return remember(candidate);
      }
    }
  }

  return {};
}

bool ModuleResolver::dfs_sort(const string& module_name,
                              unordered_map<string, NodeState>& states,
                              vector<string>& current_path,
                              vector<string>& sorted_names) {
  states[module_name] = NodeState::Visiting;
  current_path.push_back(module_name);

  auto edges_it = dependency_edges_.find(module_name);
  if (edges_it != dependency_edges_.end()) {
    for (const auto& dep : edges_it->second) {
      if (states.find(dep) == states.end()) continue;

      if (states[dep] == NodeState::Visiting) {
        // Cycle detected!
        string cycle_str;
        bool in_cycle = false;
        for (const auto& p : current_path) {
          if (p == dep) in_cycle = true;
          if (in_cycle) {
            cycle_str += p + " -> ";
          }
        }
        cycle_str += dep;

        SourceLocation loc;
        auto mod_it = loaded_modules_.find(module_name);
        if (mod_it != loaded_modules_.end() && mod_it->second->ast) {
          for (const auto& imp : mod_it->second->ast->imports()) {
            if ((imp->has_resolved_module() && imp->resolved_module() == dep) ||
                imp->module_name() == dep || imp->dotted_path() == dep) {
              loc = imp->location();
              break;
            }
          }
        }

        diagnostics_.error(diag::kCyclicDependency, loc,
                           "cyclic module dependency detected: " + cycle_str);
        return false;
      }

      if (states[dep] == NodeState::Unvisited) {
        if (!dfs_sort(dep, states, current_path, sorted_names)) {
          return false;
        }
      }
    }
  }

  current_path.pop_back();
  states[module_name] = NodeState::Visited;
  sorted_names.push_back(module_name);
  return true;
}

}  // namespace nirq
