#include "nirqoba/Driver/CompilationPipeline.h"
#include "nirqoba/Lowering/TirToMlir.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "mlir/IR/BuiltinAttributes.h"
#include "mlir/IR/DialectRegistry.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Pass/PassManager.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Metadata.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"

#include "nirqoba/Backend/LLVMEmitter.h"
#include "nirqoba/Backend/ObjectEmitter.h"
#include "nirqoba/Backend/TargetInfo.h"
#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Lowering/DataLayout.h"
#include "nirqoba/NVE/Assurance.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/Diagnostics/DiagnosticRenderer.h"
#include "nirqoba/Driver/LinkerEnvironment.h"
#include "nirqoba/Driver/ModuleResolver.h"
#include "nirqoba/Driver/ProcessRunner.h"
#include "nirqoba/Frontend/AstPrinter.h"
#include "nirqoba/Lowering/PassPipeline.h"
#include "nirqoba/Platform/TargetPlatform.h"
#include "nirqoba/SupplyChain/Digest.h"
#include "nirqoba/Lowering/RegisterDialects.h"
#include "nirqoba/Lowering/TirToMlir.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/Printing.h"
#include "nirqoba/TIR/Verifier.h"

namespace nirq {
using namespace std;
namespace {

namespace fs = filesystem;

bool file_exists(const string& path) {
  ifstream f(path);
  return f.good();
}

// Windows import libraries that accompany a runtime or binding module have no
// POSIX counterpart. The Linux link drops them rather than failing on
// `cannot find -luser32`; any real call to a Win32 symbol still fails at link
// time, which is the correct diagnostic for a genuinely Windows-only program.
bool is_windows_only_link_library(const string& raw) {
  string name;
  name.reserve(raw.size());
  for (const char ch : raw) {
    name.push_back(static_cast<char>(
        std::tolower(static_cast<unsigned char>(ch))));
  }
  if (name.size() > 4 && name.compare(name.size() - 4, 4, ".lib") == 0)
    name.erase(name.size() - 4);
  static const char* const kWindowsOnly[] = {
      "advapi32", "bcrypt", "comctl32", "comdlg32", "crypt32", "d3d11",
      "d3d12", "d3dcompiler", "dxgi",  "gdi32",   "gdiplus", "imm32",
      "kernel32", "msimg32",  "ole32", "opengl32", "rpcrt4", "secur32",
      "shell32",  "shlwapi",  "user32", "uuid",     "winmm",  "winspool",
      "ws2_32",
  };
  for (const char* entry : kWindowsOnly) {
    if (name == entry) return true;
  }
  return false;
}

string get_executable_dir() {
#ifdef _WIN32
  wchar_t buf[4096] = {};
  if (GetModuleFileNameW(nullptr, buf, 4096) != 0) {
    // The path is UTF-16; widen each character to the byte it actually needs
    // instead of truncating non-ASCII directory names to their low byte.
    const int length = static_cast<int>(wcslen(buf));
    const int needed = WideCharToMultiByte(CP_UTF8, 0, buf, length, nullptr, 0,
                                           nullptr, nullptr);
    if (needed > 0) {
      string path(static_cast<size_t>(needed), '\0');
      WideCharToMultiByte(CP_UTF8, 0, buf, length, path.data(), needed, nullptr,
                          nullptr);
      auto sep = path.find_last_of("/\\");
      if (sep != string::npos) return path.substr(0, sep);
    }
  }
  return ".";
#else
  char buffer[4096] = {};
  const ssize_t length = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
  if (length <= 0) return ".";
  string path(buffer, static_cast<size_t>(length));
  const size_t sep = path.find_last_of('/');
  if (sep == string::npos) return ".";
  if (sep == 0) return "/";
  return path.substr(0, sep);
#endif
}

// The runtime is built in two configurations from one source list; the compiler
// chooses between them at link time. Nothing is decided at run time, so the
// production binary contains no branch, counter or symbol for the development
// instrumentation. The file name, the ABI symbol the module requires and the
// lowering's instrumentation all come from the same RuntimeConfiguration, so a
// build cannot pick one without the others.
string locate_runtime_lib(const string& file_name) {
  const string exe_dir = get_executable_dir();
#ifdef _WIN32
  const vector<string> candidates = {
    exe_dir + "\\" + file_name,
    exe_dir + "\\..\\lib\\" + file_name,
    exe_dir + "\\..\\runtime\\" + file_name,
    exe_dir + "\\..\\..\\build\\msvc-dev\\lib\\" + file_name,
    exe_dir + "\\..\\..\\build\\msvc-release\\lib\\" + file_name,
    "lib\\" + file_name,
    "build\\msvc-dev\\lib\\" + file_name,
    "build\\msvc-release\\lib\\" + file_name,
    file_name,
  };
#else
  const vector<string> candidates = {
    exe_dir + "/" + file_name,
    exe_dir + "/../lib/" + file_name,
    exe_dir + "/../runtime/" + file_name,
    exe_dir + "/../linux-runtime/" + file_name,
    exe_dir + "/../../build/linux-dev/lib/" + file_name,
    exe_dir + "/../../build/linux-release/lib/" + file_name,
    exe_dir + "/lib/" + file_name,
    "lib/" + file_name,
    "build/linux-dev/lib/" + file_name,
    "build/linux-release/lib/" + file_name,
    "build/linux/lib/" + file_name,
    file_name,
  };
#endif

  for (const auto& path : candidates) {
    if (file_exists(path)) return path;
  }
  return {};
}

#ifndef _WIN32
bool looks_like_llvm_lib_dir(const fs::path& dir) {
  std::error_code ec;
  return fs::is_directory(dir, ec) &&
         (fs::exists(dir / "libLLVM.so", ec) ||
          fs::exists(dir / "libLLVM-23.so", ec) ||
          fs::exists(dir / "libLLVMCore.a", ec));
}
#endif

// Finds the LLVM profile runtime. The main LLVM SDK ships compiler headers and
// libraries but not compiler-rt, so PGO builds prefer the runtime built from
// the vendored compiler-rt sources, then fall back to the packaged clang
// toolchain.
string locate_profile_runtime_lib() {
  if (const char* explicit_path = std::getenv("NIRQOBA_PROFILE_RUNTIME");
      explicit_path != nullptr && explicit_path[0] != '\0') {
    if (file_exists(explicit_path)) return explicit_path;
    return {};
  }
#ifdef _WIN32
  // Prefer the runtime built alongside this compiler: it is compiled from the
  // same compiler-rt revision as the LLVM SDK, so its raw profile format
  // matches the instrumentation. A system clang runtime can be a different
  // version and reject the counters, leaving default.profraw empty.
  const fs::path exe_dir = get_executable_dir();
  for (const fs::path& bundled : {
           exe_dir / ".." / "lib" / "clang_rt.profile-x86_64.lib",
           exe_dir / ".." / ".." / "runtime" / "clang_rt.profile-x86_64.lib",
           exe_dir / "clang_rt.profile-x86_64.lib",
       }) {
    std::error_code ec;
    if (fs::exists(bundled, ec)) return bundled.string();
  }

  vector<fs::path> roots;
  roots.push_back(exe_dir / ".." / ".." / "toolchain");
  roots.push_back(fs::path("toolchain"));

  for (const fs::path& root : roots) {
    std::error_code error;
    if (!fs::exists(root, error)) continue;
    for (const fs::directory_entry& toolchain :
         fs::directory_iterator(root, error)) {
      if (!toolchain.is_directory()) continue;
      const fs::path clang_root = toolchain.path() / "lib" / "clang";
      if (!fs::exists(clang_root, error)) continue;
      for (const fs::directory_entry& version :
           fs::directory_iterator(clang_root, error)) {
        const fs::path library = version.path() / "lib" / "windows" /
                                 "clang_rt.profile-x86_64.lib";
        if (fs::exists(library, error)) return library.string();
      }
    }
  }
  return {};
#else

#if defined(__aarch64__)
  const char* arch = "aarch64";
#elif defined(__x86_64__)
  const char* arch = "x86_64";
#else
  const char* arch = "x86_64";
#endif
  const string archive_name = string("libclang_rt.profile-") + arch + ".a";

  // Prefer the runtime built alongside this compiler: it is compiled from the
  // same compiler-rt revision as the LLVM SDK, so its raw profile format
  // matches the instrumentation. A system clang runtime can be a different
  // version and reject the counters, leaving default.profraw empty.
  const fs::path exe_dir = get_executable_dir();
  for (const fs::path& bundled : {
           exe_dir / ".." / "lib" / archive_name,
           exe_dir / ".." / "runtime" / archive_name,
           exe_dir / archive_name,
       }) {
    std::error_code ec;
    if (fs::exists(bundled, ec)) return bundled.string();
  }

  vector<fs::path> clang_roots;
  clang_roots.push_back(exe_dir / ".." / ".." / "toolchain");
  clang_roots.push_back(exe_dir / ".." / "lib");
  clang_roots.push_back(fs::path("toolchain"));
  clang_roots.push_back(fs::path("/usr/lib/clang"));
  for (const char* pattern_root : {"/usr/lib", "/usr/local/lib"}) {
    std::error_code ec;
    for (const fs::directory_entry& entry :
         fs::directory_iterator(pattern_root, ec)) {
      if (!entry.is_directory(ec)) continue;
      const string name = entry.path().filename().string();
      if (name.rfind("llvm-", 0) == 0)
        clang_roots.push_back(entry.path() / "lib" / "clang");
    }
  }

  for (const fs::path& root : clang_roots) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) continue;
    const fs::path direct_linux = root / "lib" / "linux" / archive_name;
    if (fs::exists(direct_linux, ec)) return direct_linux.string();
    for (const fs::directory_entry& version :
         fs::directory_iterator(root, ec)) {
      if (!version.is_directory(ec)) continue;
      const fs::path library =
          version.path() / "lib" / "linux" / archive_name;
      if (fs::exists(library, ec)) return library.string();
    }
  }

  for (const fs::path& root : clang_roots) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) continue;
    if (looks_like_llvm_lib_dir(root) &&
        fs::exists(root / archive_name, ec))
      return (root / archive_name).string();
  }
  return {};
#endif
}

#ifndef _WIN32
// OpenSSL's runtime shared objects are commonly installed without the
// unversioned development symlinks (`libssl.so` / `libcrypto.so`) that the
// linker needs for `-lssl` / `-lcrypto`. Fall back to the versioned sonames via
// `-l:libssl.so.3` when the development symlinks are absent so programs link
// against an OpenSSL runtime package alone.
vector<string> openssl_link_args(const LinkerEnvironment& linker_env,
                                 const string& runtime_lib) {
  vector<string> lib_dirs = linker_env.lib_dirs;
  {
    std::error_code ec;
    const fs::path runtime_dir = fs::path(runtime_lib).parent_path();
    if (!runtime_dir.empty() && fs::is_directory(runtime_dir, ec)) {
      lib_dirs.push_back(runtime_dir.string());
    }
  }
  if (const char* library_path = std::getenv("LIBRARY_PATH");
      library_path != nullptr && library_path[0] != '\0') {
    string entry;
    for (const char* p = library_path;; ++p) {
      if (*p == ':' || *p == '\0') {
        if (!entry.empty()) lib_dirs.push_back(entry);
        entry.clear();
        if (*p == '\0') break;
      } else {
        entry.push_back(*p);
      }
    }
  }
  for (const char* dir : {"/usr/lib/x86_64-linux-gnu", "/lib/x86_64-linux-gnu",
                          "/usr/lib/aarch64-linux-gnu", "/lib/aarch64-linux-gnu",
                          "/usr/lib64", "/lib64", "/usr/lib", "/lib",
                          "/usr/local/lib", "/usr/local/lib64"}) {
    lib_dirs.push_back(dir);
  }

  for (const auto& dir : lib_dirs) {
    std::error_code ec;
    const fs::path base(dir);
    if (fs::exists(base / "libssl.so", ec) &&
        fs::exists(base / "libcrypto.so", ec)) {
      return {"-lssl", "-lcrypto"};
    }
  }
  for (const char* version : {"3", "1.1", "1.0.0"}) {
    const string ssl_name = string("libssl.so.") + version;
    const string crypto_name = string("libcrypto.so.") + version;
    for (const auto& dir : lib_dirs) {
      std::error_code ec;
      const fs::path base(dir);
      if (fs::exists(base / ssl_name, ec) &&
          fs::exists(base / crypto_name, ec)) {
        return {"-l:" + ssl_name, "-l:" + crypto_name};
      }
    }
  }
  return {"-lssl", "-lcrypto"};
}
#endif

bool ends_with(string_view str, string_view suffix) {
  return str.size() >= suffix.size() &&
         str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The entry module is the one that defines `main`. Its functions keep bare
// symbol names; every other module qualifies them as `module.name`.
bool defines_main(const ModuleUnit& unit) {
  if (!unit.ast) return false;
  for (const auto& function : unit.ast->functions()) {
    if (function->name() == "main") return true;
  }
  return false;
}

// Renders every diagnostic with the source file it belongs to and returns the
// exit code the driver should report for a compilation failure. Debug builds
// (`--debug-enabled`) render relocatable Rust-style diagnostics with fix hints;
// release builds keep the compact zero-overhead renderer.
DiagnosticRenderOptions render_options_for(const PipelineOptions& options) {
  DiagnosticRenderOptions render_opts;
  render_opts.debug_style =
      options.emit_debug_info || is_development(options.runtime_configuration);
  render_opts.format = options.json_diagnostics
                           ? DiagnosticFormat::Json
                           : DiagnosticFormat::Human;
  render_opts.color = diagnostic_color_enabled();
  render_opts.suppress_warnings =
      options.ignore_warnings && !options.json_diagnostics;
  return render_opts;
}

// Writes the dependency list for every module file the resolver read. Paths are
// made absolute and lexically normalized (no symlink resolution, so the output
// does not depend on filesystem identity) and sorted for deterministic output.
vector<string> collect_module_paths(
    const vector<unique_ptr<ModuleUnit>>& units) {
  vector<string> paths;
  paths.reserve(units.size());
  for (const auto& unit : units) {
    if (!unit || unit->file_path.empty()) continue;
    error_code ec;
    fs::path normalized = fs::absolute(unit->file_path, ec);
    if (ec) normalized = unit->file_path;
    normalized = normalized.lexically_normal();
    const string text = normalized.generic_string();
    if (!text.empty()) paths.push_back(text);
  }
  sort(paths.begin(), paths.end());
  paths.erase(unique(paths.begin(), paths.end()), paths.end());
  return paths;
}

bool write_dep_info(const PipelineOptions& options,
                    const vector<unique_ptr<ModuleUnit>>& units,
                    DiagnosticEngine& diagnostics) {
  const vector<string> paths = collect_module_paths(units);
  string content;
  for (const string& path : paths) {
    content += path;
    content += "\n";
  }
  string write_error;
  if (!supplychain::write_file_atomic(options.dep_info_path, content,
                                      write_error)) {
    diagnostics.error(diag::kDependencyInfoFailed, SourceLocation{},
                      "cannot write dependency information to '" +
                          options.dep_info_path + "': " + write_error);
    return false;
  }
  return true;
}

std::vector<nve::FunctionVerification> collect_nve_verifications(
    const std::vector<std::unique_ptr<ModuleUnit>>& units) {
  std::vector<nve::FunctionVerification> verifications;
  for (const auto& unit : units) {
    if (!unit || !unit->ast) continue;
    for (const nve::FunctionVerification& entry : unit->ast->verifications())
      verifications.push_back(entry);
  }
  return verifications;
}

std::vector<nve::FunctionVerification> collect_tir_nve_verifications(
    const tir::Module& module) {
  std::vector<nve::FunctionVerification> verifications;
  for (const auto& function : module.functions()) {
    if (function && function->verification() != nullptr)
      verifications.push_back(*function->verification());
  }
  return verifications;
}

bool check_nve_manifest(const std::string& stage,
                        const std::string& expected,
                        const std::string& actual,
                        DiagnosticEngine& diagnostics) {
  if (expected == actual) return true;
  std::string difference;
  nve::compare_manifests(expected, actual, difference);
  diagnostics.error(diag::kVerifyPipelineIntegrity, SourceLocation{},
                    "NVE verification integrity failure at " + stage + ": " +
                        (difference.empty() ? "verification manifest does not "
                                              "match the static engine result"
                                            : difference));
  return false;
}

int fail_with(const DiagnosticEngine& diagnostics,
              const vector<const SourceFile*>& sources,
              const PipelineOptions& options) {
  render_diagnostics(diagnostics, sources, render_options_for(options));
  return 1;
}

bool stdin_is_interactive() {
#ifdef _WIN32
  DWORD mode = 0;
  const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
  return input != nullptr && input != INVALID_HANDLE_VALUE &&
         GetConsoleMode(input, &mode) != 0;
#else
  return isatty(STDIN_FILENO) != 0;
#endif
}

// Asks once after semantic analysis when High-severity warnings were emitted.
// Only an explicit Y/y confirms; N, any other answer, or closed/redirected
// input aborts deterministically (the caller maps that to exit code 5).
bool confirm_high_warnings() {
  cerr << "Do you want to ignore this warning and still continue anyway? "
          "(Not recommended)\n"
       << "Y = Confirm. N = Abort.\n";
  cerr.flush();
  string response;
  if (!getline(cin, response)) return false;
  const size_t first = response.find_first_not_of(" \t\r\n");
  if (first == string::npos) return false;
  const size_t last = response.find_last_not_of(" \t\r\n");
  const string answer = response.substr(first, last - first + 1);
  return answer == "Y" || answer == "y";
}

}  // namespace

int run_pipeline(const PipelineOptions& options,
                 DiagnosticEngine& diagnostics) {
  diagnostics.set_warning_filter(options.warning_filter);
  const vector<const SourceFile*> no_sources;

  if (options.source_paths.empty()) {
    diagnostics.error(diag::kMissingSourceFile, SourceLocation{},
                      "no source file was given to the compiler");
    render_diagnostics(diagnostics, no_sources, render_options_for(options));
    return 2;
  }

  // Step 1: validate the extension and readability of every root file before
  // resolution starts, so a typo is reported as an input error (exit 3) rather
  // than as a mystery about a module that "cannot be found".
  for (const string& path : options.source_paths) {
    if (!ends_with(path, ".nrqba")) {
      diagnostics.error(diag::kInvalidSourceExtension, SourceLocation{},
                        "source file '" + path +
                            "' must have extension '.nrqba' (ADR 0002)");
      render_diagnostics(diagnostics, no_sources, render_options_for(options));
      return 1;
    }
    ifstream probe(path);
    if (!probe.good()) {
      diagnostics.error(diag::kMissingSourceFile, SourceLocation{},
                        "cannot open source file '" + path + "'");
      render_diagnostics(diagnostics, no_sources, render_options_for(options));
      return 3;  // Exit code 3: input I/O error
    }
  }

  // Target resolution comes before module loading because the target decides
  // `@cfg(...)` predicates, the compile-time capability set, which search paths
  // apply and whether an executable can be linked at all.
  OptimizationOptions backend_options;
  backend_options.level = options.optimization_level;
  backend_options.ipo = options.ipo_mode;
  backend_options.pgo = options.pgo_mode;
  backend_options.pgo_profile_path = options.pgo_profile_path;
  backend_options.pgo_cold = options.pgo_cold_mode;
  backend_options.target_profile = options.target_profile;
  backend_options.target_triple = options.target_triple;
  backend_options.target_cpu = options.target_cpu;
  backend_options.target_features = options.target_features;
  backend_options.remarks = !options.emit_remarks
      ? RemarkMode::None
      : (options.remarks_missed_only ? RemarkMode::Missed
                                     : RemarkMode::All);
  backend_options.remark_filter = options.remark_filter;

  TargetConfiguration target_config;
  if (!resolve_target_configuration(backend_options, target_config,
                                    diagnostics)) {
    render_diagnostics(diagnostics, no_sources, render_options_for(options));
    return 1;
  }

  TargetPlatform target_platform =
      build_target_platform(target_config.triple, host_target_triple());
  if (!apply_capability_overrides(target_platform, options.capability_overrides,
                                  diagnostics)) {
    render_diagnostics(diagnostics, no_sources, render_options_for(options));
    return 2;
  }
  for (const string& symbol : options.cfg_symbols) {
    string symbol_error;
    if (!parse_cfg_symbol_name(symbol, symbol_error)) {
      diagnostics.error(diag::kInvalidCommandLine, SourceLocation{},
                        symbol_error);
      render_diagnostics(diagnostics, no_sources, render_options_for(options));
      return 2;
    }
    target_platform.cfg_symbols.insert(symbol);
  }
  if (options.capture != nullptr) {
    options.capture->target_triple = target_config.triple;
    options.capture->capabilities.assign(target_platform.capabilities.begin(),
                                         target_platform.capabilities.end());
    options.capture->cfg_symbols.assign(target_platform.cfg_symbols.begin(),
                                        target_platform.cfg_symbols.end());
  }
  if (!target_platform.link_supported && options.emit == EmitKind::Exe) {
    diagnostics.error(
        diag::kCrossTargetLinkUnsupported, SourceLocation{},
        "cannot link an executable for target '" + target_config.triple +
            "': " + target_platform.link_support_note);
    render_diagnostics(diagnostics, no_sources, render_options_for(options));
    return 2;
  }

  // Step 2: build the module graph. The resolver parses every reachable file,
  // reports cycles and missing modules, and returns the modules in dependency
  // order so a consumer is always checked after the module it imports.
  vector<fs::path> root_paths;
  root_paths.reserve(options.source_paths.size());
  for (const string& path : options.source_paths) {
    root_paths.emplace_back(path);
  }

  vector<fs::path> search_paths;
  search_paths.reserve(options.module_search_paths.size());
  for (const string& path : options.module_search_paths) {
    search_paths.emplace_back(path);
  }
  vector<fs::path> platform_overlays;

  // The standard library lives beside the program: walk up from each root source
  // until a `lib/std` directory is found. Its modules resolve by their own file
  // name, so `import result;` finds lib/std/result.nrqba and `import list;` finds
  // lib/std/collections/list.nrqba, whether the program is a test fixture or a
  // project with its own copy of the library.
  for (const fs::path& root : root_paths) {
    std::error_code walk_error;
    fs::path directory = fs::absolute(root, walk_error).parent_path();
    for (int depth = 0; depth < 8 && !directory.empty(); ++depth) {
      const fs::path platform_directory = directory / "lib" / "platform";
      if (fs::is_directory(platform_directory) &&
          find(platform_overlays.begin(), platform_overlays.end(),
               platform_directory) == platform_overlays.end()) {
        platform_overlays.push_back(platform_directory);
      }
      const fs::path std_directory = directory / "lib" / "std";
      if (fs::is_directory(std_directory)) {
        search_paths.push_back(std_directory);
        search_paths.push_back(std_directory / "collections");
        // Win32 binding modules are only importable when the target is Windows.
        if (target_platform.os == TargetOs::Windows) {
          const fs::path win32_directory = directory / "lib" / "win32";
          if (fs::is_directory(win32_directory))
            search_paths.push_back(win32_directory);
        }
        const fs::path vulkan_directory = directory / "lib" / "vulkan";
        if (fs::is_directory(vulkan_directory))
          search_paths.push_back(vulkan_directory);
        const fs::path gpu_directory = directory / "lib" / "gpu";
        if (fs::is_directory(gpu_directory))
          search_paths.push_back(gpu_directory);
        const fs::path sqlite_directory = directory / "lib" / "sqlite";
        if (fs::is_directory(sqlite_directory))
          search_paths.push_back(sqlite_directory);
        const fs::path image_directory = std_directory / "image";
        if (fs::is_directory(image_directory))
          search_paths.push_back(image_directory);
        const fs::path font_directory = std_directory / "font";
        if (fs::is_directory(font_directory))
          search_paths.push_back(font_directory);
        const fs::path audio_directory = directory / "lib" / "audio";
        if (fs::is_directory(audio_directory))
          search_paths.push_back(audio_directory);
        search_paths.push_back(directory / "lib");
        break;
      }
      const fs::path parent = directory.parent_path();
      if (parent == directory) break;
      directory = parent;
    }
  }

  // Fallback to the standard library bundled beside the compiler binary
  // (e.g. `<install_root>/bin/nirqoba.exe` -> `<install_root>/lib/std`).
  {
    const fs::path exe_dir = get_executable_dir();
    const fs::path bundled_roots[] = {
        exe_dir / ".." / "lib",
        exe_dir / ".." / ".." / "lib",
    };
    for (const fs::path& lib_dir : bundled_roots) {
      std::error_code ec;
      const fs::path bundled_platform = lib_dir / "platform";
      if (fs::is_directory(bundled_platform, ec) &&
          find(platform_overlays.begin(), platform_overlays.end(),
               bundled_platform) == platform_overlays.end()) {
        platform_overlays.push_back(bundled_platform);
      }
      const fs::path std_dir = lib_dir / "std";
      if (fs::is_directory(std_dir, ec)) {
        search_paths.push_back(std_dir);
        search_paths.push_back(std_dir / "collections");
        if (target_platform.os == TargetOs::Windows) {
          const fs::path win32_dir = lib_dir / "win32";
          if (fs::is_directory(win32_dir, ec))
            search_paths.push_back(win32_dir);
        }
        const fs::path vulkan_dir = lib_dir / "vulkan";
        if (fs::is_directory(vulkan_dir, ec))
          search_paths.push_back(vulkan_dir);
        const fs::path gpu_dir = lib_dir / "gpu";
        if (fs::is_directory(gpu_dir, ec))
          search_paths.push_back(gpu_dir);
        const fs::path sqlite_dir = lib_dir / "sqlite";
        if (fs::is_directory(sqlite_dir, ec))
          search_paths.push_back(sqlite_dir);
        const fs::path image_dir = std_dir / "image";
        if (fs::is_directory(image_dir, ec))
          search_paths.push_back(image_dir);
        const fs::path font_dir = std_dir / "font";
        if (fs::is_directory(font_dir, ec))
          search_paths.push_back(font_dir);
        const fs::path audio_dir = lib_dir / "audio";
        if (fs::is_directory(audio_dir, ec))
          search_paths.push_back(audio_dir);
        search_paths.push_back(lib_dir);
        break;
      }
    }
  }

  ModuleResolver resolver(diagnostics, move(search_paths));
  resolver.set_target_platform(target_platform);
  for (const fs::path& overlay : platform_overlays)
    resolver.add_platform_overlay(overlay);
  // A project's named modules are resolved before any directory is searched,
  // so a path dependency's library is found by the name its manifest gave it.
  for (const ModuleMapping& mapping : options.module_mappings)
    resolver.add_module_mapping(mapping.name, mapping.path);
  vector<unique_ptr<ModuleUnit>> units = resolver.resolve(root_paths);

  if (options.capture != nullptr) {
    options.capture->source_files = collect_module_paths(units);
  }

  vector<const SourceFile*> sources;
  sources.reserve(units.size());
  for (const auto& unit : units) {
    if (unit && unit->source_file) sources.push_back(unit->source_file.get());
  }

  // Dependency information is written once resolution has finished, even when
  // later stages report errors, so callers learn the exact files read.
  if (!options.dep_info_path.empty() &&
      !write_dep_info(options, units, diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }

  if (units.empty() || diagnostics.has_errors()) {
    return fail_with(diagnostics, sources, options);
  }

  if (options.emit == EmitKind::Ast) {
    for (const auto& unit : units) {
      cout << "// module " << unit->name << " (" << unit->file_path.string() << ")\n";
      cout << print_program(*unit->ast);
    }
    return 0;
  }

  // Step 3: semantic analysis across every module.
  TypeChecker checker(diagnostics);
  checker.set_target_platform(target_platform);
  checker.set_nve_policy(options.nve_policy);
  checker.set_nve_trust_policy(options.nve_trust_policy);
  checker.set_capability_runtime_policy(options.capability_runtime);
  if (!checker.check_modules(units) || diagnostics.has_errors()) {
    return fail_with(diagnostics, sources, options);
  }

  // Warnings are non-fatal and are shown once, immediately after semantic
  // analysis, so every early emit/check exit below has already reported them.
  if (diagnostics.warning_count() > 0) {
    render_diagnostics(diagnostics, sources, render_options_for(options));
    diagnostics.mark_warnings_rendered();
    if (diagnostics.high_warning_count() > 0) {
      const bool should_prompt =
          options.warning_confirmation == WarningConfirmation::Always ||
          (options.warning_confirmation == WarningConfirmation::Auto &&
           stdin_is_interactive());
      const bool warnings_suppressed =
          options.ignore_warnings && !options.json_diagnostics;
      if (should_prompt && !warnings_suppressed && !confirm_high_warnings())
        return 5;
    }
  }

  const std::vector<nve::FunctionVerification> expected_nve_verifications =
      collect_nve_verifications(units);
  const std::string expected_nve_manifest =
      nve::encode_manifest(expected_nve_verifications);
  // The policy line is shown when the user asked for verbose output, selected
  // a policy explicitly, or advisory security warnings were reported. It is
  // omitted for plain JSON diagnostics so the stream stays newline-delimited
  // JSON, and for ordinary default builds so output-sensitive checks stay calm.
  const std::size_t security_warning_count = diagnostics.security_warning_count();
  const nve::VerificationSummary policy_summary =
      nve::summarize_verifications(expected_nve_verifications);
  if (!options.json_diagnostics &&
      (options.verbose ||
       options.nve_policy.source != nve::NvePolicySource::Default ||
       (security_warning_count > 0 && !options.ignore_warnings))) {
    cerr << "nve-policy: mode="
         << nve::nve_policy_mode_name(options.nve_policy.mode)
         << " source=" << nve::nve_policy_source_name(options.nve_policy.source)
         << " security_warnings=" << security_warning_count
         << " verified_functions=" << expected_nve_verifications.size()
         << " runtime_enforced=" << policy_summary.runtime_enforced << "\n";
  }
  if (options.verbose) {
    const nve::VerificationSummary& nve_summary = policy_summary;
    cerr << "nve: obligations=" << nve_summary.total
         << " proven=" << nve_summary.proven
         << " contradicted=" << nve_summary.contradicted
         << " unproven=" << nve_summary.unproven
         << " unsupported=" << nve_summary.unsupported
         << " runtime_enforced=" << nve_summary.runtime_enforced
         << " verified_functions=" << expected_nve_verifications.size()
         << "\n";
    // S11 assurance classification inventory over the same verification
    // records. Verbose reporting only; it adds no analysis pass and does not
    // change code generation or the manifest.
    const nve::AssuranceInventory assurance_inventory =
        nve::build_assurance_inventory(expected_nve_verifications);
    cerr << nve::format_assurance_inventory(assurance_inventory) << "\n";
  }

  // Step 4: lower each module into one TIR module. Non-root modules qualify
  // their symbols so two modules may define the same private helper name.
  TirBuilder tir_builder(diagnostics);
  auto tir_module = make_unique<tir::Module>();
  const ModuleUnit* entry_unit = nullptr;
  for (const auto& unit : units) {
    if (defines_main(*unit)) {
      entry_unit = unit.get();
      break;
    }
  }
  for (const auto& unit : units) {
    tir_builder.collect_destructors(
        unit.get() == entry_unit ? string() : unit->name, *unit->ast,
        *tir_module);
  }
  for (const auto& unit : units) {
    tir_builder.lower_module(unit.get() == entry_unit ? string() : unit->name,
                             *unit->ast, *tir_module);
  }
  if (!verify_tir_module(*tir_module, diagnostics) || diagnostics.has_errors()) {
    return fail_with(diagnostics, sources, options);
  }
  if (!check_nve_manifest(
          "TIR lowering", expected_nve_manifest,
          nve::encode_manifest(collect_tir_nve_verifications(*tir_module)),
          diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }

  const bool include_debug_locs =
      options.emit_debug_info || is_development(options.runtime_configuration);

  if (options.emit == EmitKind::Tir) {
    cout << print_tir(*tir_module, include_debug_locs);
    return 0;
  }

  // A silent check has still verified the typed IR; there is nothing to print
  // and no later stage to run.
  if (options.emit == EmitKind::None) return 0;

  // The layout report needs the fully typed TIR module but nothing after it.
  if (options.emit == EmitKind::Layout) {
    cout << print_data_layout(*tir_module);
    return 0;
  }

  // Step 5: MLIR translation.
  mlir::DialectRegistry registry;
  register_all_dialects(registry);
  mlir::MLIRContext mlir_context(registry);
  mlir_context.loadAllAvailableDialects();

  mlir::OwningOpRef<mlir::ModuleOp> mlir_module =
      translate_tir_to_mlir(*tir_module, mlir_context, diagnostics,
                            options.fast_math, options.runtime_configuration,
                            options.inspect_cdmm,
                            &checker.struct_field_table(),
                            options.emit_debug_info);
  if (!mlir_module || diagnostics.has_errors()) {
    return fail_with(diagnostics, sources, options);
  }
  const auto mlir_nve_manifest = [&]() -> std::string {
    if (auto attribute =
            mlir_module->getOperation()->getAttrOfType<mlir::StringAttr>(
                "nirqoba.nve_manifest"))
      return attribute.getValue().str();
    return {};
  };
  const auto check_mlir_per_function_obligations =
      [&](const char* stage) -> bool {
    std::string difference;
    if (compare_mlir_nve_obligations(*mlir_module, expected_nve_verifications,
                                     difference)) {
      return true;
    }
    diagnostics.error(
        diag::kVerifyPipelineIntegrity, SourceLocation{},
        std::string("NVE verification integrity failure at ") + stage + ": " +
            (difference.empty()
                 ? "per-function verification attributes do not match the "
                   "static engine result"
                 : difference));
    return false;
  };
  if (!check_nve_manifest("MLIR translation", expected_nve_manifest,
                          mlir_nve_manifest(), diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }
  if (!check_mlir_per_function_obligations("MLIR translation")) {
    return fail_with(diagnostics, sources, options);
  }

  if (options.verbose) {
    const GcRootAnalysisStats stats = gc_root_analysis_stats();
    cerr << "gc roots: " << stats.functions << " function(s), "
         << stats.slot_addresses << " slot address(es), "
         << stats.loads << " load(s), "
         << stats.liveness_probes << " liveness probe(s), "
         << stats.address_scans << " address scan(s)" << "\n";
  }

  if (options.emit == EmitKind::Mlir) {
    mlir::OpPrintingFlags print_flags;
    if (include_debug_locs) {
      print_flags.enableDebugInfo();
    }
    llvm::outs() << "// === Unlowered MLIR (nrq dialect) ===\n";
    mlir_module->print(llvm::outs(), print_flags);
    llvm::outs() << "\n\n";

    mlir::PassManager pm(&mlir_context);
    build_lowering_pipeline(pm, options.optimization_level != OptimizationLevel::O0,
                            options.emit_debug_info);
    if (mlir::failed(pm.run(*mlir_module))) {
      diagnostics.error(diag::kInternalError, SourceLocation{}, "MLIR pass pipeline failed");
      return fail_with(diagnostics, sources, options);
    }
    if (!check_nve_manifest("MLIR optimization pipeline",
                            expected_nve_manifest, mlir_nve_manifest(),
                            diagnostics)) {
      return fail_with(diagnostics, sources, options);
    }
    if (!check_mlir_per_function_obligations("MLIR optimization pipeline")) {
      return fail_with(diagnostics, sources, options);
    }

    llvm::outs() << "// === Lowered MLIR (LLVM dialect) ===\n";
    mlir_module->print(llvm::outs(), print_flags);
    llvm::outs() << "\n";
    return 0;
  }

  // Step 6: lower MLIR to the LLVM dialect.
  mlir::PassManager pm(&mlir_context);
  build_lowering_pipeline(pm, options.optimization_level != OptimizationLevel::O0,
                          options.emit_debug_info);
  if (mlir::failed(pm.run(*mlir_module))) {
    diagnostics.error(diag::kInternalError, SourceLocation{}, "MLIR lowering failed");
    return fail_with(diagnostics, sources, options);
  }
  if (!check_nve_manifest("MLIR lowering pipeline",
                          expected_nve_manifest, mlir_nve_manifest(),
                          diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }
  if (!check_mlir_per_function_obligations("MLIR lowering pipeline")) {
    return fail_with(diagnostics, sources, options);
  }

  // Step 7: MLIR to LLVM IR (with DIBuilder metadata only when --debug is set).
  llvm::LLVMContext llvm_context;
  LlvmEmitOptions llvm_emit_options;
  llvm_emit_options.emit_debug_info = options.emit_debug_info;
  llvm_emit_options.primary_source_file =
      entry_unit != nullptr ? entry_unit->file_path.string()
                            : options.source_paths.front();
  llvm_emit_options.is_optimized =
      options.optimization_level != OptimizationLevel::O0;
  unique_ptr<llvm::Module> llvm_module = translate_mlir_to_llvm_ir(
      *mlir_module, llvm_context, llvm_emit_options, diagnostics);
  if (!llvm_module) {
    return fail_with(diagnostics, sources, options);
  }
  const auto llvm_nve_manifest = [&]() -> std::string {
    std::string actual;
    if (const llvm::NamedMDNode* metadata =
            llvm_module->getNamedMetadata("nirqoba.nve")) {
      for (unsigned i = 0; i < metadata->getNumOperands(); ++i) {
        const llvm::MDNode* node = metadata->getOperand(i);
        if (node == nullptr) continue;
        for (unsigned j = 0; j < node->getNumOperands(); ++j) {
          if (const auto* text =
                  llvm::dyn_cast<llvm::MDString>(node->getOperand(j))) {
            actual += text->getString().str();
          }
        }
      }
    }
    return actual;
  };
  if (!check_nve_manifest("LLVM translation", expected_nve_manifest,
                          llvm_nve_manifest(), diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }

  // The target was resolved before module loading; optimize and emit for the
  // same configuration the front end was given.
  if (options.emit == EmitKind::LlvmRaw) {
    llvm_module->print(llvm::outs(), nullptr);
    return 0;
  }

  unique_ptr<llvm::TargetMachine> target_machine =
      create_target_machine(*llvm_module, backend_options, target_config,
                            diagnostics);
  if (!target_machine) return fail_with(diagnostics, sources, options);

  if (options.verbose) {
    cerr << "optimization: " << optimization_level_name(options.optimization_level)
         << "\n"
         << "ipo: " << ipo_mode_name(options.ipo_mode)
         << " (whole-program lto)\n";
    if (options.pgo_mode != PgoMode::None) {
      cerr << "pgo: " << pgo_mode_name(options.pgo_mode);
      if (!options.pgo_profile_path.empty()) {
        cerr << " (profile: " << options.pgo_profile_path << ")";
      }
      cerr << " (cold: " << pgo_cold_mode_name(options.pgo_cold_mode) << ")\n";
    }
    cerr << "target: " << describe_target_configuration(target_config) << "\n";
  }

  if (!optimize_llvm_module(*llvm_module, *target_machine, backend_options,
                            diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }
  if (!check_nve_manifest("LLVM optimization and whole-program LTO",
                          expected_nve_manifest, llvm_nve_manifest(),
                          diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }

  if (options.emit == EmitKind::Llvm) {
    llvm_module->print(llvm::outs(), nullptr);
    return 0;
  }

  // Step 8: emit the object file.
  if (options.emit == EmitKind::Obj) {
    if (!emit_object_file(*llvm_module, options.output_path, *target_machine,
                          diagnostics)) {
      return fail_with(diagnostics, sources, options);
    }
    render_diagnostics(diagnostics, sources, render_options_for(options));
    return diagnostics.has_errors() ? 1 : 0;
  }

  string obj_file = options.obj_path;
  if (obj_file.empty()) {
#ifdef _WIN32
    obj_file = options.output_path + ".obj";
#else
    obj_file = options.output_path + ".o";
#endif
  }

  if (!emit_object_file(*llvm_module, obj_file, *target_machine, diagnostics)) {
    return fail_with(diagnostics, sources, options);
  }
  if (options.capture != nullptr) options.capture->object_path = obj_file;

  // Step 9: link against the Nirqoba runtime.
  LinkerEnvironment linker_env = load_linker_environment(options.toolchain_json, diagnostics);
  if (!linker_env.is_valid) {
    render_diagnostics(diagnostics, sources, render_options_for(options));
    return 4;  // Exit code 4: environment/toolchain error
  }
  if (options.capture != nullptr) {
    options.capture->linker_path = linker_env.linker_path;
    options.capture->linker_lib_dirs = linker_env.lib_dirs;
  }

  const string runtime_lib_name =
      runtime_library_name(options.runtime_configuration);
  string runtime_lib = locate_runtime_lib(runtime_lib_name);
  if (runtime_lib.empty()) {
    diagnostics.error(
        diag::kLinkFailed, SourceLocation{},
        "cannot find " + runtime_lib_name + "; build the " +
            runtime_library_target(options.runtime_configuration) +
            " target first");
    return fail_with(diagnostics, sources, options);
  }
  if (options.capture != nullptr) {
    options.capture->runtime_library = runtime_lib;
  }

#ifdef _WIN32
  vector<string> link_args = {
    "/NOLOGO",
    "/SUBSYSTEM:CONSOLE",
    "/OUT:" + options.output_path,
    obj_file,
    runtime_lib,
    "msvcrt.lib",
    "ucrt.lib",
    // UCRT keeps the classic stdio entry points (`printf` and friends) in
    // this compatibility archive rather than in ucrt.lib, so a variadic C call
    // to one of them resolves here. clang adds it through its own runtime
    // libraries; Nirqoba invokes the linker directly.
    "legacy_stdio_definitions.lib",
    "vcruntime.lib",
    "kernel32.lib",
    "advapi32.lib",
    "bcrypt.lib",
    "dxgi.lib",
    "ws2_32.lib",
    "crypt32.lib",
    "secur32.lib",
    "user32.lib",
  };

  // Instrumented objects reference __llvm_profile_* and the profile runtime
  // owns the raw-counter buffer and its atexit writer. The compiler-rt archive
  // must be linked explicitly; unlike clang, Nirqoba invokes the linker
  // directly and has no driver to add it.
  if (options.pgo_mode == PgoMode::Generate) {
    const string profile_runtime = locate_profile_runtime_lib();
    if (profile_runtime.empty()) {
      diagnostics.error(
          diag::kToolchainUnavailable, SourceLocation{},
          "cannot find clang_rt.profile-x86_64.lib for --pgo-generate; the "
          "pinned LLVM SDK ships no compiler-rt, so use the archive built "
          "alongside the compiler (build/<config>/lib), set "
          "NIRQOBA_PROFILE_RUNTIME, or install one under toolchain/<name>/"
          "lib/clang/<version>/lib/windows/ (NRQ5003)");
      return fail_with(diagnostics, sources, options);
    }
    link_args.push_back(profile_runtime);
  }

  for (const auto& lib_dir : linker_env.lib_dirs) {
    link_args.push_back("/LIBPATH:" + lib_dir);
  }
  // Expose the runtime output directory so opt-in static libraries
  // (nirqoba_sqlite, nirqoba_image, nirqoba_audio, nirqoba_font) resolve when
  // requested via Nirqoba.toml `[build] link_libs` or `--link-lib`, without
  // linking any of them into minimal binaries by default.
  {
    std::error_code ec;
    const fs::path runtime_dir = fs::path(runtime_lib).parent_path();
    if (!runtime_dir.empty() && fs::is_directory(runtime_dir, ec)) {
      link_args.push_back(
          "/LIBPATH:" + fs::weakly_canonical(runtime_dir, ec).string());
    }
  }
  if (const char* vulkan_sdk = std::getenv("VULKAN_SDK");
      vulkan_sdk != nullptr && vulkan_sdk[0] != '\0') {
    std::error_code ec;
    const fs::path sdk_lib = fs::path(vulkan_sdk) / "Lib";
    if (fs::is_directory(sdk_lib, ec)) {
      link_args.push_back("/LIBPATH:" + sdk_lib.string());
    }
  }
  {
    const fs::path exe_dir = get_executable_dir();
    const fs::path vk_candidates[] = {
        exe_dir / ".." / "lib" / "vulkan",
        exe_dir / ".." / ".." / "lib" / "vulkan",
        exe_dir / ".." / ".." / ".." / "lib" / "vulkan",
    };
    for (const fs::path& vk_lib_dir : vk_candidates) {
      std::error_code ec;
      if (fs::is_directory(vk_lib_dir, ec)) {
        link_args.push_back("/LIBPATH:" + fs::weakly_canonical(vk_lib_dir, ec).string());
        break;
      }
    }
  }

  for (const auto& lib_dir : options.link_search_paths) {
    if (!lib_dir.empty()) link_args.push_back("/LIBPATH:" + lib_dir);
  }
  for (const auto& lib : options.link_libs) {
    if (fs::path(lib).has_extension()) {
      link_args.push_back(lib);
    } else {
      link_args.push_back(lib + ".lib");
    }
  }
#else
  vector<string> link_args = {
    "-o",
    options.output_path,
    obj_file,
    runtime_lib,
  };

  // Instrumented objects reference __llvm_profile_* and the profile runtime
  // owns the raw-counter buffer and its atexit writer; the C++ driver does not
  // add compiler-rt's profile archive automatically.
  if (options.pgo_mode == PgoMode::Generate) {
    const string profile_runtime = locate_profile_runtime_lib();
    if (profile_runtime.empty()) {
      diagnostics.error(
          diag::kToolchainUnavailable, SourceLocation{},
          "cannot find libclang_rt.profile archive for --pgo-generate; install "
          "clang's compiler-rt or set NIRQOBA_PROFILE_RUNTIME to the archive "
          "path (NRQ5003)");
      return fail_with(diagnostics, sources, options);
    }
    // On Linux the object files reference the profile counters but not the
    // runtime registration symbol, so the archive member that owns the
    // constructor would not be pulled in from the profile archive. Force the
    // reference the way clang's Linux driver does for -fprofile-instr-generate.
    link_args.push_back("-Wl,-u,__llvm_profile_runtime");
    link_args.push_back(profile_runtime);
  }

  for (const auto& lib_dir : linker_env.lib_dirs) {
    link_args.push_back("-L" + lib_dir);
  }
  // Expose the runtime output directory so opt-in static libraries
  // (nirqoba_sqlite, nirqoba_image, nirqoba_audio, nirqoba_font) resolve when
  // requested via Nirqoba.toml `[build] link_libs` or `--link-lib`, without
  // linking any of them into minimal binaries by default.
  {
    std::error_code ec;
    const fs::path runtime_dir = fs::path(runtime_lib).parent_path();
    if (!runtime_dir.empty() && fs::is_directory(runtime_dir, ec)) {
      link_args.push_back(
          "-L" + fs::weakly_canonical(runtime_dir, ec).string());
    }
  }
  if (const char* vulkan_sdk = std::getenv("VULKAN_SDK");
      vulkan_sdk != nullptr && vulkan_sdk[0] != '\0') {
    std::error_code ec;
    const fs::path sdk_root(vulkan_sdk);
    for (const fs::path& sdk_lib :
         {sdk_root / "lib", sdk_root / "lib64"}) {
      if (fs::is_directory(sdk_lib, ec)) {
        link_args.push_back("-L" + sdk_lib.string());
      }
    }
  }
  {
    const fs::path exe_dir = get_executable_dir();
    const fs::path vk_candidates[] = {
        exe_dir / ".." / "lib" / "vulkan",
        exe_dir / ".." / ".." / "lib" / "vulkan",
        exe_dir / ".." / ".." / ".." / "lib" / "vulkan",
    };
    for (const fs::path& vk_lib_dir : vk_candidates) {
      std::error_code ec;
      if (fs::is_directory(vk_lib_dir, ec)) {
        link_args.push_back("-L" +
                            fs::weakly_canonical(vk_lib_dir, ec).string());
        break;
      }
    }
  }

  for (const auto& lib_dir : options.link_search_paths) {
    if (!lib_dir.empty()) link_args.push_back("-L" + lib_dir);
  }
  for (const auto& lib : options.link_libs) {
    if (lib.empty()) continue;
    if (is_windows_only_link_library(lib)) continue;
    string lowered;
    for (const char ch : lib) {
      lowered.push_back(static_cast<char>(
          std::tolower(static_cast<unsigned char>(ch))));
    }
    if (lowered == "vulkan-1" || lowered == "vulkan-1.lib") {
      // The Windows loader import library's POSIX equivalent is the versioned
      // loader shared object, which ships without a development symlink.
      link_args.push_back("-l:libvulkan.so.1");
      continue;
    }
    if (lib[0] == '-' || lib.find('/') != string::npos ||
        fs::path(lib).has_extension()) {
      // `--link-lib=-lfoo`, `--link-lib foo.a`, or a path to an archive.
      link_args.push_back(lib);
    } else {
      link_args.push_back("-l" + lib);
    }
  }
#endif
  for (const auto& extra_arg : options.link_args) {
    link_args.push_back(extra_arg);
  }

#if !defined(_WIN32)
  // Keep system libraries after the runtime and user-supplied archives so
  // GNU ld with --as-needed resolves references introduced by those inputs.
  link_args.insert(link_args.end(), {"-pthread", "-ldl", "-lm"});
  for (const auto& ssl_arg : openssl_link_args(linker_env, runtime_lib)) {
    link_args.push_back(ssl_arg);
  }
#endif

  ProcessResult link_res = run_process(linker_env.linker_path, link_args);
  if (!link_res.launched || link_res.exit_code != 0) {
    diagnostics.error(diag::kLinkFailed, SourceLocation{},
                      "linking failed with exit code " +
                          to_string(link_res.exit_code) + ":\n" + link_res.output +
                          link_res.error_output);
    return fail_with(diagnostics, sources, options);
  }

  render_diagnostics(diagnostics, sources, render_options_for(options));
  return diagnostics.has_errors() ? 1 : 0;
}

}  // namespace nirq
