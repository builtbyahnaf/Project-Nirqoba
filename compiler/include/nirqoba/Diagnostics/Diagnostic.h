// Diagnostic value type shared by every compiler stage.
#pragma once

#include <string>
#include <string_view>

#include "nirqoba/Diagnostics/SourceLocation.h"

namespace nirq {

enum class Severity { Note, Warning, Error, Fatal };

std::string_view severity_name(Severity severity);

namespace diag {
inline constexpr const char* kUnexpectedCharacter = "NRQ1008";
inline constexpr const char* kUnterminatedString = "NRQ1007";
inline constexpr const char* kUnknownEscape = "NRQ1006";
inline constexpr const char* kEmptySource = "NRQ1005";
inline constexpr const char* kInvalidFloatLiteral = "NRQ1010";
inline constexpr const char* kUnterminatedChar = "NRQ1011";
inline constexpr const char* kUnterminatedComment = "NRQ1012";
inline constexpr const char* kNotImplementedInPhase1 = "NRQ2100";
inline constexpr const char* kUnexpectedToken = "NRQ2001";
inline constexpr const char* kExpectedToken = "NRQ2002";
// The source nests expressions, statements or types past the parser's recursion
// bound. Reported instead of letting recursive descent exhaust the stack.
inline constexpr const char* kParseNestingLimit = "NRQ2004";
inline constexpr const char* kMissingMain = "NRQ3001";
inline constexpr const char* kDuplicateMain = "NRQ3002";
inline constexpr const char* kInvalidMainReturn = "NRQ3003";
inline constexpr const char* kMainParameters = "NRQ3004";
inline constexpr const char* kVoidReturnsValue = "NRQ3005";
inline constexpr const char* kMissingReturn = "NRQ3006";
inline constexpr const char* kPrintRequiresString = "NRQ3010";
inline constexpr const char* kUndefinedName = "NRQ3011";
inline constexpr const char* kDuplicateName = "NRQ3012";
inline constexpr const char* kNotCallable = "NRQ3013";
inline constexpr const char* kImmutableAssignment = "NRQ3014";
inline constexpr const char* kTypeMismatch = "NRQ3015";
inline constexpr const char* kDuplicateFunction = "NRQ3016";
inline constexpr const char* kReturnValueRequired = "NRQ3017";
inline constexpr const char* kPrintArity = "NRQ3018";
inline constexpr const char* kConstantInitializer = "NRQ3019";
inline constexpr const char* kUseBeforeInit = "NRQ3020";
inline constexpr const char* kConstDivisionByZero = "NRQ3021";
inline constexpr const char* kBreakOutsideLoop = "NRQ3022";
inline constexpr const char* kContinueOutsideLoop = "NRQ3023";
  inline constexpr const char* kUnknownField = "NRQ3025";
  inline constexpr const char* kIndexOutOfBounds = "NRQ3026";
  inline constexpr const char* kDestructuringMismatch = "NRQ3027";
inline constexpr const char* kModuleNotFound = "NRQ3028";
inline constexpr const char* kCyclicDependency = "NRQ3029";
inline constexpr const char* kPrivateAccessViolation = "NRQ3030";
inline constexpr const char* kDuplicateModule = "NRQ3031";
inline constexpr const char* kImportConflict = "NRQ3032";
inline constexpr const char* kUseAfterFree = "NRQ3033";
// A construct the parser accepts but Sema and lowering do not implement yet. It
// is a gap with a phase attached, not a syntax error: the source is well formed.
inline constexpr const char* kNotImplementedYet = "NRQ3034";
// A `goto` whose target is not a label of the same function, or that would reach
// a label without initializing what the label's code requires.
inline constexpr const char* kInvalidGoto = "NRQ3035";
// A trait or an interface: accepted by the grammar and reserved for the release
// after 1.0, so the source is well formed and the feature is simply not here yet.
inline constexpr const char* kReservedAfterMvp = "NRQ3036";
// A `switch` over a closed value set - a `bool` or an enum - that leaves part of
// that set unhandled and has no `default` arm.
inline constexpr const char* kNonExhaustiveSwitch = "NRQ3037";
// An `await` the coroutine transform could not turn into a suspension point: it is
// outside an `async` function, or nested where the state machine cannot resume.
inline constexpr const char* kInvalidAwait = "NRQ3038";
// An `async` body the MVP lowering does not support: a binding whose lifetime has
// to cross a suspension point but whose type cannot be stored in the machine, or
// an `async` declaration on a shape the transform does not cover.
inline constexpr const char* kAsyncUnsupported = "NRQ3039";
// A closure expression, which the frontend parses and types but the lowering does
// not implement yet: the environment struct and the fat pointer it becomes are the
// next phase's work, so using one is an error rather than a miscompile.
inline constexpr const char* kClosureNotLowered = "NRQ3040";
// A generic template asked for more specialization work than the checker's
// bounded fixpoint allows: the program's instantiations never reach a fixed
// point, as with polymorphic recursion that grows its own type argument forever.
inline constexpr const char* kGenericInstantiationUnbounded = "NRQ3041";
// An unqualified name resolves to public exports in two or more imported
// modules. The programmer must write a qualified reference to choose one.
inline constexpr const char* kAmbiguousImport = "NRQ3042";
// A closure capture that cannot be captured by any closure: a `register`
// binding, a tracked working value, or another non-capturable binding.
inline constexpr const char* kClosureCaptureMode = "NRQ3043";
// A closure whose capture depends on storage that dies with the defining
// scope cannot be returned, stored in an aggregate, or passed across a call.
inline constexpr const char* kClosureCaptureEscape = "NRQ3044";
inline constexpr const char* kMissingSourceFile = "NRQ5001";
inline constexpr const char* kInvalidCommandLine = "NRQ5002";
inline constexpr const char* kToolchainUnavailable = "NRQ5003";
inline constexpr const char* kInternalError = "NRQ5004";
inline constexpr const char* kLinkFailed = "NRQ5005";
inline constexpr const char* kProgramFailedToStart = "NRQ5006";
inline constexpr const char* kInvalidSourceExtension = "NRQ5007";
inline constexpr const char* kProjectScaffoldFailed = "NRQ5008";
inline constexpr const char* kPgoProfileMissing = "NRQ5009";
inline constexpr const char* kArtifactPublishFailed = "NRQ5010";
// A `Nirqoba.toml` that cannot be read, is malformed, or names a dependency
// that is not a project directory.
inline constexpr const char* kInvalidManifest = "NRQ5011";
// A project whose `[bin]` / `[lib]` entry point does not exist, or that has no
// `src` tree to build.
inline constexpr const char* kMissingEntryPoint = "NRQ5012";
// A path dependency that reaches a project already being loaded.
inline constexpr const char* kDependencyCycle = "NRQ5013";
// A project test program that exited non-zero.
inline constexpr const char* kTestFailed = "NRQ5014";
}  // namespace diag

struct Diagnostic {
  Severity severity = Severity::Error;
  std::string code;
  SourceLocation location;
  std::string message;
  // Optional debug-mode fix guidance rendered only on the development path.
  std::string help;
  std::string suggestion;

  bool is_error() const {
    return severity == Severity::Error || severity == Severity::Fatal;
  }
};

}  // namespace nirq

