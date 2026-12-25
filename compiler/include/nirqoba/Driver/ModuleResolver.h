// Multi-file module dependency resolver and topological sorter (Phase 5).
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Platform/TargetPlatform.h"

namespace nirq {

struct ModuleUnit {
  std::string name;
  std::filesystem::path file_path;
  std::unique_ptr<SourceFile> source_file;
  std::unique_ptr<Program> ast;
  bool is_root = false;
};

class ModuleResolver {
 public:
  explicit ModuleResolver(DiagnosticEngine& diagnostics,
                          std::vector<std::filesystem::path> search_paths = {})
      : diagnostics_(diagnostics), search_paths_(std::move(search_paths)) {
    if (search_paths_.empty()) {
      search_paths_.push_back(std::filesystem::current_path());
    }
  }

  void add_search_path(const std::filesystem::path& path) {
    search_paths_.push_back(path);
  }

  // Adds a `lib/platform` directory. Its subdirectories are target selectors:
  // `common`, `windows`, `windows-x86_64`, `windows-x86_64-msvc`, `msvc`, ...
  // For an import, the most specific selector that matches the target wins.
  // Two equally specific matches are an ambiguity (NRQ2019); no match anywhere
  // is a missing platform implementation (NRQ2020).
  void add_platform_overlay(const std::filesystem::path& directory) {
    platform_overlays_.push_back(directory);
  }

  // A path dependency names the module it exposes, so `import <name>;`
  // resolves to this file before any directory is searched.
  void add_module_mapping(std::string name, std::filesystem::path file) {
    module_mappings_[std::move(name)] = std::move(file);
  }

  // Sets the target every parsed module evaluates `@cfg(...)` against.
  void set_target_platform(TargetPlatform platform) {
    target_platform_ = std::move(platform);
  }

  // Discovers and parses all dependencies starting from root files.
  // Performs cycle detection and returns modules in topological order (dependencies first).
  std::vector<std::unique_ptr<ModuleUnit>> resolve(
      const std::vector<std::filesystem::path>& root_files);

 private:
  enum class NodeState { Unvisited, Visiting, Visited };

  bool load_module(const std::filesystem::path& file_path, bool is_root,
                   const std::string& import_hint, std::string& out_module_name);
  std::filesystem::path find_module_file(const std::string& module_name,
                                         const std::filesystem::path& referencing_file,
                                         const SourceLocation& import_location);
  std::filesystem::path find_platform_overlay_file(
      const std::string& module_name, const SourceLocation& import_location);
  bool dfs_sort(const std::string& module_name,
                std::unordered_map<std::string, NodeState>& states,
                std::vector<std::string>& current_path,
                std::vector<std::string>& sorted_names);

  // Every module parsed so far, plus the source text of a module that failed to
  // lex or parse. Diagnostic rendering needs the source even when resolution
  // fails, so an error path returns this instead of an empty list.
  std::vector<std::unique_ptr<ModuleUnit>> partial_modules();

  // Formats the root-to-`module_name` import chain, ending with `next` when a
  // missing module is being reported.
  std::string import_chain(const std::string& module_name,
                           const std::string& next) const;

  // Per-resolve cache for canonical path keys and module file lookups.
  std::string canonical_key(const std::filesystem::path& path);
  std::unordered_map<std::string, std::string> canonical_cache_;
  std::unordered_map<std::string, std::filesystem::path> resolution_cache_;

  DiagnosticEngine& diagnostics_;
  TargetPlatform target_platform_ = default_target_platform();
  std::vector<std::filesystem::path> search_paths_;
  std::vector<std::filesystem::path> platform_overlays_;
  std::unordered_map<std::string, std::unique_ptr<ModuleUnit>> loaded_modules_;
  std::unordered_map<std::string, std::vector<std::string>> dependency_edges_;
  std::unordered_map<std::string, std::filesystem::path> module_mappings_;
  // The module a file was loaded as, keyed by its canonical path. Two imports
  // that reach one file through different names load it once.
  std::unordered_map<std::string, std::string> loaded_paths_;
  // Canonical module names in deterministic load order. Resolution, partial
  // result assembly and cycle traversal iterate this instead of the unordered
  // module map so diagnostics and dependency order stay stable.
  std::vector<std::string> load_order_;
  // First-discovery parent of each module, used to report dependency chains.
  std::unordered_map<std::string, std::string> parent_module_;
  // Source files whose lex or parse failed before a module unit existed. They
  // are kept so the diagnostic can point at the offending line.
  std::vector<std::pair<std::string, std::unique_ptr<SourceFile>>> failed_sources_;
};


}  // namespace nirq
