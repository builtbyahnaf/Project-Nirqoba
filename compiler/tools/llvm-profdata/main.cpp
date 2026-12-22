// compiler/tools/llvm-profdata/main.cpp
// Minimal llvm-profdata-compatible profile merger shipped with the compiler.
//
// The pinned LLVM SDK provides llvm-profdata's libraries but not its binaries,
// and a distribution llvm-profdata may not understand raw profiles emitted by
// the bundled compiler-rt revision. This tool uses the SDK's ProfileData
// reader/writer so raw counters merge in the exact format the optimizer reads.
//
// Supported command line:
//   llvm-profdata merge -o OUT IN [IN...]

#include "llvm/ProfileData/InstrProfReader.h"
#include "llvm/ProfileData/InstrProfWriter.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "llvm/Support/raw_ostream.h"

#include <memory>
#include <string>
#include <vector>

using namespace llvm;

int main(int argc, char** argv) {
  std::string output;
  std::vector<std::string> inputs;
  bool merge = false;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "merge") {
      merge = true;
    } else if (arg == "-o" && i + 1 < argc) {
      output = argv[++i];
    } else if (arg.rfind("-o=", 0) == 0) {
      output = arg.substr(3);
    } else if (arg.rfind("--output=", 0) == 0) {
      output = arg.substr(9);
    } else if (!arg.empty() && arg[0] != '-') {
      inputs.push_back(arg);
    }
  }

  if (!merge || output.empty() || inputs.empty()) {
    errs() << "usage: llvm-profdata merge -o OUT IN [IN...]\n";
    return 2;
  }

  auto FS = vfs::getRealFileSystem();
  InstrProfWriter writer;
  bool wrote_kind = false;

  for (const std::string& input : inputs) {
    auto maybe_reader = InstrProfReader::create(input, *FS);
    if (!maybe_reader) {
      errs() << "llvm-profdata: " << input << ": "
             << toString(maybe_reader.takeError()) << "\n";
      return 1;
    }
    std::unique_ptr<InstrProfReader> reader = std::move(*maybe_reader);
    if (Error error = reader->readHeader()) {
      errs() << "llvm-profdata: " << input << ": "
             << toString(std::move(error)) << "\n";
      return 1;
    }
    if (!wrote_kind) {
      if (Error error = writer.mergeProfileKind(reader->getProfileKind())) {
        errs() << "llvm-profdata: " << toString(std::move(error)) << "\n";
        return 1;
      }
      wrote_kind = true;
    }
    bool failed = false;
    for (auto& record : *reader) {
      writer.addRecord(std::move(record), [&](Error error) {
        errs() << "llvm-profdata: " << toString(std::move(error)) << "\n";
        failed = true;
      });
      if (failed) return 1;
    }
    if (Error error = reader->getError()) {
      errs() << "llvm-profdata: " << input << ": "
             << toString(std::move(error)) << "\n";
      return 1;
    }
  }

  std::error_code ec;
  raw_fd_ostream os(output, ec, sys::fs::OF_None);
  if (ec) {
    errs() << "llvm-profdata: " << output << ": " << ec.message() << "\n";
    return 1;
  }
  if (Error error = writer.write(os)) {
    errs() << "llvm-profdata: " << toString(std::move(error)) << "\n";
    return 1;
  }
  return 0;
}
