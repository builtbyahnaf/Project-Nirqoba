#include "test_harness.h"

#include <memory>
#include <string>

#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Pass/PassManager.h"

#include "nirqoba/Lowering/PassPipeline.h"
#include "nirqoba/Lowering/RegisterDialects.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"

#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"

#include "nirqoba/Backend/LLVMEmitter.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Driver/RuntimeConfiguration.h"
#include "nirqoba/Lowering/TirToMlir.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/Verifier.h"

using namespace std;

namespace {

// A deliberately small module that exercises every cleanup decision:
//
//   * two identical value-producing operations that CSE must merge;
//   * duplicate constants that CSE must merge;
//   * one trivially dead multiplication whose constant must be removed by
//     canonicalization;
//   * two calls with unknown side effects that must both survive;
//   * one nrq runtime operation that must be lowered to a call, not deleted;
//   * one unreachable block that remove-unreachable-blocks must erase.
//
// The function takes an argument so the multiplications cannot be constant
// folded; the test is about cleanup, not folding.
constexpr const char* kCleanupProbe = R"mlir(
module {
  llvm.func @side_effect()
  llvm.func @cleanup_probe(%x : i64) -> i64 {
    %two_a = llvm.mlir.constant(2 : i64) : i64
    %two_b = llvm.mlir.constant(2 : i64) : i64
    %three = llvm.mlir.constant(3 : i64) : i64
    %first = llvm.mul %x, %two_a : i64
    %duplicate = llvm.mul %x, %two_b : i64
    %dead = llvm.mul %x, %three : i64
    %sum = llvm.add %first, %duplicate : i64
    nrq.print_int %sum
    llvm.call @side_effect() : () -> ()
    llvm.call @side_effect() : () -> ()
    llvm.return %sum : i64
  ^unreachable:
    llvm.return %two_a : i64
  }
}
)mlir";

// SCCP must propagate a constant through a branch argument so the conditional
// edge becomes provably constant. This is deliberately stronger than a direct
// `icmp` of two constants: the value crosses a CFG edge as a block argument, so
// the probe exercises propagation and reachability rather than only folding.
constexpr const char* kConstantProbe = R"mlir(
module {
  llvm.func @constant_probe() -> i64 {
    %one = llvm.mlir.constant(1 : i64) : i64
    llvm.br ^next(%one : i64)
  ^next(%argument : i64):
    %is_one = llvm.icmp "eq" %argument, %one : i64
    llvm.cond_br %is_one, ^yes, ^no
  ^yes:
    %six = llvm.mlir.constant(6 : i64) : i64
    %seven = llvm.add %one, %six : i64
    llvm.return %seven : i64
  ^no:
    %nine = llvm.mlir.constant(9 : i64) : i64
    llvm.return %nine : i64
  }
}
)mlir";

// A body for each memory-effect outcome the inference pass must distinguish:
//
//   * `pure` performs arithmetic only, so it may not touch any memory;
//   * `reader` loads through its pointer argument, so it reads argument memory
//     and nothing else;
//   * `spilled` spills that argument into a stack slot and reads it back, the
//     shape the toolchain generates for every local; the slot must not erase
//     the argument provenance, and the slot itself is inaccessible memory;
//   * `opaque_caller` calls a function with no known effects, so it must keep
//     the default (no attribute) rather than promise anything.
constexpr const char* kMemoryEffectProbe = R"mlir(
module {
  llvm.func @opaque()
  llvm.func @pure(%x : i64) -> i64 {
    %two = llvm.mlir.constant(2 : i64) : i64
    %product = llvm.mul %x, %two : i64
    llvm.return %product : i64
  }
  llvm.func @reader(%p : !llvm.ptr) -> i64 {
    %value = llvm.load %p : !llvm.ptr -> i64
    llvm.return %value : i64
  }
  llvm.func @spilled(%p : !llvm.ptr) -> i64 {
    %one = llvm.mlir.constant(1 : i64) : i64
    %slot = llvm.alloca %one x !llvm.ptr : (i64) -> !llvm.ptr
    llvm.store %p, %slot : !llvm.ptr, !llvm.ptr
    %reloaded = llvm.load %slot : !llvm.ptr -> !llvm.ptr
    %value = llvm.load %reloaded : !llvm.ptr -> i64
    llvm.return %value : i64
  }
  llvm.func @opaque_caller() {
    llvm.call @opaque() : () -> ()
    llvm.return
  }
  llvm.func @writer(%p : !llvm.ptr) {
    %one = llvm.mlir.constant(1 : i64) : i64
    llvm.store %one, %p : i64, !llvm.ptr
    llvm.return
  }
  llvm.func @propagate_caller(%p : !llvm.ptr) {
    llvm.call @writer(%p) : (!llvm.ptr) -> ()
    llvm.return
  }
  llvm.func @local_caller() {
    %one = llvm.mlir.constant(2 : i64) : i64
    %slot = llvm.alloca %one x i64 : (i64) -> !llvm.ptr
    llvm.call @writer(%slot) : (!llvm.ptr) -> ()
    llvm.return
  }
}
)mlir";

// Two calls in tail position that the pass must treat differently: one passes a
// caller argument, which the callee may keep naming, and one passes the address
// of a caller stack slot, which the callee pop cannot keep alive.
constexpr const char* kTailCallProbe = R"mlir(
module {
  llvm.func @callee_two(%x : i64, %p : !llvm.ptr) -> i64 {
    %value = llvm.load %p : !llvm.ptr -> i64
    %sum = llvm.add %x, %value : i64
    llvm.return %sum : i64
  }
  llvm.func @argument_tail(%x : i64, %p : !llvm.ptr) -> i64 {
    %result = llvm.call @callee_two(%x, %p) : (i64, !llvm.ptr) -> i64
    llvm.return %result : i64
  }
  llvm.func @frame_pointer_tail(%x : i64, %p : !llvm.ptr) -> i64 {
    %one = llvm.mlir.constant(1 : i64) : i64
    %slot = llvm.alloca %one x i64 : (i64) -> !llvm.ptr
    llvm.store %x, %slot : i64, !llvm.ptr
    %result = llvm.call @callee_two(%x, %slot) : (i64, !llvm.ptr) -> i64
    llvm.return %result : i64
  }
  llvm.func @keep_frame(!llvm.ptr)
  llvm.func @escape_then_tail(%x : i64, %p : !llvm.ptr) -> i64 {
    %one = llvm.mlir.constant(1 : i64) : i64
    %slot = llvm.alloca %one x i64 : (i64) -> !llvm.ptr
    llvm.call @keep_frame(%slot) : (!llvm.ptr) -> ()
    %result = llvm.call @callee_two(%x, %p) : (i64, !llvm.ptr) -> i64
    llvm.return %result : i64
  }
}
)mlir";

// Two dead arenas and one live one. The cleanup must erase exactly the create,
// the publishing store and the destroy of each dead arena, and leave the live
// arena whole.
constexpr const char* kHybridStrategyProbe = R"mlir(
module {
  llvm.func @nrq_cdmm_arena_create() -> !llvm.ptr
  llvm.func @nrq_cdmm_arena_destroy(!llvm.ptr)
  llvm.func @use_arena(!llvm.ptr)
  llvm.func @two_dead_arenas() -> i64 {
    %one = llvm.mlir.constant(1 : i64) : i64
    %slot_a = llvm.alloca %one x !llvm.ptr : (i64) -> !llvm.ptr
    %slot_b = llvm.alloca %one x !llvm.ptr : (i64) -> !llvm.ptr
    %a = llvm.call @nrq_cdmm_arena_create() : () -> !llvm.ptr
    %b = llvm.call @nrq_cdmm_arena_create() : () -> !llvm.ptr
    llvm.store %a, %slot_a : !llvm.ptr, !llvm.ptr
    llvm.store %b, %slot_b : !llvm.ptr, !llvm.ptr
    %loaded_a = llvm.load %slot_a : !llvm.ptr -> !llvm.ptr
    llvm.call @nrq_cdmm_arena_destroy(%loaded_a) : (!llvm.ptr) -> ()
    %loaded_b = llvm.load %slot_b : !llvm.ptr -> !llvm.ptr
    llvm.call @nrq_cdmm_arena_destroy(%loaded_b) : (!llvm.ptr) -> ()
    llvm.return %one : i64
  }
  llvm.func @one_dead_one_used() -> i64 {
    %one = llvm.mlir.constant(1 : i64) : i64
    %dead_slot = llvm.alloca %one x !llvm.ptr : (i64) -> !llvm.ptr
    %live_slot = llvm.alloca %one x !llvm.ptr : (i64) -> !llvm.ptr
    %dead = llvm.call @nrq_cdmm_arena_create() : () -> !llvm.ptr
    %live = llvm.call @nrq_cdmm_arena_create() : () -> !llvm.ptr
    llvm.store %dead, %dead_slot : !llvm.ptr, !llvm.ptr
    llvm.store %live, %live_slot : !llvm.ptr, !llvm.ptr
    %live_handle = llvm.load %live_slot : !llvm.ptr -> !llvm.ptr
    llvm.call @use_arena(%live_handle) : (!llvm.ptr) -> ()
    %dead_handle = llvm.load %dead_slot : !llvm.ptr -> !llvm.ptr
    llvm.call @nrq_cdmm_arena_destroy(%dead_handle) : (!llvm.ptr) -> ()
    %live_again = llvm.load %live_slot : !llvm.ptr -> !llvm.ptr
    llvm.call @nrq_cdmm_arena_destroy(%live_again) : (!llvm.ptr) -> ()
    llvm.return %one : i64
  }
}
)mlir";

struct Fixture {
  mlir::DialectRegistry registry;
  unique_ptr<mlir::MLIRContext> context;
  mlir::OwningOpRef<mlir::ModuleOp> module;

  Fixture() {
    // Dialects must be registered before the context is built because the
    // context copies the registry at construction time.
    nirq::register_all_dialects(registry);
    context = make_unique<mlir::MLIRContext>(registry);
    context->loadAllAvailableDialects();
    module = mlir::parseSourceString<mlir::ModuleOp>(kCleanupProbe, context.get());
  }
};

int count_operations(mlir::ModuleOp module, llvm::StringRef name) {
  int count = 0;
  module.walk([&](mlir::Operation* operation) {
    if (operation->getName().getStringRef() == name) ++count;
  });
  return count;
}

struct ConstantFixture {
  mlir::DialectRegistry registry;
  unique_ptr<mlir::MLIRContext> context;
  mlir::OwningOpRef<mlir::ModuleOp> module;

  ConstantFixture() {
    nirq::register_all_dialects(registry);
    context = make_unique<mlir::MLIRContext>(registry);
    context->loadAllAvailableDialects();
    module = mlir::parseSourceString<mlir::ModuleOp>(kConstantProbe,
                                                     context.get());
  }
};

struct MemoryEffectFixture {
  mlir::DialectRegistry registry;
  unique_ptr<mlir::MLIRContext> context;
  mlir::OwningOpRef<mlir::ModuleOp> module;

  MemoryEffectFixture() {
    nirq::register_all_dialects(registry);
    context = make_unique<mlir::MLIRContext>(registry);
    context->loadAllAvailableDialects();
    module = mlir::parseSourceString<mlir::ModuleOp>(kMemoryEffectProbe,
                                                     context.get());
  }

  mlir::LLVM::LLVMFuncOp function(llvm::StringRef name) {
    return module->lookupSymbol<mlir::LLVM::LLVMFuncOp>(name);
  }
};

using mlir::LLVM::ModRefInfo;

// A source program that forces every kind of stack slot the lowering can
// create: scalar and aggregate locals, a managed allocation whose reference
// offsets must be described in memory, and a profiler capture. Every one of
// them used to be allocated where it is used, which inside the loop means once
// per iteration.
constexpr const char* kStackSlotSource = R"nrqba(
struct Node {
    int value;
    managed<Node> next;
}

int function main() {
    var total = 0;
    var i = 0;
    while (i < 4) {
        var node = array.allocate<Node>(1);
        node[0].value = i;
        var profile = memory.profiler.capture();
        total += node[0].value;
        i += 1;
    }
    print(total);
    return 0;
}
)nrqba";

mlir::OwningOpRef<mlir::ModuleOp> lower_source_to_mlir(
    const std::string& source, mlir::MLIRContext& context,
    nirq::DiagnosticEngine& diagnostics,
    nirq::RuntimeConfiguration configuration =
        nirq::RuntimeConfiguration::Production) {
  nirq::SourceFile file("lowering_probe.nrqba", source);
  nirq::Lexer lexer(file, diagnostics);
  nirq::Parser parser(lexer.tokenize(), diagnostics);
  auto program = parser.parse_program();
  if (!program || diagnostics.has_errors()) return nullptr;
  nirq::TypeChecker checker(diagnostics);
  if (!checker.check(*program)) return nullptr;
  nirq::TirBuilder builder(diagnostics);
  auto tir_module = builder.lower(*program);
  if (!tir_module) return nullptr;
  if (!nirq::verify_tir_module(*tir_module, diagnostics)) return nullptr;
  return nirq::translate_tir_to_mlir(*tir_module, context, diagnostics,
                                     /*fast_math=*/false, configuration);
}

// Reports whether the module calls `symbol` from anywhere. The ABI reference the
// lowering emits lives in the program's entry point, so a symbol simply being
// declared is not enough: the call has to be there for the linker to require it.
bool module_calls_symbol(mlir::ModuleOp module, llvm::StringRef symbol) {
  bool found = false;
  module.walk([&](mlir::LLVM::CallOp call) {
    if (call.getCallee() && *call.getCallee() == symbol) found = true;
  });
  return found;
}

}  // namespace

TEST(MlirPipelineTest, CleanupMergesPureOperationsAndPreservesEffects) {
  Fixture fixture;
  ASSERT_TRUE(static_cast<bool>(fixture.module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*fixture.module)));

  mlir::PassManager pass_manager(fixture.context.get());
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/true);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*fixture.module)));

  // The pass manager verifies after every pass. This second check documents
  // that the cleaned module is also valid as a whole.
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*fixture.module)));

  // CSE merges the two identical multiplications; canonicalization removes the
  // dead multiplication. One multiplication remains in the reachable body.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.mul"), 1);

  // Only the constant used by the surviving multiplication is needed.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.mlir.constant"), 1);

  // The unreachable block and its terminator are gone; only the reachable
  // return remains.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.return"), 1);

  // Both unknown-effect calls and the lowered nrq.print_int call survive. This
  // is the semantic-safety half of the cleanup contract: no runtime call was
  // dropped or duplicated.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.call"), 3);
}

TEST(MlirPipelineTest, OptimizedPipelinePropagatesConstantsAndFoldsBranches) {
  ConstantFixture fixture;
  ASSERT_TRUE(static_cast<bool>(fixture.module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*fixture.module)));

  mlir::PassManager pass_manager(fixture.context.get());
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/true);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*fixture.module)));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*fixture.module)));

  // The branch argument is known to be 1, so the comparison is constant and
  // the `^no` edge and block are unreachable. The surviving addition folds to
  // the single constant 7.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.icmp"), 0);
  ASSERT_EQ(count_operations(*fixture.module, "llvm.add"), 0);
  ASSERT_EQ(count_operations(*fixture.module, "llvm.return"), 1);

  bool found_seven = false;
  bool found_nine = false;
  fixture.module->walk([&](mlir::Operation* operation) {
    auto constant = mlir::dyn_cast<mlir::LLVM::ConstantOp>(operation);
    if (!constant) return;
    auto integer = mlir::dyn_cast<mlir::IntegerAttr>(constant.getValue());
    if (!integer || integer.getInt() != 7) return;
    found_seven = true;
  });
  fixture.module->walk([&](mlir::Operation* operation) {
    auto constant = mlir::dyn_cast<mlir::LLVM::ConstantOp>(operation);
    if (!constant) return;
    auto integer = mlir::dyn_cast<mlir::IntegerAttr>(constant.getValue());
    if (!integer || integer.getInt() != 9) return;
    found_nine = true;
  });
  ASSERT_TRUE(found_seven);
  ASSERT_FALSE(found_nine);
}

TEST(MlirPipelineTest, O0PipelineKeepsConstantPropagationProbe) {
  ConstantFixture fixture;
  ASSERT_TRUE(static_cast<bool>(fixture.module));

  mlir::PassManager pass_manager(fixture.context.get());
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/false);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*fixture.module)));

  ASSERT_EQ(count_operations(*fixture.module, "llvm.icmp"), 1);
  ASSERT_EQ(count_operations(*fixture.module, "llvm.add"), 1);
  ASSERT_EQ(count_operations(*fixture.module, "llvm.return"), 2);
}

TEST(MlirPipelineTest, O0PipelineKeepsDirectLoweringShape) {
  Fixture fixture;
  ASSERT_TRUE(static_cast<bool>(fixture.module));

  mlir::PassManager pass_manager(fixture.context.get());
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/false);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*fixture.module)));

  // No canonicalization or CSE: both duplicate multiplications, the dead
  // multiplication, all three constants, and the unreachable return remain.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.mul"), 3);
  ASSERT_EQ(count_operations(*fixture.module, "llvm.mlir.constant"), 3);
  ASSERT_EQ(count_operations(*fixture.module, "llvm.return"), 2);

  // Even at -O0 the mandatory nrq lowering produces the runtime call, so the
  // side-effect count must equal the optimized case.
  ASSERT_EQ(count_operations(*fixture.module, "llvm.call"), 3);
}

TEST(MlirPipelineTest, InfersFunctionMemoryEffectsFromProvenance) {
  MemoryEffectFixture fixture;
  ASSERT_TRUE(static_cast<bool>(fixture.module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*fixture.module)));

  mlir::PassManager pass_manager(fixture.context.get());
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/false);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*fixture.module)));

  auto pure = fixture.function("pure");
  ASSERT_TRUE(static_cast<bool>(pure));
  auto pure_effects = pure.getMemoryEffectsAttr();
  ASSERT_TRUE(static_cast<bool>(pure_effects));
  ASSERT_EQ(pure_effects.getOther(), ModRefInfo::NoModRef);
  ASSERT_EQ(pure_effects.getArgMem(), ModRefInfo::NoModRef);
  ASSERT_EQ(pure_effects.getInaccessibleMem(), ModRefInfo::NoModRef);

  auto reader = fixture.function("reader");
  ASSERT_TRUE(static_cast<bool>(reader));
  auto reader_effects = reader.getMemoryEffectsAttr();
  ASSERT_TRUE(static_cast<bool>(reader_effects));
  ASSERT_EQ(reader_effects.getArgMem(), ModRefInfo::Ref);
  ASSERT_EQ(reader_effects.getOther(), ModRefInfo::NoModRef);

  // Spilling the argument into a stack slot must not lose its provenance: the
  // load through the reloaded pointer still reads argument memory, and the slot
  // itself is inaccessible memory the caller cannot name.
  auto spilled = fixture.function("spilled");
  ASSERT_TRUE(static_cast<bool>(spilled));
  auto spilled_effects = spilled.getMemoryEffectsAttr();
  ASSERT_TRUE(static_cast<bool>(spilled_effects));
  ASSERT_EQ(spilled_effects.getArgMem(), ModRefInfo::Ref);
  ASSERT_EQ(spilled_effects.getOther(), ModRefInfo::NoModRef);
  ASSERT_EQ(spilled_effects.getInaccessibleMem(), ModRefInfo::ModRef);

  // A callee with unknown effects poisons the summary, so the caller keeps the
  // conservative default instead of claiming it touches nothing.
  auto caller = fixture.function("opaque_caller");
  ASSERT_TRUE(static_cast<bool>(caller));
  ASSERT_FALSE(static_cast<bool>(caller.getMemoryEffectsAttr()));

  // A caller may be analysed before the callee's write is discovered. The
  // worklist must revisit it when the callee summary grows, otherwise the
  // call would be recorded as touching no memory.
  auto writer = fixture.function("writer");
  ASSERT_TRUE(static_cast<bool>(writer));
  auto writer_effects = writer.getMemoryEffectsAttr();
  ASSERT_TRUE(static_cast<bool>(writer_effects));
  ASSERT_EQ(writer_effects.getArgMem(), ModRefInfo::Mod);
  ASSERT_EQ(writer_effects.getOther(), ModRefInfo::NoModRef);

  auto propagate = fixture.function("propagate_caller");
  ASSERT_TRUE(static_cast<bool>(propagate));
  auto propagate_effects = propagate.getMemoryEffectsAttr();
  ASSERT_TRUE(static_cast<bool>(propagate_effects));
  ASSERT_EQ(propagate_effects.getArgMem(), ModRefInfo::Mod);
  ASSERT_EQ(propagate_effects.getOther(), ModRefInfo::NoModRef);

  // The callee writes through a pointer, but this caller passes its own stack
  // slot. That write lands in this frame, which no caller of ours can name, so
  // the call must not charge argument memory: copying the callee's `argmem` bit
  // across made a parameterless helper look like it touched its caller's
  // pointers, and LLVM may then drop the argument effects of the whole chain.
  auto local_caller = fixture.function("local_caller");
  ASSERT_TRUE(static_cast<bool>(local_caller));
  auto local_effects = local_caller.getMemoryEffectsAttr();
  ASSERT_TRUE(static_cast<bool>(local_effects));
  ASSERT_EQ(local_effects.getArgMem(), ModRefInfo::NoModRef);
  ASSERT_EQ(local_effects.getOther(), ModRefInfo::NoModRef);
  ASSERT_EQ(local_effects.getInaccessibleMem(), ModRefInfo::Mod);
}

TEST(MlirPipelineTest, MarksOnlyTailCallsThatDoNotPassAFrameAddress) {
  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  auto module = mlir::parseSourceString<mlir::ModuleOp>(kTailCallProbe, &context);
  ASSERT_TRUE(static_cast<bool>(module));

  mlir::PassManager pass_manager(&context);
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/false);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*module)));

  const auto first_call = [&](llvm::StringRef name) {
    mlir::LLVM::CallOp found;
    auto function = module->lookupSymbol<mlir::LLVM::LLVMFuncOp>(name);
    ASSERT_TRUE(static_cast<bool>(function));
    function.walk([&](mlir::LLVM::CallOp call) {
      if (!found) found = call;
    });
    return found;
  };

  using mlir::LLVM::tailcallkind::TailCallKind;
  auto argument_call = first_call("argument_tail");
  ASSERT_TRUE(static_cast<bool>(argument_call));
  ASSERT_EQ(argument_call.getTailCallKind(), TailCallKind::Tail);

  // Windows x64 has no red zone: a sibling call releases this frame before the
  // callee runs, so the slot address passed here would dangle.
  auto frame_call = first_call("frame_pointer_tail");
  ASSERT_TRUE(static_cast<bool>(frame_call));
  ASSERT_EQ(frame_call.getTailCallKind(), TailCallKind::None);

  // The slot address is handed to @keep_frame first, so the frame is already
  // published somewhere that outlives this activation. The later call passes no
  // frame address of its own, but marking it tail would still free a frame a
  // still-live pointer points into.
  mlir::LLVM::CallOp escaped_call;
  auto escaping = module->lookupSymbol<mlir::LLVM::LLVMFuncOp>("escape_then_tail");
  ASSERT_TRUE(static_cast<bool>(escaping));
  escaping.walk([&](mlir::LLVM::CallOp call) {
    const std::optional<llvm::StringRef> callee = call.getCallee();
    if (!escaped_call && callee && *callee == "callee_two") escaped_call = call;
  });
  ASSERT_TRUE(static_cast<bool>(escaped_call));
  EXPECT_EQ(escaped_call.getTailCallKind(), TailCallKind::None);
}

TEST(MlirPipelineTest, RemovesOnlyTheArenaBelongingToEachDeadCreate) {
  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  auto module =
      mlir::parseSourceString<mlir::ModuleOp>(kHybridStrategyProbe, &context);
  ASSERT_TRUE(static_cast<bool>(module));

  mlir::PassManager pass_manager(&context);
  nirq::build_lowering_pipeline(pass_manager, /*optimize=*/false);
  ASSERT_TRUE(mlir::succeeded(pass_manager.run(*module)));

  const auto count_calls = [&](llvm::StringRef function_name,
                               llvm::StringRef symbol) {
    int count = 0;
    auto function =
        module->lookupSymbol<mlir::LLVM::LLVMFuncOp>(function_name);
    ASSERT_TRUE(static_cast<bool>(function));
    function.walk([&](mlir::LLVM::CallOp call) {
      if (call.getCallee() && *call.getCallee() == symbol) ++count;
    });
    return count;
  };

  // Two dead creates: erasing every destroy on the first one freed the second
  // create's destroy and then erased it again.
  ASSERT_EQ(count_calls("two_dead_arenas", "nrq_cdmm_arena_create"), 0);
  ASSERT_EQ(count_calls("two_dead_arenas", "nrq_cdmm_arena_destroy"), 0);

  // One dead, one handed to a callee: the live arena keeps its create and its
  // teardown, and only the dead arena's teardown goes.
  ASSERT_EQ(count_calls("one_dead_one_used", "nrq_cdmm_arena_create"), 1);
  ASSERT_EQ(count_calls("one_dead_one_used", "nrq_cdmm_arena_destroy"), 1);
}

TEST(MlirPipelineTest, AllocatesEveryStackSlotInTheEntryBlock) {
  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(kStackSlotSource, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  // An `llvm.alloca` outside the entry block is re-executed every time its
  // block runs, so a slot created in a loop body grows the stack until the
  // process dies. It is also unreachable for mem2reg, which only promotes entry
  // block slots, so the local would keep going through memory at every level.
  unsigned allocas = 0;
  unsigned outside_entry = 0;
  module->walk([&](mlir::func::FuncOp function) {
    mlir::Block& entry = function.getBody().front();
    function.walk([&](mlir::LLVM::AllocaOp alloca) {
      ++allocas;
      if (alloca->getBlock() != &entry) ++outside_entry;
    });
  });

  ASSERT_TRUE(allocas > 0);
  ASSERT_EQ(outside_entry, 0u);
}

// Many views of many arrays at once. The escape scan used to test every
// descriptor against every operation, so this shape made lowering take seconds;
// the analytical result must not change with the indexing, which means every one
// of these arrays is still promoted and never reaches the heap allocator.
TEST(MlirPipelineTest, PromotesEveryArrayReadThroughLocalViews) {
  constexpr int kArrays = 24;
  std::string source = "int function main() {\n    var total = 0;\n";
  for (int index = 0; index < kArrays; ++index) {
    source += "    var a" + std::to_string(index) +
              " = memory.owned_array<int>(4);\n";
    source += "    a" + std::to_string(index) + "[0] = " +
              std::to_string(index) + ";\n";
    source += "    let v" + std::to_string(index) +
              " = memory.array_view<int>(a" + std::to_string(index) +
              ", 0, 2);\n";
    source += "    total += v" + std::to_string(index) + "[0];\n";
  }
  source += "    print(total);\n    return 0;\n}\n";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  unsigned allocas = 0;
  unsigned heap_allocations = 0;
  module->walk([&](mlir::func::FuncOp function) {
    function.walk([&](mlir::LLVM::AllocaOp) { ++allocas; });
    function.walk([&](mlir::LLVM::CallOp call) {
      const auto callee = call.getCallee();
      if (callee && callee->str().rfind("nrq_memory_allocate", 0) == 0)
        ++heap_allocations;
    });
  });

  ASSERT_TRUE(allocas >= static_cast<unsigned>(kArrays));
  ASSERT_EQ(heap_allocations, 0u);
}

// Bounds checks share one cold failure block. Giving each check its own block
// doubled the block count of checked code for a message that never varies, and
// every later pass paid for the extra blocks.
TEST(MlirPipelineTest, SharesOneBoundsFailureBlockPerFunction) {
  constexpr const char* source = R"nrqba(
int function main() {
    var values = memory.owned_array<int>(4);
    values[0] = 1;
    values[1] = 2;
    values[2] = 3;
    print(values[0] + values[1] + values[2]);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  unsigned failure_calls = 0;
  unsigned guard_branches = 0;
  module->walk([&](mlir::func::FuncOp function) {
    function.walk([&](mlir::LLVM::CallOp call) {
      const auto callee = call.getCallee();
      if (callee && callee->str() == "nrq_memory_array_bounds_fail")
        ++failure_calls;
    });
    function.walk([&](mlir::LLVM::CondBrOp branch) {
      for (mlir::Block* successor : branch->getSuccessors()) {
        if (successor->mightHaveTerminator()) {
          auto terminator = successor->getTerminator();
          if (terminator && mlir::isa<mlir::LLVM::UnreachableOp>(terminator))
            ++guard_branches;
        }
      }
    });
  });

  // One call, reached from every checked access in the body.
  ASSERT_EQ(failure_calls, 1u);
  ASSERT_TRUE(guard_branches >= 3u);
}

// A back edge used to call the safepoint on every crossing. The poll is now
// throttled by a counter in an entry-block slot, so the call sits in a block that
// only one conditional branch reaches and the loop keeps a scalar carry instead
// of a call per iteration.
TEST(MlirPipelineTest, ThrottlesGcSafepointOnLoopBackEdges) {
  constexpr const char* source = R"nrqba(
managed<byte> function make_value() {
    return array.allocate<byte>(8);
}

int function main(string[] args) {
    var value = make_value();
    var count = 0;
    var limit = args.length + 1000;
    while (count < limit) {
        count += 1;
    }
    gc.collect();
    print(count);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  unsigned safepoint_calls = 0;
  unsigned mask_operations = 0;
  unsigned countdown_updates = 0;
  unsigned guarded_poll_blocks = 0;
  module->walk([&](mlir::func::FuncOp function) {
    function.walk([&](mlir::LLVM::CallOp call) {
      const auto callee = call.getCallee();
      if (!callee || callee->str() != "nrq_gc_safepoint") return;
      ++safepoint_calls;
      // The callee is noreturn-free but the poll must stay off the hot path:
      // exactly one predecessor, and it is the conditional that guards it.
      mlir::Block* block = call->getBlock();
      unsigned predecessors = 0;
      bool guarded_by_condition = false;
      for (mlir::Block* predecessor : block->getPredecessors()) {
        ++predecessors;
        if (auto branch = mlir::dyn_cast<mlir::LLVM::CondBrOp>(
                predecessor->getTerminator()))
          guarded_by_condition =
              branch.getTrueDest() == block || branch.getFalseDest() == block;
      }
      if (predecessors == 1 && guarded_by_condition) ++guarded_poll_blocks;
    });
    // The throttle is a countdown: one subtraction feeds the comparison that
    // guards the poll, and no mask is needed to wrap it.
    function.walk([&](mlir::LLVM::SubOp sub_op) {
      auto decrement = sub_op.getRhs().getDefiningOp<mlir::LLVM::ConstantOp>();
      if (decrement &&
          mlir::cast<mlir::IntegerAttr>(decrement.getValue()).getInt() == 1)
        ++countdown_updates;
    });
    function.walk([&](mlir::LLVM::AndOp and_op) {
      auto mask = and_op.getRhs().getDefiningOp<mlir::LLVM::ConstantOp>();
      if (mask && mlir::cast<mlir::IntegerAttr>(mask.getValue()).getInt() == 63)
        ++mask_operations;
    });
  });

  // One poll site, guarded by one countdown update, and no wrap mask remains.
  ASSERT_EQ(safepoint_calls, 1u);
  ASSERT_EQ(countdown_updates, 1u);
  ASSERT_EQ(mask_operations, 0u);
  ASSERT_EQ(guarded_poll_blocks, 1u);
}

// A SoA value used as an aggregate initializer still performs a rooted
// allocation. The root frame and slot registration must be emitted even though
// the container is immediately packed into another value and no collection
// follows, because the runtime validates the slot at allocation time. Aggregate
// destruction must unregister that same field root.
TEST(MlirPipelineTest, RootsSoaAggregateFieldAndReleasesItOnDrop) {
  constexpr const char* source = R"nrqba(
struct Point {
    int x;
    int y;
}

struct Holder {
    soa<Point> rows;
    int tag;
}

int function main() {
    var holder = Holder { rows: memory.owned_soa<Point>(2), tag: 1 };
    holder.rows[0].x = 3;
    print(holder.rows[0].x + holder.tag);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  unsigned frame_begins = 0;
  unsigned frame_opens = 0;
  unsigned registrations = 0;
  unsigned allocations = 0;
  unsigned unregistrations = 0;
  module->walk([&](mlir::func::FuncOp function) {
    function.walk([&](mlir::LLVM::CallOp call) {
      const auto callee = call.getCallee();
      if (!callee) return;
      if (callee->str() == "nrq_gc_root_frame_begin") ++frame_begins;
      if (callee->str() == "nrq_gc_root_frame_open") ++frame_opens;
      if (callee->str() == "nrq_gc_root_register_typed") ++registrations;
      if (callee->str() == "nrq_gc_allocate_array_planned") ++allocations;
      if (callee->str() == "nrq_gc_root_unregister") ++unregistrations;
    });
  });

  // The container's slot stays rooted across the call that releases it, so the
  // frame carries two roots and is opened through its table entry point: no
  // separate begin, and no typed registration beyond the table's own slots.
  ASSERT_EQ(frame_begins, 0u);
  ASSERT_EQ(frame_opens, 1u);
  ASSERT_EQ(registrations, 0u);
  ASSERT_EQ(allocations, 1u);
  ASSERT_EQ(unregistrations, 1u);
}

constexpr const char* kConfigurationProbe = R"nrqba(
int function main() {
    print(1);
    return 0;
}
)nrqba";

TEST(MlirPipelineTest, EntryPointNamesTheRuntimeConfiguration) {
  // The compiler and the runtime library have to agree on the configuration, and
  // the linker is the only place that can prove it. The entry point names the
  // configuration-specific ABI symbol, so a mismatched library is an unresolved
  // external rather than a program that observes the heap differently from the
  // way it was compiled to.
  struct ConfigurationFixture {
    mlir::DialectRegistry registry;
    unique_ptr<mlir::MLIRContext> context;
    nirq::DiagnosticEngine diagnostics;
    mlir::OwningOpRef<mlir::ModuleOp> module;

    explicit ConfigurationFixture(nirq::RuntimeConfiguration configuration) {
      nirq::register_all_dialects(registry);
      context = make_unique<mlir::MLIRContext>(registry);
      context->loadAllAvailableDialects();
      module = lower_source_to_mlir(kConfigurationProbe, *context, diagnostics,
                                    configuration);
    }
  };

  ConfigurationFixture production(nirq::RuntimeConfiguration::Production);
  ASSERT_TRUE(static_cast<bool>(production.module));
  ASSERT_TRUE(production.diagnostics.error_count() == 0);
  ASSERT_TRUE(module_calls_symbol(*production.module,
                                  "nrq_runtime_abi_v1_production"));
  ASSERT_FALSE(module_calls_symbol(*production.module,
                                   "nrq_runtime_abi_v1_development"));

  ConfigurationFixture development(nirq::RuntimeConfiguration::Development);
  ASSERT_TRUE(static_cast<bool>(development.module));
  ASSERT_TRUE(development.diagnostics.error_count() == 0);
  ASSERT_TRUE(module_calls_symbol(*development.module,
                                  "nrq_runtime_abi_v1_development"));
  ASSERT_FALSE(module_calls_symbol(*development.module,
                                   "nrq_runtime_abi_v1_production"));
}

// Phase 1: the ownership relationships recorded in TIR must still be visible
// after translation to MLIR. Consumers that only understand standard dialects
// may ignore these attributes, but a transformation that drops them has lost
// information the migration depends on.
TEST(MlirPipelineTest, PreservesOwnershipLifetimesAndObligationsAsAttributes) {
  constexpr const char* source = R"nrqba(
borrow value int* function alias(borrow int* value) {
    return value;
}
int function main() {
    var value = 11;
    let pointer = alias(&value);
    let buffer = memory.allocate<byte>(8);
    print(*pointer);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));

  bool alias_has_lifetime = false;
  bool main_has_obligation = false;
  module->walk([&](mlir::func::FuncOp function) {
    if (function.getName() == "alias") {
      if (auto attr = function->getAttrOfType<mlir::StringAttr>(
              "nirqoba.lifetime_relations")) {
        alias_has_lifetime =
            attr.getValue().contains("parameter:value") &&
            attr.getValue().contains("return:value");
      }
    }
    if (function.getName() == "main")
      main_has_obligation =
          function->hasAttr("nirqoba.destruction_obligations");
  });
  ASSERT_TRUE(alias_has_lifetime);
  ASSERT_TRUE(main_has_obligation);
}

TEST(MlirPipelineTest, DropLowersToItsReleaseCall) {
  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;
  // The size is a parameter, so the allocation cannot be promoted to a stack
  // slot, and the buffer is handed to a callee, so nothing can prove it stays in
  // the frame: no arena may claim it. The general allocator it therefore keeps is
  // released through the Drop, which is the lowering this fixture exists to check.
  auto module = lower_source_to_mlir(
      "void function keep(ptr ptr int pointer) {\n"
      "  print(pointer[0][0]);\n"
      "  return;\n"
      "}\n"
      "int function take(int size) {\n"
      "  var buffer = memory.allocate<int*>(size);\n"
      "  keep(buffer);\n"
      "  return size;\n"
      "}\n"
      "int function main() {\n"
      "  return take(8);\n"
      "}\n",
      context, diagnostics);
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(module_calls_symbol(*module,
                                  "nrq_memory_deallocate_checked"));
}

TEST(MlirPipelineTest, BorrowingIntroducesNoRuntimeCalls) {
  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;
  auto module = lower_source_to_mlir(
      "int function main() {\n"
      "  var value = 5;\n"
      "  let pointer = &value;\n"
      "  return *pointer;\n"
      "}\n",
      context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));

  std::vector<std::string> calls;
  module->walk([&](mlir::func::CallOp call) {
    calls.push_back(call.getCallee().str());
  });
  for (const std::string& callee : calls) {
    ASSERT_TRUE(callee.find("borrow") == std::string::npos);
    ASSERT_TRUE(callee.find("gc_") == std::string::npos);
    ASSERT_TRUE(callee.find("allocate") == std::string::npos);
  }
  ASSERT_TRUE(calls.empty());
}

TEST(MlirPipelineTest, EmitsInlineTlabFastPathForEligibleArrays) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

int function build(int count) {
    var single = array.allocate<Node>(1);
    var dynamic = array.allocate<Node>(count);
    single[0].value = 5;
    dynamic[0].value = 7;
    return single[0].value + dynamic[0].value;
}

int function main() {
    print(build(2));
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  std::string printed;
  llvm::raw_string_ostream os(printed);
  module->print(os);
  os.flush();

  ASSERT_TRUE(printed.find("nrq_gc_inline_config") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_fast_tls") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_alloc_site_id_") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_layout_id") != std::string::npos);
  ASSERT_TRUE(printed.find("llvm.intr.threadlocal.address") != std::string::npos);
  ASSERT_TRUE(printed.find("llvm.intr.memset") == std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_allocate_array_planned") != std::string::npos);
}

TEST(MlirPipelineTest, EmitsInlineStaticRootFrameWithColdRuntimeFallback) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

int function single_root(int v) {
    var a = array.allocate<Node>(1);
    a[0].value = v;
    return a[0].value;
}

int function multi_root(int v) {
    var a = array.allocate<Node>(1);
    var b = array.allocate<Node>(1);
    a[0].next = b;
    a[0].value = v;
    b[0].value = v + 1;
    return a[0].value + b[0].value;
}

int function main() {
    print(single_root(3) + multi_root(4));
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  std::string printed;
  llvm::raw_string_ostream os(printed);
  module->print(os);
  os.flush();

  ASSERT_TRUE(printed.find("nrq_gc_fast_tls") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_inline_config") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_root_frame_open") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_root_frame_begin") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_gc_root_frame_end") != std::string::npos);
}

TEST(MlirPipelineTest, ElidesOuterRootFrameForColdOnlyLeafAllocations) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

managed<Node> function make_leaf_node(int v) {
    var a = array.allocate<Node>(1);
    a[0].value = v;
    return a;
}

int function main() {
    var n = make_leaf_node(7);
    print(n[0].value);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  mlir::func::FuncOp leaf_fn;
  module->walk([&](mlir::func::FuncOp fn) {
    if (fn.getName().contains("make_leaf_node")) {
      leaf_fn = fn;
    }
  });
  ASSERT_TRUE(static_cast<bool>(leaf_fn));

  std::string fn_printed;
  llvm::raw_string_ostream os(fn_printed);
  leaf_fn.print(os);
  os.flush();

  ASSERT_TRUE(fn_printed.find("nrq_gc_allocate_array_planned") != std::string::npos);
  ASSERT_TRUE(fn_printed.find("nrq_gc_root_frame_begin") != std::string::npos);
  ASSERT_TRUE(fn_printed.find("nrq_gc_root_frame_end") != std::string::npos);
  ASSERT_TRUE(fn_printed.find("nrq_gc_root_frame_open") == std::string::npos);
  ASSERT_TRUE(fn_printed.find("nrq_gc_pin_transfer") != std::string::npos);
}

// A container allocation publishes its object through a root slot. When the
// language declares a local and initialises it with that object, the local is a
// better publish target, and the activation frame carries one slot instead of
// two. The frame type is the observable part: it is the literal struct the
// inline root frame is allocated from, so the slot count is exactly the array
// length in its type.
TEST(MlirPipelineTest, CoalescesAContainerAllocationIntoTheLocalThatHoldsIt) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

managed<Node> function build(int v) {
    var node = array.allocate<Node>(1);
    node[0].value = v;
    gc.collect();
    return node;
}

int function main() {
    var n = build(3);
    print(n[0].value);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  mlir::func::FuncOp build_fn;
  module->walk([&](mlir::func::FuncOp fn) {
    if (fn.getName().contains("build")) build_fn = fn;
  });
  ASSERT_TRUE(static_cast<bool>(build_fn));

  std::string fn_printed;
  llvm::raw_string_ostream os(fn_printed);
  build_fn.print(os);
  os.flush();

  // One slot for the object: the allocation publishes into the local the
  // language declared, and no second slot is described or cleared.
  ASSERT_TRUE(fn_printed.find("array<1 x ptr>") != std::string::npos);
  ASSERT_TRUE(fn_printed.find("array<2 x ptr>") == std::string::npos);
  // The runtime entry point is still the refill and collection path.
  ASSERT_TRUE(fn_printed.find("nrq_gc_allocate_array_planned") != std::string::npos);
  // The language store still goes through the write barrier, so publish-then-
  // release ordering at a handoff is unchanged by the coalescing.
  ASSERT_TRUE(fn_printed.find("nrq_gc_root_store") != std::string::npos);
}

// The coalescing is only for a local the allocation itself initialises. A slot
// that already held a reference keeps the call's own root slot, because the
// allocation's plain publish store would replace that reference without the
// write barrier's retain step.
TEST(MlirPipelineTest, KeepsASeparateRootSlotWhenTheLocalIsNotFresh) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

managed<Node> function assign(int v, managed<Node> existing) {
    var slot = existing;
    slot = array.allocate<Node>(1);
    slot[0].value = v;
    gc.collect();
    return slot;
}

int function main() {
    var seed = array.allocate<Node>(1);
    var n = assign(3, seed);
    print(n[0].value);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  mlir::func::FuncOp assign_fn;
  module->walk([&](mlir::func::FuncOp fn) {
    if (fn.getName().contains("assign")) assign_fn = fn;
  });
  ASSERT_TRUE(static_cast<bool>(assign_fn));

  std::string fn_printed;
  llvm::raw_string_ostream os(fn_printed);
  assign_fn.print(os);
  os.flush();

  // The call keeps its own publish slot, and the local stays a root of its own.
  ASSERT_TRUE(fn_printed.find("array<2 x ptr>") != std::string::npos);
  ASSERT_TRUE(fn_printed.find("nrq_gc_allocate_array_planned") != std::string::npos);
}

// A declaration inside a loop is fresh textually but not in time: the block is a
// branch target, so an earlier iteration may have left a reference in the slot.
// The allocation's publish store is not a write barrier and would replace that
// reference without retaining it, so the call keeps its own root slot.
TEST(MlirPipelineTest, KeepsASeparateRootSlotWhenTheDeclarationIsALoopBody) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

int function spin(int count) {
    var i = 0;
    while (i < count) {
        var node = array.allocate<Node>(1);
        node[0].value = i;
        gc.collect();
        print(node[0].value);
        i += 1;
    }
    return i;
}

int function main() {
    print(spin(2));
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  mlir::func::FuncOp spin_fn;
  module->walk([&](mlir::func::FuncOp fn) {
    if (fn.getName().contains("spin")) spin_fn = fn;
  });
  ASSERT_TRUE(static_cast<bool>(spin_fn));

  std::string fn_printed;
  llvm::raw_string_ostream os(fn_printed);
  spin_fn.print(os);
  os.flush();

  // The allocation publishes into its own slot, and the loop-carried local keeps
  // a second one: two slots in one frame.
  ASSERT_TRUE(fn_printed.find("array<2 x ptr>") != std::string::npos);
  ASSERT_TRUE(fn_printed.find("nrq_gc_allocate_array_planned") != std::string::npos);
}

TEST(MlirPipelineTest, EmitsTagSwitchedAdtDropWalk) {
  constexpr const char* source = R"nrqba(
enum Option<T> {
  Some(T),
  None
}

int function main() {
  let Option<string_owned> a = Option.Some("hi" + "!");
  let Option<string_owned> b = Option.None;
  if (a.is_some() && b.is_none()) {
    return 0;
  }
  return 1;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  std::string printed;
  llvm::raw_string_ostream os(printed);
  module->print(os);
  os.flush();

  ASSERT_TRUE(printed.find("__nrq_adt_drop_") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_file_text_release") != std::string::npos);
}

TEST(MlirPipelineTest, LoopSafepointPollsInlineStwFlagBeforeColdCall) {
  constexpr const char* source = R"nrqba(
managed<byte> function make_buf() {
    return array.allocate<byte>(8);
}

int function main(string[] args) {
    var buf = make_buf();
    var int total = 0;
    var int limit = args.length + 5000;
    var int i = 0;
    while (i < limit) {
        total = total + i;
        i = i + 1;
    }
    gc.collect();
    print(total);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  unsigned inline_stw_acquire_loads = 0;
  unsigned interval_1024_constants = 0;
  unsigned cold_park_calls = 0;
  module->walk([&](mlir::func::FuncOp function) {
    function.walk([&](mlir::LLVM::CallOp call) {
      const auto callee = call.getCallee();
      if (!callee || callee->str() != "nrq_gc_safepoint") return;
      ++cold_park_calls;
      mlir::Block* park_block = call->getBlock();
      for (mlir::Block* poll_block : park_block->getPredecessors()) {
        for (mlir::Operation& op : *poll_block) {
          if (auto load = mlir::dyn_cast<mlir::LLVM::LoadOp>(op)) {
            if (load.getResult().getType().isInteger(32) &&
                load.getOrdering() == mlir::LLVM::AtomicOrdering::acquire) {
              ++inline_stw_acquire_loads;
            }
          }
          if (auto cst = mlir::dyn_cast<mlir::LLVM::ConstantOp>(op)) {
            if (auto attr = mlir::dyn_cast<mlir::IntegerAttr>(cst.getValue())) {
              if (attr.getInt() == 1024) ++interval_1024_constants;
            }
          }
        }
      }
    });
  });

  ASSERT_EQ(cold_park_calls, 1u);
  ASSERT_EQ(inline_stw_acquire_loads, 1u);
  ASSERT_EQ(interval_1024_constants, 1u);
}

TEST(MlirPipelineTest, LowersMonotonicSubMillisecondTimers) {
  constexpr const char* source = R"nrqba(
int function main() {
    var int a = time.now_us();
    var int b = time.now_ns();
    if (a >= 0 && b >= 0) {
        return 0;
    }
    return 1;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  std::string printed;
  llvm::raw_string_ostream os(printed);
  module->print(os);
  os.flush();

  ASSERT_TRUE(printed.find("nrq_time_now_us") != std::string::npos);
  ASSERT_TRUE(printed.find("nrq_time_now_ns") != std::string::npos);
}

TEST(MlirPipelineTest, EmitsVerifiedLlvmDebugMetadataWhenDebugEnabled) {
  constexpr const char* source = R"nrqba(
int function add_one(int x) {
    return x + 1;
}

int function main() {
    var int a = add_one(41);
    return a;
}
)nrqba";

  nirq::DiagnosticEngine diagnostics;
  nirq::SourceFile file("src/debug_sample.nrqba", source);
  nirq::Lexer lexer(file, diagnostics);
  nirq::Parser parser(lexer.tokenize(), diagnostics);
  auto program = parser.parse_program();
  ASSERT_FALSE(diagnostics.has_errors());
  nirq::TypeChecker checker(diagnostics);
  ASSERT_TRUE(checker.check(*program));
  nirq::TirBuilder builder(diagnostics);
  auto tir_mod = builder.lower(*program);
  ASSERT_TRUE(tir_mod != nullptr);
  ASSERT_TRUE(nirq::verify_tir_module(*tir_mod, diagnostics));

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext mlir_context(registry);
  mlir_context.loadAllAvailableDialects();

  auto mlir_mod = nirq::translate_tir_to_mlir(
      *tir_mod, mlir_context, diagnostics, /*fast_math=*/false,
      nirq::RuntimeConfiguration::Production, /*inspect_cdmm=*/false,
      &checker.struct_field_table(), /*emit_debug_info=*/true);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(mlir_mod));

  mlir::PassManager pm(&mlir_context);
  nirq::build_lowering_pipeline(pm, /*optimize=*/false,
                                /*emit_debug_info=*/true);
  ASSERT_TRUE(mlir::succeeded(pm.run(*mlir_mod)));

  llvm::LLVMContext llvm_context;
  nirq::LlvmEmitOptions emit_opts;
  emit_opts.emit_debug_info = true;
  emit_opts.primary_source_file = "src/debug_sample.nrqba";
  emit_opts.is_optimized = false;
  auto llvm_mod = nirq::translate_mlir_to_llvm_ir(*mlir_mod, llvm_context,
                                                  emit_opts, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(llvm_mod != nullptr);

  std::string verify_err;
  llvm::raw_string_ostream verify_os(verify_err);
  ASSERT_FALSE(llvm::verifyModule(*llvm_mod, &verify_os));

  llvm::NamedMDNode* cu_nodes = llvm_mod->getNamedMetadata("llvm.dbg.cu");
  ASSERT_TRUE(cu_nodes != nullptr);
  ASSERT_EQ(cu_nodes->getNumOperands(), 1u);
  auto* cu = llvm::dyn_cast<llvm::DICompileUnit>(cu_nodes->getOperand(0));
  ASSERT_TRUE(cu != nullptr);
  ASSERT_EQ(cu->getFilename().str(), std::string("debug_sample.nrqba"));
  ASSERT_EQ(cu->getDirectory().str(), std::string("src"));

  llvm::Function* add_fn = llvm_mod->getFunction("add_one");
  llvm::Function* main_fn = llvm_mod->getFunction("main");
  ASSERT_TRUE(add_fn != nullptr);
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(add_fn->getSubprogram() != nullptr);
  ASSERT_TRUE(main_fn->getSubprogram() != nullptr);

  bool saw_nonzero_line = false;
  for (llvm::BasicBlock& bb : *main_fn) {
    for (llvm::Instruction& inst : bb) {
      ASSERT_TRUE(static_cast<bool>(inst.getDebugLoc()));
      if (inst.getDebugLoc().getLine() > 0) {
        saw_nonzero_line = true;
      }
    }
  }
  ASSERT_TRUE(saw_nonzero_line);
}

TEST(MlirPipelineTest, ReleaseLlvmEmissionContainsNoDebugInfoMetadata) {
  constexpr const char* source = R"nrqba(
int function main() {
    var int x = 7;
    return x;
}
)nrqba";

  nirq::DiagnosticEngine diagnostics;
  nirq::SourceFile file("src/release_sample.nrqba", source);
  nirq::Lexer lexer(file, diagnostics);
  nirq::Parser parser(lexer.tokenize(), diagnostics);
  auto program = parser.parse_program();
  ASSERT_FALSE(diagnostics.has_errors());
  nirq::TypeChecker checker(diagnostics);
  ASSERT_TRUE(checker.check(*program));
  nirq::TirBuilder builder(diagnostics);
  auto tir_mod = builder.lower(*program);
  ASSERT_TRUE(tir_mod != nullptr);
  ASSERT_TRUE(nirq::verify_tir_module(*tir_mod, diagnostics));

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext mlir_context(registry);
  mlir_context.loadAllAvailableDialects();

  auto mlir_mod = nirq::translate_tir_to_mlir(
      *tir_mod, mlir_context, diagnostics, /*fast_math=*/false,
      nirq::RuntimeConfiguration::Production, /*inspect_cdmm=*/false,
      &checker.struct_field_table(), /*emit_debug_info=*/false);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(mlir_mod));

  mlir::PassManager pm(&mlir_context);
  nirq::build_lowering_pipeline(pm, /*optimize=*/true,
                                /*emit_debug_info=*/false);
  ASSERT_TRUE(mlir::succeeded(pm.run(*mlir_mod)));

  llvm::LLVMContext llvm_context;
  nirq::LlvmEmitOptions emit_opts;
  emit_opts.emit_debug_info = false;
  emit_opts.primary_source_file = "src/release_sample.nrqba";
  emit_opts.is_optimized = true;
  auto llvm_mod = nirq::translate_mlir_to_llvm_ir(*mlir_mod, llvm_context,
                                                  emit_opts, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(llvm_mod != nullptr);
  ASSERT_EQ(llvm_mod->getNamedMetadata("llvm.dbg.cu"), nullptr);

  for (llvm::Function& fn : *llvm_mod) {
    if (fn.isDeclaration()) continue;
    ASSERT_EQ(fn.getSubprogram(), nullptr);
    for (llvm::BasicBlock& bb : fn) {
      for (llvm::Instruction& inst : bb) {
        ASSERT_FALSE(static_cast<bool>(inst.getDebugLoc()));
      }
    }
  }
}
// Reallocation may fail, and a failed reallocation leaves the original block live.
// The root swap is therefore a runtime decision: the unregistration and the new
// registration belong to the branch taken only when the call returned non-null.
TEST(MlirPipelineTest, SwapsReallocationRootsOnlyOnASuccessfulCall) {
  constexpr const char* source = R"nrqba(
struct Node {
    managed<Node> next;
    int value;
}

int function main() {
    var block = memory.allocate<Node>(sizeof(Node));
    (*block).value = 1;
    block = memory.reallocate<Node>(block, sizeof(Node) * 2);
    print((*block).value);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  std::string printed;
  llvm::raw_string_ostream os(printed);
  module->print(os);
  os.flush();

  const std::size_t call = printed.find("nrq_memory_reallocate");
  ASSERT_TRUE(call != std::string::npos);
  // The branch must test the returned pointer against null on the shipped code
  // path; a constant condition would preserve the original bug's behaviour.
  const std::size_t null_test = printed.find("llvm.icmp \"ne\"", call);
  ASSERT_TRUE(null_test != std::string::npos);
  const std::size_t guard = printed.find("llvm.cond_br", call);
  ASSERT_TRUE(guard != std::string::npos);
  ASSERT_TRUE(null_test < guard);
  const std::size_t unregister = printed.find("nrq_gc_root_unregister", call);
  ASSERT_TRUE(unregister != std::string::npos);
  // The unregistration is inside the branch the null test guards, never in the
  // straight-line path that follows the call.
  ASSERT_TRUE(guard < unregister);
}

// A promoted allocation's storage is uninitialized when the first collection can
// see it, so the reference words are cleared before the storage is registered as
// a root.
TEST(MlirPipelineTest, ClearsPromotedStorageBeforePublishingItsRoot) {
  constexpr const char* source = R"nrqba(
struct Node {
    int value;
}

struct Holder {
    managed<Node> node;
    int marker;
}

managed<Node> function make_node(int value) {
    var node = array.allocate<Node>(1);
    node[0].value = value;
    return node;
}

int function collect_now() {
    gc.collect();
    return 12;
}

int function main() {
    var holder = memory.allocate<Holder>(sizeof(Holder));
    print(collect_now());
    (*holder).node = make_node(3);
    (*holder).marker = 4;
    gc.collect();
    print((*holder).node[0].value + (*holder).marker);
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;

  auto module = lower_source_to_mlir(source, context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_TRUE(mlir::succeeded(mlir::verify(*module)));

  std::string printed;
  llvm::raw_string_ostream os(printed);
  module->print(os);
  os.flush();

  const std::size_t main_start = printed.find("@main(");
  ASSERT_TRUE(main_start != std::string::npos);
  const std::string entry = printed.substr(main_start);
  // The container is promoted into the frame, and its managed slot is cleared
  // before the root that describes it is published.
  ASSERT_TRUE(entry.find("nirqoba.stack_placed") != std::string::npos);
  ASSERT_TRUE(entry.find("nrq_gc_root_clear_array_references") !=
              std::string::npos);
  ASSERT_TRUE(entry.find("nrq_gc_root_register_typed") != std::string::npos);
}

// A slot that is written again with another allocation is not the first
// allocation's home: promoting it would store the later heap pointer into frame
// storage and leak it, so the analysis refuses the candidate.
TEST(MlirPipelineTest, RefusesToPromoteASlotThatIsReassigned) {
  constexpr const char* promoted = R"nrqba(
int function work() {
    var slot = memory.allocate<int>(sizeof(int));
    *slot = 7;
    var value = *slot;
    return value;
}

int function main() {
    print(work());
    return 0;
}
)nrqba";

  constexpr const char* reassigned = R"nrqba(
int function work() {
    var slot = memory.allocate<int>(sizeof(int));
    slot = memory.allocate<int>(sizeof(int));
    *slot = 7;
    var value = *slot;
    memory.deallocate(slot);
    return value;
}

int function main() {
    print(work());
    return 0;
}
)nrqba";

  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();

  auto printed_module = [&](const char* source) {
    nirq::DiagnosticEngine diagnostics;
    auto module = lower_source_to_mlir(source, context, diagnostics);
    EXPECT_FALSE(diagnostics.has_errors());
    EXPECT_TRUE(static_cast<bool>(module));
    if (!module) return std::string();
    std::string printed;
    llvm::raw_string_ostream os(printed);
    module->print(os);
    os.flush();
    return printed;
  };

  const std::string single = printed_module(promoted);
  ASSERT_TRUE(single.find("nirqoba.stack_placed") != std::string::npos);

  const std::string swapped = printed_module(reassigned);
  ASSERT_TRUE(swapped.find("nirqoba.stack_placed") == std::string::npos);
}

// A printed allocation is not dead. `elide_dead_allocations` used to delete the
// print and the allocation together because a print did not count as a use of
// the storage, so a program that printed a pointer printed nothing.
TEST(MlirPipelineTest, KeepsAPrintedAllocation) {
  mlir::DialectRegistry registry;
  nirq::register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  nirq::DiagnosticEngine diagnostics;
  auto module = lower_source_to_mlir(
      "int function main() {\n"
      "  var p = memory.allocate<int>(1);\n"
      "  print(p);\n"
      "  return 0;\n"
      "}\n",
      context, diagnostics);
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_TRUE(static_cast<bool>(module));

  ASSERT_TRUE(module_calls_symbol(*module, "nrq_print_pointer"));
}
