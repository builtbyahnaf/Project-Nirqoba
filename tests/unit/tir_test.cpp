#include "test_harness.h"

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/Printing.h"
#include "nirqoba/TIR/Verifier.h"

using namespace nirq;
using namespace std;

TEST(TirTest, BuildAndVerifySimpleProgram) {
  DiagnosticEngine diag;
  SourceFile src("tir_simple.nrqba",
                 "int function main() {\n"
                 "  print(\"Hello\");\n"
                 "  return 42;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());

  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));

  TirBuilder builder(diag);
  auto tir_mod = builder.lower(*prog);
  ASSERT_TRUE(tir_mod != nullptr);

  bool ok = verify_tir_module(*tir_mod, diag);
  ASSERT_TRUE(ok);
  ASSERT_FALSE(diag.has_errors());

  std::string printed = print_tir(*tir_mod);
  ASSERT_TRUE(printed.find("func @main() -> i64") != std::string::npos);
  ASSERT_TRUE(printed.find("tir.print_string \"Hello\"") != std::string::npos);
  ASSERT_TRUE(printed.find("tir.return") != std::string::npos);
}

// Counts destructions, not textual calls: automatic cleanup is a Drop whose
// release is expanded during lowering, while a user-written release stays a
// Call in TIR.
static std::size_t count_calls(const tir::Function& function,
                               const std::string& callee) {
  std::size_t count = 0;
  for (const tir::Op& op : function.operations()) {
    if (op.kind == tir::OpKind::Call && op.callee == callee) ++count;
    if (op.kind == tir::OpKind::Drop && op.string_value == callee) ++count;
  }
  return count;
}

static const tir::Function* find_function(const tir::Module& module,
                                          const std::string& name) {
  for (const auto& function : module.functions())
    if (function->name() == name) return function.get();
  return nullptr;
}

TEST(TirTest, ForInitializerCleanupRunsAtLoopExit) {
  DiagnosticEngine diag;
  SourceFile src("tir_for_cleanup.nrqba",
                 "int function main() {\n"
                 "  var i = 0;\n"
                 "  for (var buffer = memory.shared_allocate<byte>(8); i < 0; i += 1) {}\n"
                 "  print(i);\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);

  int release_index = -1;
  int print_index = -1;
  for (std::size_t index = 0; index < main_fn->operations().size(); ++index) {
    const tir::Op& op = main_fn->operations()[index];
    if ((op.kind == tir::OpKind::Call && op.callee == "memory.shared_release") ||
        (op.kind == tir::OpKind::Drop && op.string_value == "memory.shared_release"))
      release_index = static_cast<int>(index);
    if (op.kind == tir::OpKind::Print && print_index < 0)
      print_index = static_cast<int>(index);
  }
  ASSERT_TRUE(release_index >= 0);
  ASSERT_TRUE(print_index >= 0);
  ASSERT_TRUE(release_index < print_index);
}

TEST(TirTest, TransferredLocalEmitsNoAutomaticCleanup) {
  DiagnosticEngine diag;
  SourceFile src("tir_return_cleanup.nrqba",
                 "byte* function make() {\n"
                 "  let buffer = memory.allocate<byte>(8);\n"
                 "  return buffer;\n"
                 "}\n"
                 "int function main() {\n"
                 "  let result = make();\n"
                 "  memory.deallocate(result);\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  const tir::Function* make_fn = find_function(*module, "make");
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(make_fn != nullptr);
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_EQ(count_calls(*make_fn, "memory.deallocate"), 0u);
  ASSERT_EQ(count_calls(*main_fn, "memory.deallocate"), 1u);
}

TEST(TirTest, UnconditionalDeferSupersedesAutomaticCleanup) {
  DiagnosticEngine diag;
  SourceFile src("tir_defer_cleanup.nrqba",
                 "int function main() {\n"
                 "  let buffer = memory.shared_allocate<byte>(8);\n"
                 "  defer memory.shared_release(buffer);\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_EQ(count_calls(*main_fn, "memory.shared_release"), 1u);
}

TEST(TirTest, ConditionalDeferKeepsAutomaticFallback) {
  DiagnosticEngine diag;
  SourceFile src("tir_conditional_defer.nrqba",
                 "int function main() {\n"
                 "  let buffer = memory.shared_allocate<byte>(8);\n"
                 "  if (false) { defer memory.shared_release(buffer); }\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_EQ(count_calls(*main_fn, "memory.shared_release"), 2u);
}

TEST(TirTest, ConditionalMoveKeepsAutomaticFallback) {
  DiagnosticEngine diag;
  SourceFile src("tir_conditional_move.nrqba",
                 "int function main() {\n"
                 "  let buffer = memory.shared_allocate<byte>(8);\n"
                 "  if (false) { let owner = buffer; }\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_EQ(count_calls(*main_fn, "memory.shared_release"), 2u);
}

TEST(TirTest, ParameterDeferSupersedesAutomaticCleanup) {
  DiagnosticEngine diag;
  SourceFile src("tir_parameter_defer.nrqba",
                 "void function release(byte* buffer) {\n"
                 "  defer memory.deallocate(buffer);\n"
                 "}\n"
                 "int function main() { return 0; }\n");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  const tir::Function* release_fn = find_function(*module, "release");
  ASSERT_TRUE(release_fn != nullptr);
  ASSERT_EQ(count_calls(*release_fn, "memory.deallocate"), 1u);
}

TEST(TirTest, VerifierRejectsMissingReturn) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("broken", Type::int_type());
  // Empty operations
  mod.add_function(std::move(fn));

  bool ok = verify_tir_module(mod, diag);
  ASSERT_FALSE(ok);
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsBorrowedScalarParameter) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("bad_borrow", Type::void_type());
  tir::Value parameter =
      fn->allocate_value(Type::int_type(), ValueOwnership::Borrowed);
  fn->add_parameter("value", parameter.type, parameter, ValueOwnership::Borrowed);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsReleasingBorrowedValue) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("release_borrow", Type::void_type());
  const Type pointer = Type::pointer_type(Type::int_type());
  tir::Value parameter = fn->allocate_value(pointer, ValueOwnership::Borrowed);
  fn->add_parameter("value", pointer, parameter, ValueOwnership::Borrowed);
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.callee = "memory.deallocate";
  release.arguments.push_back(parameter);
  fn->add_operation(release);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsReleaseAfterConsumption) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("double_release", Type::void_type());
  const Type pointer = Type::pointer_type(Type::int_type());
  tir::Value parameter = fn->allocate_value(pointer, ValueOwnership::Owned);
  fn->add_parameter("value", pointer, parameter, ValueOwnership::Owned);
  for (int i = 0; i < 2; ++i) {
    tir::Op release;
    release.kind = tir::OpKind::Call;
    release.callee = "memory.deallocate";
    release.arguments.push_back(parameter);
    fn->add_operation(release);
  }
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsWrongReleaseKind) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("wrong_release", Type::void_type());
  const Type shared = Type::shared_pointer_type(Type::int_type());
  tir::Value parameter = fn->allocate_value(shared, ValueOwnership::Shared);
  fn->add_parameter("value", shared, parameter, ValueOwnership::Shared);
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.callee = "array.owned_release";
  release.arguments.push_back(parameter);
  fn->add_operation(release);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsBorrowedReturnWithoutSource) {
  DiagnosticEngine diag;
  tir::Module mod;
  const Type pointer = Type::pointer_type(Type::int_type());
  auto fn = std::make_unique<tir::Function>("borrow_return", pointer);
  fn->set_return_ownership(ValueOwnership::Borrowed);
  tir::Value value = fn->allocate_value(pointer, ValueOwnership::Borrowed);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  ret.operand = value;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierAcceptsBorrowedReturnWithSource) {
  DiagnosticEngine diag;
  tir::Module mod;
  const Type pointer = Type::pointer_type(Type::int_type());
  auto fn = std::make_unique<tir::Function>("borrow_return", pointer);
  fn->set_return_ownership(ValueOwnership::Borrowed);
  fn->set_return_borrow_parameter("source");
  tir::Value parameter = fn->allocate_value(pointer, ValueOwnership::Borrowed);
  fn->add_parameter("source", pointer, parameter, ValueOwnership::Borrowed);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  ret.operand = parameter;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_TRUE(verify_tir_module(mod, diag));
  ASSERT_FALSE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsReturnOwnershipMismatch) {
  DiagnosticEngine diag;
  tir::Module mod;
  const Type shared = Type::shared_pointer_type(Type::int_type());
  auto fn = std::make_unique<tir::Function>("bad_return", shared);
  fn->set_return_ownership(ValueOwnership::Shared);
  tir::Value value = fn->allocate_value(shared, ValueOwnership::Owned);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  ret.operand = value;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsBorrowedArgumentToOwnedParameter) {
  DiagnosticEngine diag;
  tir::Module mod;
  const Type pointer = Type::pointer_type(Type::int_type());

  auto callee = std::make_unique<tir::Function>("take_owned", Type::void_type());
  tir::Value owned = callee->allocate_value(pointer, ValueOwnership::Owned);
  callee->add_parameter("value", pointer, owned, ValueOwnership::Owned);
  tir::Op callee_return;
  callee_return.kind = tir::OpKind::Return;
  callee->add_operation(callee_return);
  mod.add_function(std::move(callee));

  auto caller = std::make_unique<tir::Function>("caller", Type::void_type());
  tir::Value borrowed = caller->allocate_value(pointer, ValueOwnership::Borrowed);
  caller->add_parameter("value", pointer, borrowed, ValueOwnership::Borrowed);
  tir::Op call;
  call.kind = tir::OpKind::Call;
  call.callee = "take_owned";
  call.arguments.push_back(borrowed);
  caller->add_operation(call);
  tir::Op caller_return;
  caller_return.kind = tir::OpKind::Return;
  caller->add_operation(caller_return);
  mod.add_function(std::move(caller));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierAcceptsOwnedArgumentToBorrowedParameter) {
  DiagnosticEngine diag;
  tir::Module mod;
  const Type pointer = Type::pointer_type(Type::int_type());

  auto callee = std::make_unique<tir::Function>("read", Type::void_type());
  tir::Value borrowed = callee->allocate_value(pointer, ValueOwnership::Borrowed);
  callee->add_parameter("value", pointer, borrowed, ValueOwnership::Borrowed);
  tir::Op callee_return;
  callee_return.kind = tir::OpKind::Return;
  callee->add_operation(callee_return);
  mod.add_function(std::move(callee));

  auto caller = std::make_unique<tir::Function>("caller", Type::void_type());
  tir::Value owned = caller->allocate_value(pointer, ValueOwnership::Owned);
  caller->add_parameter("value", pointer, owned, ValueOwnership::Owned);
  tir::Op call;
  call.kind = tir::OpKind::Call;
  call.callee = "read";
  call.arguments.push_back(owned);
  caller->add_operation(call);
  tir::Op caller_return;
  caller_return.kind = tir::OpKind::Return;
  caller->add_operation(caller_return);
  mod.add_function(std::move(caller));

  ASSERT_TRUE(verify_tir_module(mod, diag));
}

TEST(TirTest, VerifierRejectsImmutableBorrowToMutableParameter) {
  DiagnosticEngine diag;
  tir::Module mod;
  const Type pointer = Type::pointer_type(Type::int_type());

  auto callee = std::make_unique<tir::Function>("take_mutable", Type::void_type());
  tir::Value mutable_parameter =
      callee->allocate_value(pointer, ValueOwnership::MutableBorrowed);
  callee->add_parameter("value", pointer, mutable_parameter,
                        ValueOwnership::MutableBorrowed);
  tir::Op callee_return;
  callee_return.kind = tir::OpKind::Return;
  callee->add_operation(callee_return);
  mod.add_function(std::move(callee));

  auto caller = std::make_unique<tir::Function>("caller", Type::void_type());
  tir::Value borrowed = caller->allocate_value(pointer, ValueOwnership::Borrowed);
  caller->add_parameter("value", pointer, borrowed, ValueOwnership::Borrowed);
  tir::Op call;
  call.kind = tir::OpKind::Call;
  call.callee = "take_mutable";
  call.arguments.push_back(borrowed);
  caller->add_operation(call);
  tir::Op caller_return;
  caller_return.kind = tir::OpKind::Return;
  caller->add_operation(caller_return);
  mod.add_function(std::move(caller));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsForgedResultOwnership) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("forged", Type::void_type());
  const Type pointer = Type::pointer_type(Type::int_type());
  tir::Value value = fn->allocate_value(pointer, ValueOwnership::Owned);
  value.ownership = ValueOwnership::Shared;
  tir::Op constant;
  constant.kind = tir::OpKind::ConstantInt;
  constant.result = value;
  fn->add_operation(constant);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, ArenaAllocationCarriesIdentityAndHasNoIndividualDrop) {
  DiagnosticEngine diag;
  SourceFile src("tir_arena.nrqba",
                 "int function main() {\n"
                 "  let arena = memory.arena(256);\n"
                 "  { let value = memory.allocate<int>(4, arena); *value = 7; }\n"
                 "  memory.arena_reset(arena);\n"
                 "  memory.arena_destroy(arena);\n"
                 "  return 42;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const std::string printed = print_tir(*module);
  ASSERT_TRUE(printed.find("tir.call @memory.arena") != std::string::npos);
  ASSERT_TRUE(printed.find("arena=1") != std::string::npos);
  ASSERT_TRUE(printed.find("own=arena_bound") != std::string::npos);
  ASSERT_TRUE(printed.find("release=memory.deallocate") == std::string::npos);
}

TEST(TirTest, VerifierRejectsArenaBoundValueWithoutIdentity) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("forged_arena", Type::void_type());
  const Type pointer = Type::pointer_type(Type::int_type());
  tir::Value value = fn->allocate_value(pointer, ValueOwnership::ArenaBound, 0);
  tir::Op op;
  op.kind = tir::OpKind::ConstantNull;
  op.result = value;
  fn->add_operation(op);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_FALSE(verify_tir_module(mod, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierAcceptsOwnedRelease) {
  DiagnosticEngine diag;
  tir::Module mod;
  auto fn = std::make_unique<tir::Function>("release_owned", Type::void_type());
  const Type pointer = Type::pointer_type(Type::int_type());
  tir::Value parameter = fn->allocate_value(pointer, ValueOwnership::Owned);
  fn->add_parameter("value", pointer, parameter, ValueOwnership::Owned);
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.callee = "memory.deallocate";
  release.arguments.push_back(parameter);
  fn->add_operation(release);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  fn->add_operation(ret);
  mod.add_function(std::move(fn));

  ASSERT_TRUE(verify_tir_module(mod, diag));
  ASSERT_FALSE(diag.has_errors());
}

TEST(TirTest, LowersAdtConstructTagAndProjectOps) {
  DiagnosticEngine diag;
  SourceFile src("tir_adt.nrqba",
                 "enum Option<T> { Some(T), None }\n"
                 "int function main() {\n"
                 "  let Option<int> a = Option.Some(21);\n"
                 "  let Option<int> b = Option.None;\n"
                 "  let bool has = a.is_some();\n"
                 "  if (!has || b.is_some()) { return 1; }\n"
                 "  switch (a) {\n"
                 "    case Option.Some(v): { return v; }\n"
                 "    case Option.None: { return 0; }\n"
                 "  }\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const std::string printed = print_tir(*module);
  ASSERT_TRUE(printed.find("tir.adt_construct") != std::string::npos);
  ASSERT_TRUE(printed.find("tir.adt_tag") != std::string::npos);
  ASSERT_TRUE(printed.find("tir.adt_project") != std::string::npos);
}

TEST(TirTest, ModuleRecordsDestructorSymbols) {
  tir::Module mod;
  mod.register_destructor("List<int>", "List_Drop_drop__int");
  mod.register_destructor("", "ignored_empty_type");
  mod.register_destructor("IgnoredEmptySymbol", "");
  ASSERT_EQ(mod.destructor_for("List<int>"), "List_Drop_drop__int");
  ASSERT_EQ(mod.destructor_for("Unknown"), "");
  ASSERT_EQ(mod.destructors().size(), 1u);
}

TEST(TirTest, LowersDropInPlaceForOwnedStringAndGenericDrop) {
  DiagnosticEngine diag;
  SourceFile src("tir_drop_in_place.nrqba",
                 "struct Box<T> {\n"
                 "  owned ptr T items;\n"
                 "  int len;\n"
                 "}\n"
                 "impl<T> Drop for Box<T> {\n"
                 "  void function drop() {\n"
                 "    var int i = 0;\n"
                 "    while (i < self.len) {\n"
                 "      drop.in_place<T>(&self.items[i]);\n"
                 "      i = i + 1;\n"
                 "    }\n"
                 "  }\n"
                 "}\n"
                 "int function main() {\n"
                 "  var Box<string_owned> b = Box<string_owned> {\n"
                 "    items: memory.allocate<string_owned>(sizeof(string_owned) * 2),\n"
                 "    len: 0\n"
                 "  };\n"
                 "  var int n = 42;\n"
                 "  drop.in_place<int>(&n);\n"
                 "  return 0;\n"
                 "}\n");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  ASSERT_FALSE(module->destructor_for("Box<string_owned>").empty());
  const std::string printed = print_tir(*module);
  ASSERT_TRUE(printed.find("file.free_text") != std::string::npos);
}

TEST(TirTest, AcceptsOwnedArrayOfOwningElements) {
  DiagnosticEngine diag;
  SourceFile src("tir_owned_array_owning.nrqba",
                 "struct Bundle {\n"
                 "  owned_array<int> inner;\n"
                 "}\n"
                 "int function main() {\n"
                 "  var texts = memory.owned_array<string_owned>(2);\n"
                 "  texts[0] = \"hello\" + \"-world\";\n"
                 "  drop.in_place<string_owned>(&texts[0]);\n"
                 "  var bundles = memory.owned_array<Bundle>(1);\n"
                 "  return 0;\n"
                 "}\n");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
}

TEST(TirTest, PropagatesAstSourceLocationsAndMarksGeneratedOps) {
  DiagnosticEngine diag;
  SourceFile src("src/loc_sample.nrqba",
                 "int function main() {\n"
                 "  var int total = 0;\n"
                 "  var int i = 0;\n"
                 "  while (i < 3) {\n"
                 "    total = total + i;\n"
                 "    i = i + 1;\n"
                 "  }\n"
                 "  return total;\n"
                 "}\n");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));

  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(main_fn->location().is_valid());
  ASSERT_EQ(main_fn->location().line, std::size_t{1});

  bool saw_ast_op = false;
  bool saw_generated_op = false;
  for (const tir::Op& op : main_fn->operations()) {
    ASSERT_TRUE(op.location.is_valid());
    ASSERT_EQ(op.location.file, std::string("src/loc_sample.nrqba"));
    ASSERT_TRUE(op.location.line >= std::size_t{1});
    if (op.compiler_generated) {
      saw_generated_op = true;
    } else {
      saw_ast_op = true;
    }
  }
  ASSERT_TRUE(saw_ast_op);
  ASSERT_TRUE(saw_generated_op);

  const std::string release_tir = print_tir(*module, false);
  const std::string debug_tir = print_tir(*module, true);
  ASSERT_TRUE(release_tir.find("loc(\"") == std::string::npos);
  ASSERT_TRUE(debug_tir.find("loc(\"src/loc_sample.nrqba\":") != std::string::npos);
  ASSERT_TRUE(debug_tir.find("@generated") != std::string::npos);
}

TEST(TirTest, InnerEarlyReturnPreservesOuterFallthroughEndBorrow) {
  DiagnosticEngine diag;
  SourceFile src("src/early_return_borrow.nrqba",
                 "int function check_flag(bool flag) {\n"
                 "  var int x = 10;\n"
                 "  let p = &x;\n"
                 "  if (flag) {\n"
                 "    return *p;\n"
                 "  }\n"
                 "  return *p + 1;\n"
                 "}\n"
                 "int function main() {\n"
                 "  return check_flag(false);\n"
                 "}\n");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));

  const tir::Function* fn = find_function(*module, "check_flag");
  ASSERT_TRUE(fn != nullptr);

  int borrow_id = -1;
  int end_borrow_count = 0;
  for (const tir::Op& op : fn->operations()) {
    if (op.kind == tir::OpKind::Borrow && borrow_id < 0)
      borrow_id = op.operand.id;
    if (op.kind == tir::OpKind::EndBorrow && borrow_id >= 0 &&
        op.operand.id == borrow_id) {
      ++end_borrow_count;
    }
  }
  ASSERT_TRUE(borrow_id >= 0);
  // Both the early return inside `if (flag)` and the outer fallthrough return
  // must end the outer borrow `p`.
  ASSERT_TRUE(end_borrow_count >= 2);
}

TEST(TirTest, DeferReleaseDoesNotNullOwnerBeforeScopeExit) {
  DiagnosticEngine diag;
  SourceFile src("src/defer_release.nrqba",
                 "void function release(ptr int p) {\n"
                 "  memory.deallocate(p);\n"
                 "}\n"
                 "int function main() {\n"
                 "  var p = memory.allocate<int>(8);\n"
                 "  p[0] = 42;\n"
                 "  defer release(p);\n"
                 "  print(p[0]);\n"
                 "  return 0;\n"
                 "}\n");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));

  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);

  int p_slot = -1;
  int print_idx = -1;
  int first_null_clear_idx = -1;
  int release_call_idx = -1;
  std::unordered_set<int> null_values;
  const auto& ops = main_fn->operations();
  for (std::size_t i = 0; i < ops.size(); ++i) {
    if (ops[i].kind == tir::OpKind::Alloca && ops[i].slot_name == "p")
      p_slot = ops[i].result.id;
    if (ops[i].kind == tir::OpKind::ConstantNull && ops[i].result.is_valid())
      null_values.insert(ops[i].result.id);
    if (ops[i].kind == tir::OpKind::Print) print_idx = static_cast<int>(i);
    if (ops[i].kind == tir::OpKind::Call && ops[i].callee == "release")
      release_call_idx = static_cast<int>(i);
    if (ops[i].kind == tir::OpKind::Store && p_slot >= 0 &&
        ops[i].lhs.id == p_slot && null_values.count(ops[i].operand.id) != 0 &&
        first_null_clear_idx < 0) {
      first_null_clear_idx = static_cast<int>(i);
    }
  }
  ASSERT_TRUE(p_slot >= 0);
  ASSERT_TRUE(print_idx >= 0);
  ASSERT_TRUE(release_call_idx > print_idx);
  ASSERT_TRUE(first_null_clear_idx > print_idx);
}

// A malformed operation can name a value this function never allocated. The
// verifier must report it and keep going: the per-kind checks below read the
// value records, and reading one that is not there used to go past the vectors.
TEST(TirTest, ReportsAnOperationThatReferencesAnUndefinedValue) {
  tir::Module module;
  auto owned = unique_ptr<tir::Function>(
      new tir::Function("malformed", Type::i64_type()));
  tir::Function* function = module.add_function(std::move(owned));
  tir::Op load;
  load.kind = tir::OpKind::Load;
  load.lhs.id = 99;
  load.result = function->allocate_value(Type::i64_type());
  function->add_operation(load);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  ret.operand = function->allocate_value(Type::i64_type());
  function->add_operation(ret);

  DiagnosticEngine diag;
  ASSERT_FALSE(verify_tir_module(module, diag));
  ASSERT_TRUE(diag.has_errors());
}

// Aggregate elements are operands too: a packed or constructed value that names
// an element the function never allocated is as malformed as a direct operand.
TEST(TirTest, ReportsAnAggregateElementThatReferencesAnUndefinedValue) {
  tir::Module module;
  auto owned = unique_ptr<tir::Function>(
      new tir::Function("malformed_pack", Type::i64_type()));
  tir::Function* function = module.add_function(std::move(owned));
  const Type pair = Type::struct_type(
      "Pair", {{"pointer", Type::pointer_type(Type::i64_type())},
               {"count", Type::i64_type()}});
  tir::Op pack;
  pack.kind = tir::OpKind::AggregatePack;
  pack.result = function->allocate_value(pair);
  tir::Value undefined;
  undefined.id = 12345;
  undefined.type = Type::pointer_type(Type::i64_type());
  pack.aggregate_elements.push_back(undefined);
  function->add_operation(pack);
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  ret.operand = function->allocate_value(Type::i64_type());
  function->add_operation(ret);

  DiagnosticEngine diag;
  ASSERT_FALSE(verify_tir_module(module, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, LowersNestedVariantPatternsWithTagTestsAndProjections) {
  DiagnosticEngine diag;
  SourceFile src("tir_nested_pattern.nrqba",
                 "enum Option<T> { Some(T), None }\n"
                 "int function main() {\n"
                 "  let Option<Option<int>> nested = Option.Some(Option.Some(4));\n"
                 "  return match nested {\n"
                 "    Option.Some(Option.Some(int v)) => v,\n"
                 "    Option.Some(Option.None) => 1,\n"
                 "    Option.None => 0\n"
                 "  };\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  int tags = 0;
  int projections = 0;
  int branches = 0;
  for (const tir::Op& op : main_fn->operations()) {
    if (op.kind == tir::OpKind::AdtTag) ++tags;
    if (op.kind == tir::OpKind::AdtProject) ++projections;
    if (op.kind == tir::OpKind::BranchCond) ++branches;
  }
  ASSERT_TRUE(tags >= 2);
  ASSERT_TRUE(projections >= 1);
  ASSERT_TRUE(branches >= 1);
}

TEST(TirTest, LowersRangeOrAndGuardPatternsToBranchChains) {
  DiagnosticEngine diag;
  SourceFile src("tir_range_or_guard.nrqba",
                 "int function classify(int n) {\n"
                 "  switch (n) {\n"
                 "    case 1..=3 | 7..=9: { return 1; }\n"
                 "    case k if k > 10: { return 2; }\n"
                 "    default: { return 0; }\n"
                 "  }\n"
                 "}\n"
                 "int function main() { return classify(2); }");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* classify = find_function(*module, "classify");
  ASSERT_TRUE(classify != nullptr);
  int branches = 0;
  bool saw_logical_chain = false;
  for (const tir::Op& op : classify->operations()) {
    if (op.kind == tir::OpKind::BranchCond) ++branches;
    if (op.kind == tir::OpKind::Binary &&
        (op.binary_op == tir::BinaryOp::LogicalAnd ||
         op.binary_op == tir::BinaryOp::LogicalOr))
      saw_logical_chain = true;
  }
  // Each range bound, OR alternative, and guard lowers to its own branch
  // instead of materializing a logical-and/or binary operation.
  ASSERT_TRUE(branches >= 4);
  ASSERT_FALSE(saw_logical_chain);
}

TEST(TirTest, LowersOrPatternBindingsIntoSingleSharedSlot) {
  DiagnosticEngine diag;
  SourceFile src("tir_or_pattern_slot.nrqba",
                 "int function pick(int n) {\n"
                 "  return match n {\n"
                 "    (k @ 1..=3) | (k @ 7..=9) => k,\n"
                 "    _ => 0\n"
                 "  };\n"
                 "}\n"
                 "int function main() { return pick(2); }");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* pick = find_function(*module, "pick");
  ASSERT_TRUE(pick != nullptr);
  int k_slots = 0;
  for (const tir::Op& op : pick->operations()) {
    if (op.kind == tir::OpKind::Alloca && op.slot_name == "k") ++k_slots;
  }
  // Both alternatives bind `k`; lowering allocates one slot shared by the OR.
  ASSERT_EQ(k_slots, 1);
}

TEST(TirTest, LowersIfIsNestedBorrowedPattern) {
  DiagnosticEngine diag;
  SourceFile src("tir_if_is_nested.nrqba",
                 "enum Option<T> { Some(T), None }\n"
                 "int function main() {\n"
                 "  let Option<Option<int>> nested = Option.Some(Option.Some(7));\n"
                 "  var int total = 0;\n"
                 "  if (nested is Option.Some(Option.Some(int v))) {\n"
                 "    total = v + 1;\n"
                 "  }\n"
                 "  return total;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  int tags = 0;
  int projections = 0;
  int branches = 0;
  for (const tir::Op& op : main_fn->operations()) {
    if (op.kind == tir::OpKind::AdtTag) ++tags;
    if (op.kind == tir::OpKind::AdtProject) ++projections;
    if (op.kind == tir::OpKind::BranchCond) ++branches;
  }
  ASSERT_TRUE(tags >= 2);
  ASSERT_TRUE(projections >= 1);
  ASSERT_TRUE(branches >= 1);
}

TEST(TirTest, LowersStructTupleAndArrayPatterns) {
  DiagnosticEngine diag;
  SourceFile src("tir_aggregate_patterns.nrqba",
                 "struct Point { int x; int y; }\n"
                 "int function classify(Point p) {\n"
                 "  return match p {\n"
                 "    Point { x: 0, y: 0 } => 0,\n"
                 "    Point { x, y } if x == y => 1,\n"
                 "    Point { x, y, .. } => x + y\n"
                 "  };\n"
                 "}\n"
                 "int function pick(int[3] values) {\n"
                 "  return match values {\n"
                 "    [0, 0, 0] => 0,\n"
                 "    [a, .., c] => a * 10 + c\n"
                 "  };\n"
                 "}\n"
                 "int function pair((int, int) value) {\n"
                 "  return match value {\n"
                 "    (0, 0) => 0,\n"
                 "    (a, b) => a + b\n"
                 "  };\n"
                 "}\n"
                 "int function main() {\n"
                 "  let Point p = Point { x: 1, y: 2 };\n"
                 "  let int[3] arr = [1, 2, 3];\n"
                 "  return classify(p) + pick(arr) + pair((4, 5));\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* classify = find_function(*module, "classify");
  const tir::Function* pick = find_function(*module, "pick");
  const tir::Function* pair = find_function(*module, "pair");
  ASSERT_TRUE(classify != nullptr);
  ASSERT_TRUE(pick != nullptr);
  ASSERT_TRUE(pair != nullptr);
  int classify_branches = 0;
  for (const tir::Op& op : classify->operations())
    if (op.kind == tir::OpKind::BranchCond) ++classify_branches;
  int pick_branches = 0;
  int pick_extracts = 0;
  for (const tir::Op& op : pick->operations()) {
    if (op.kind == tir::OpKind::BranchCond) ++pick_branches;
    if (op.kind == tir::OpKind::GetElementPtr ||
        op.kind == tir::OpKind::AggregateExtract)
      ++pick_extracts;
  }
  int pair_branches = 0;
  int pair_extracts = 0;
  for (const tir::Op& op : pair->operations()) {
    if (op.kind == tir::OpKind::BranchCond) ++pair_branches;
    if (op.kind == tir::OpKind::GetElementPtr ||
        op.kind == tir::OpKind::AggregateExtract)
      ++pair_extracts;
  }
  ASSERT_TRUE(classify_branches >= 2);
  ASSERT_TRUE(pick_branches >= 1);
  ASSERT_TRUE(pick_extracts >= 1);
  ASSERT_TRUE(pair_branches >= 1);
  ASSERT_TRUE(pair_extracts >= 1);
}

TEST(TirTest, LowersGuardedMatchFallthroughForAdtPayload) {
  DiagnosticEngine diag;
  SourceFile src("tir_match_guard_fallthrough.nrqba",
                 "enum Option<T> { Some(T), None }\n"
                 "int function classify(Option<int> o) {\n"
                 "  return match o {\n"
                 "    Option.Some(v) if v > 5 => 1,\n"
                 "    Option.Some(v) => 2,\n"
                 "    Option.None => 0\n"
                 "  };\n"
                 "}\n"
                 "int function main() { return classify(Option<int>.Some(9)); }");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* classify = find_function(*module, "classify");
  ASSERT_TRUE(classify != nullptr);
  int branches = 0;
  int tags = 0;
  int projections = 0;
  for (const tir::Op& op : classify->operations()) {
    if (op.kind == tir::OpKind::BranchCond) ++branches;
    if (op.kind == tir::OpKind::AdtTag) ++tags;
    if (op.kind == tir::OpKind::AdtProject) ++projections;
  }
  ASSERT_TRUE(branches >= 2);
  ASSERT_TRUE(tags >= 1);
  // One projection feeds the guarded arm's borrowed binding; the unguarded
  // fallback projects the payload again once its arm commits.
  ASSERT_TRUE(projections >= 2);
}

TEST(TirTest, LowersTupleDestructuringIntoPatternBindingSlots) {
  DiagnosticEngine diag;
  SourceFile src("tir_tuple_destructuring.nrqba",
                 "int function main() {\n"
                 "  let (a, (b, c)) = (1, (2, 3));\n"
                 "  return a + b + c;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  int a_slots = 0;
  int b_slots = 0;
  int c_slots = 0;
  for (const tir::Op& op : main_fn->operations()) {
    if (op.kind != tir::OpKind::Alloca) continue;
    if (op.slot_name == "a") ++a_slots;
    if (op.slot_name == "b") ++b_slots;
    if (op.slot_name == "c") ++c_slots;
  }
  ASSERT_EQ(a_slots, 1);
  ASSERT_EQ(b_slots, 1);
  ASSERT_EQ(c_slots, 1);
}

TEST(TirTest, LowersMatchStatementBlockArmsWithBranchChain) {
  DiagnosticEngine diag;
  SourceFile src("tir_match_statement.nrqba",
                 "int function classify(int n) {\n"
                 "  var int out = 0;\n"
                 "  match n {\n"
                 "    0..=3 => { out = 1; }\n"
                 "    4..=7 | 12..=15 => { out = 2; }\n"
                 "    k if k > 20 => { out = 3; }\n"
                 "    _ => { out = 4; }\n"
                 "  }\n"
                 "  return out;\n"
                 "}\n"
                 "int function main() { return classify(2) + classify(25); }");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* classify = find_function(*module, "classify");
  ASSERT_TRUE(classify != nullptr);
  int branches = 0;
  for (const tir::Op& op : classify->operations())
    if (op.kind == tir::OpKind::BranchCond) ++branches;
  ASSERT_TRUE(branches >= 4);
}

TEST(TirTest, LowersReadonlyReferencePatternSubject) {
  DiagnosticEngine diag;
  SourceFile src("tir_readonly_pattern.nrqba",
                 "struct Point { int x; int y; }\n"
                 "int function sum(readonly Point& view) {\n"
                 "  return match view { Point { x, y } => x + y };\n"
                 "}\n"
                 "int function main() {\n"
                 "  var Point p = Point { x: 2, y: 3 };\n"
                 "  return sum(&p);\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* sum = find_function(*module, "sum");
  ASSERT_TRUE(sum != nullptr);
  int loads = 0;
  for (const tir::Op& op : sum->operations())
    if (op.kind == tir::OpKind::Load) ++loads;
  ASSERT_TRUE(loads >= 1);
}

TEST(TirTest, LowersSealMarkerAfterInitialization) {
  DiagnosticEngine diag;
  SourceFile src("tir_seal_marker.nrqba",
                 "struct Point { int x; int y; }\n"
                 "int function main() {\n"
                 "  seal Point p = Point { x: 1, y: 2 };\n"
                 "  return p.x;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  ASSERT_TRUE(verify_tir_module(*module, diag));
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  int init_store = -1;
  int seal_index = -1;
  int slot = -1;
  for (std::size_t i = 0; i < main_fn->operations().size(); ++i) {
    const tir::Op& op = main_fn->operations()[i];
    if (op.kind == tir::OpKind::Alloca && op.slot_name == "p")
      slot = op.result.id;
    if (op.kind == tir::OpKind::Store && slot >= 0 &&
        op.lhs.id == slot)
      init_store = static_cast<int>(i);
    if (op.kind == tir::OpKind::Seal && op.slot_name == "p")
      seal_index = static_cast<int>(i);
  }
  ASSERT_TRUE(seal_index >= 0);
  ASSERT_TRUE(init_store >= 0);
  ASSERT_TRUE(init_store < seal_index);
  ASSERT_TRUE(print_tir(*module).find("tir.seal") != std::string::npos);
}

TEST(TirTest, VerifierRejectsWriteToSealedSlot) {
  DiagnosticEngine diag;
  SourceFile src("tir_seal_write.nrqba",
                 "struct Point { int x; int y; }\n"
                 "int function main() {\n"
                 "  seal Point p = Point { x: 1, y: 2 };\n"
                 "  return p.x;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  tir::Function* main_fn = nullptr;
  for (auto& function : module->functions())
    if (function->name() == "main") main_fn = function.get();
  ASSERT_TRUE(main_fn != nullptr);
  std::vector<tir::Op>& ops = main_fn->operations();
  int slot = -1;
  for (const tir::Op& op : ops)
    if (op.kind == tir::OpKind::Alloca && op.slot_name == "p")
      slot = op.result.id;
  std::size_t seal_index = ops.size();
  tir::Op init_store;
  for (std::size_t i = 0; i < ops.size(); ++i) {
    if (ops[i].kind == tir::OpKind::Seal && ops[i].slot_name == "p")
      seal_index = i;
    if (ops[i].kind == tir::OpKind::Store && slot >= 0 &&
        ops[i].lhs.id == slot)
      init_store = ops[i];
  }
  ASSERT_TRUE(seal_index < ops.size());
  ASSERT_TRUE(init_store.lhs.is_valid());
  tir::Op forbidden_store = init_store;
  forbidden_store.compiler_generated = false;
  ops.insert(ops.begin() + static_cast<std::ptrdiff_t>(seal_index + 1),
             forbidden_store);
  ASSERT_FALSE(verify_tir_module(*module, diag));
  ASSERT_TRUE(diag.has_errors());
}

TEST(TirTest, VerifierRejectsGeneratedNonNullWriteToSealedSlot) {
  DiagnosticEngine diag;
  SourceFile src("tir_seal_generated_write.nrqba",
                 "struct Point { int x; int y; }\n"
                 "int function main() {\n"
                 "  seal Point p = Point { x: 1, y: 2 };\n"
                 "  return p.x;\n"
                 "}");
  Lexer lexer(src, diag);
  Parser parser(lexer.tokenize(), diag);
  auto prog = parser.parse_program();
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  TirBuilder builder(diag);
  auto module = builder.lower(*prog);
  ASSERT_TRUE(module != nullptr);
  tir::Function* main_fn = nullptr;
  for (auto& function : module->functions())
    if (function->name() == "main") main_fn = function.get();
  ASSERT_TRUE(main_fn != nullptr);
  std::vector<tir::Op>& ops = main_fn->operations();
  int slot = -1;
  for (const tir::Op& op : ops)
    if (op.kind == tir::OpKind::Alloca && op.slot_name == "p")
      slot = op.result.id;
  std::size_t seal_index = ops.size();
  tir::Op init_store;
  for (std::size_t i = 0; i < ops.size(); ++i) {
    if (ops[i].kind == tir::OpKind::Seal && ops[i].slot_name == "p")
      seal_index = i;
    if (ops[i].kind == tir::OpKind::Store && slot >= 0 &&
        ops[i].lhs.id == slot)
      init_store = ops[i];
  }
  ASSERT_TRUE(seal_index < ops.size());
  ASSERT_TRUE(init_store.lhs.is_valid());
  tir::Op forbidden_store = init_store;
  forbidden_store.compiler_generated = true;
  ops.insert(ops.begin() + static_cast<std::ptrdiff_t>(seal_index + 1),
             forbidden_store);
  ASSERT_FALSE(verify_tir_module(*module, diag));
  ASSERT_TRUE(diag.has_errors());
}
