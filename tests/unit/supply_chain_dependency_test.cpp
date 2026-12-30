// S6 dependency version and content pin tests (1.262-beta).
#include "test_harness.h"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Project/ProjectGraph.h"
#include "nirqoba/SupplyChain/Lockfile.h"

using namespace nirq;

namespace {

namespace fs = std::filesystem;

void write_text(const fs::path& path, const std::string& text) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string tree_digest(const fs::path& dir) {
  std::string digest;
  std::string error;
  if (!supplychain::compute_tree_digest(dir, digest, error)) return "";
  return digest;
}

bool has_diagnostic(const DiagnosticEngine& diagnostics,
                    const std::string& code,
                    const std::string& fragment = {}) {
  for (const Diagnostic& diagnostic : diagnostics.diagnostics()) {
    if (diagnostic.code != code) continue;
    if (fragment.empty() ||
        diagnostic.message.find(fragment) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::string manifest_text(const std::string& name, const std::string& version,
                          const std::string& sections) {
  return "[package]\nname = \"" + name + "\"\nversion = \"" + version +
         "\"\nauthors = [\"Test\"]\n\n" + sections;
}

struct DepFixture {
  fs::path root;
  fs::path app;

  explicit DepFixture(const char* tag) {
    static std::atomic<int> counter{0};
    root = fs::temp_directory_path() /
           (std::string("nrq_s6_dep_") + tag + "_" +
            std::to_string(counter.fetch_add(1)) + "_" +
            std::to_string(std::rand()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "app" / "src", ec);
    app = root / "app";
  }
  ~DepFixture() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }

  void write_lib(const std::string& name, const std::string& version,
                 const std::string& deps = {},
                 const std::string& source =
                     "int function lib_fn() { return 1; }\n",
                 const std::string& lib_name = {}) {
    const fs::path dir = root / name;
    const std::string published = lib_name.empty() ? name : lib_name;
    write_text(dir / "Nirqoba.toml",
               manifest_text(name, version,
                             "[lib]\nname = \"" + published +
                                 "\"\npath = \"src/lib.nrqba\"\n\n"
                                 "[dependencies]\n" +
                                 deps));
    write_text(dir / "src" / "lib.nrqba", source);
  }

  void write_app(const std::string& deps,
                 const std::string& source =
                     "int function main() { return 0; }\n") {
    write_text(app / "Nirqoba.toml",
               manifest_text("app", "1.0.0",
                             "[bin]\nname = \"app\"\npath = "
                             "\"src/main.nrqba\"\n\n[dependencies]\n" +
                                 deps));
    write_text(app / "src" / "main.nrqba", source);
  }
};

}  // namespace

TEST(SupplyChainDependencyPin, AcceptsMatchingVersionAndDigestPins) {
  DepFixture fx("accept");
  fx.write_lib("dep", "0.2.0");
  const std::string digest = tree_digest(fx.root / "dep");
  ASSERT_EQ(digest.size(), std::size_t{64});
  fx.write_app("dep = { path = \"../dep\", version = \"0.2.0\", sha256 = "
               "\"" +
               digest + "\" }\n");

  DiagnosticEngine diagnostics;
  ProjectGraph graph;
  ASSERT_TRUE(load_project_graph(fx.app, graph, diagnostics));
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_EQ(graph.dependencies.size(), std::size_t{1});
  ASSERT_EQ(graph.dependencies[0].name, std::string("dep"));
  ASSERT_EQ(graph.dependencies[0].version, std::string("0.2.0"));
  ASSERT_EQ(graph.dependencies[0].tree_sha256, digest);
  ASSERT_TRUE(fs::equivalent(graph.dependencies[0].root, fx.root / "dep"));
  bool module_found = false;
  for (const ProjectModule& module : graph.modules) {
    if (module.name == "dep") module_found = true;
  }
  ASSERT_TRUE(module_found);
}

TEST(SupplyChainDependencyPin, RecordsActualIdentityWithoutPins) {
  DepFixture fx("unpinned");
  fx.write_lib("dep", "0.2.0");
  const std::string digest = tree_digest(fx.root / "dep");
  fx.write_app("dep = { path = \"../dep\" }\n");

  DiagnosticEngine diagnostics;
  ProjectGraph graph;
  ASSERT_TRUE(load_project_graph(fx.app, graph, diagnostics));
  ASSERT_EQ(graph.dependencies.size(), std::size_t{1});
  ASSERT_EQ(graph.dependencies[0].name, std::string("dep"));
  ASSERT_EQ(graph.dependencies[0].version, std::string("0.2.0"));
  ASSERT_EQ(graph.dependencies[0].tree_sha256, digest);
}

TEST(SupplyChainDependencyPin, RejectsVersionMismatch) {
  DepFixture fx("version");
  fx.write_lib("dep", "0.2.0");
  fx.write_app("dep = { path = \"../dep\", version = \"9.9.9\" }\n");

  DiagnosticEngine diagnostics;
  ProjectGraph graph;
  ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
  ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ3077",
                             "pinned to version '9.9.9'"));
}

TEST(SupplyChainDependencyPin, RejectsDigestMismatchAndTreeChange) {
  DepFixture fx("digest");
  fx.write_lib("dep", "0.2.0");
  const std::string digest = tree_digest(fx.root / "dep");
  ASSERT_EQ(digest.size(), std::size_t{64});

  // A well-formed pin that names the wrong tree fails closed.
  fx.write_app("dep = { path = \"../dep\", sha256 = \"" +
               std::string(64, 'a') + "\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ3077",
                               "pinned to sha256"));
  }

  // The matching pin passes...
  fx.write_app("dep = { path = \"../dep\", sha256 = \"" + digest + "\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_TRUE(load_project_graph(fx.app, graph, diagnostics));
  }

  // ...until the dependency's manifest or source tree changes.
  fx.write_lib("dep", "0.2.0", {},
               "int function lib_fn() { return 2; }\n");
  const std::string changed = tree_digest(fx.root / "dep");
  ASSERT_TRUE(changed != digest);
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ3077",
                               "pinned to sha256"));
  }
}

TEST(SupplyChainDependencyPin, AllowsConsistentDiamondAndRejectsConflicts) {
  DepFixture fx("diamond");
  fx.write_lib("d", "0.2.0");
  fx.write_lib("b", "1.0.0", "d = { path = \"../d\" }\n");
  fx.write_lib("c", "1.0.0", "d = { path = \"../d\" }\n");
  fx.write_app("b = { path = \"../b\" }\nc = { path = \"../c\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_TRUE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_EQ(graph.dependencies.size(), std::size_t{3});
    int d_modules = 0;
    for (const ProjectModule& module : graph.modules) {
      if (module.name == "d") ++d_modules;
    }
    ASSERT_EQ(d_modules, 1);
  }

  // Two paths that pin the same project to different versions conflict.
  fx.write_lib("c", "1.0.0",
               "d = { path = \"../d\", version = \"9.9.9\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ3077",
                               "on another path"));
  }

  // Two paths that pin different digests conflict even when the first pin is
  // the real digest.
  const std::string digest = tree_digest(fx.root / "d");
  fx.write_lib("b", "1.0.0",
               "d = { path = \"../d\", sha256 = \"" + digest + "\" }\n");
  fx.write_lib("c", "1.0.0",
               "d = { path = \"../d\", sha256 = \"" +
                   std::string(64, 'e') + "\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ3077",
                               "on another path"));
  }

  // Identical pins on both paths pass.
  fx.write_lib("c", "1.0.0",
               "d = { path = \"../d\", version = \"0.2.0\", sha256 = \"" +
                   digest + "\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_TRUE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_EQ(graph.dependencies.size(), std::size_t{3});
  }

  // Reaching one project under two dependency keys is a name conflict.
  fx.write_app("d = { path = \"../d\" }\nalias = { path = \"../d\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ3077",
                               "conflicting dependency names"));
  }
}

TEST(SupplyChainDependencyPin, RejectsCycleMalformedPinsAndModuleMismatch) {
  DepFixture fx("malformed");
  fx.write_lib("dep", "0.2.0");

  // A dependency that leads back to the root is still a cycle.
  fx.write_lib("dep", "0.2.0", "app = { path = \"../app\" }\n");
  fx.write_app("dep = { path = \"../dep\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ5013"));
  }
  fx.write_lib("dep", "0.2.0");

  struct Case {
    const char* deps;
    const char* fragment;
  };
  const Case cases[] = {
      {"dep = { path = \"../dep\", registry = \"x\" }\n",
       "unknown dependency field 'registry'"},
      {"dep = { path = \"../dep\", path = \"../dep\" }\n",
       "repeats field 'path'"},
      {"dep = { path = \"../dep\" }\ndep = { path = \"../dep\" }\n",
       "listed more than once"},
      {"dep = { path = \"../dep\", sha256 = \"ABC\" }\n",
       "64 lowercase hex digits"},
      {"dep = { version = \"0.2.0\" }\n", "has no 'path'"},
  };
  for (const Case& entry : cases) {
    fx.write_app(entry.deps);
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ5011", entry.fragment));
  }

  // The dependency key must name the module the dependency publishes.
  fx.write_lib("dep", "0.2.0", {}, "int function lib_fn() { return 1; }\n",
               "published_name");
  fx.write_app("dep = { path = \"../dep\" }\n");
  {
    DiagnosticEngine diagnostics;
    ProjectGraph graph;
    ASSERT_FALSE(load_project_graph(fx.app, graph, diagnostics));
    ASSERT_TRUE(has_diagnostic(diagnostics, "NRQ5011"));
  }
}
