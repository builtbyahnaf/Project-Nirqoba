"""Replay the phase 9e change as small commits, building after each one."""

import io
import os
import shutil
import subprocess
import sys

H = "compiler/include/nirqoba/TIR/LifetimeAnalysis.h"
C = "compiler/lib/TIR/LifetimeAnalysis.cpp"
L = "compiler/lib/Lowering/TirToMlir.cpp"
CODE = [H, C, L]
FINAL = "build/tmp/9e/final"


def read(path):
    s = io.open(path, encoding="utf-8", newline="").read()
    return s.replace("\r\n", "\n")


def write(path, s):
    io.open(path, "w", encoding="utf-8", newline="").write(s.replace("\n", "\r\n"))


def edit(path, old, new):
    s = read(path)
    if s.count(old) != 1:
        sys.exit("anchor %r found %d times in %s" % (old[:60], s.count(old), path))
    write(path, s.replace(old, new))


def build():
    cmd = ["cmd", "/c", os.path.join("build", "nb.bat"), "nirqoba", "nirqoba_unit_tests"]
    done = subprocess.run(cmd, capture_output=True, text=True)
    if done.returncode != 0:
        print(done.stdout[-4000:])
        print(done.stderr[-4000:])
        sys.exit("build failed")


def commit(paths, message):
    subprocess.run(["git", "add"] + paths, check=True)
    subprocess.run(["git", "commit", "-q", "-m", message], check=True)
    head = subprocess.run(["git", "log", "--oneline", "-1"], capture_output=True,
                          text=True).stdout.strip()
    print("committed:", head)


def step(title, edits, paths, message):
    print("== step:", title)
    for path, old, new in edits:
        edit(path, old, new)
    build()
    commit(paths, message)


os.makedirs(FINAL, exist_ok=True)
for path in CODE:
    shutil.copyfile(path, os.path.join(FINAL, os.path.basename(path)))

subprocess.run(["git", "checkout", "--"] + CODE, check=True)

# ---------------------------------------------------------------- 1. the plan
step(
    "plan field",
    [(H,
      "  std::unordered_map<std::string, std::unordered_set<int>> escaping_call_results;\n"
      "\n"
      "  bool promoted(const std::string& callee) const {\n"
      "    return promoted_callees.count(callee) != 0;\n"
      "  }\n",
      "  std::unordered_map<std::string, std::unordered_set<int>> escaping_call_results;\n"
      "  // Call sites that forward this activation's own arena handle down a direct\n"
      "  // recursive call instead of passing null, keyed by caller name. The handle is\n"
      "  // the one the caller was given, so the whole recursive chain fills one chunk\n"
      "  // and the outermost bounded caller releases it once.\n"
      "  std::unordered_map<std::string, std::unordered_set<int>> forwarded_call_results;\n"
      "\n"
      "  bool promoted(const std::string& callee) const {\n"
      "    return promoted_callees.count(callee) != 0;\n"
      "  }\n"
      "\n"
      "  // True when the call in `caller` (described by its result value) forwards the\n"
      "  // handle rather than passing null.\n"
      "  bool forwards(const std::string& caller, int result) const {\n"
      "    const auto found = forwarded_call_results.find(caller);\n"
      "    return found != forwarded_call_results.end() && found->second.count(result) != 0;\n"
      "  }\n")],
    [H],
    "feat(tir): publish forwarded call sites in the call-site arena plan",
)

# ------------------------------------------------------------ 2. the helper
step(
    "storage_leaves_only_through_return",
    [(C,
      "  return true;\n"
      "}\n"
      "\n"
      "}  // namespace\n",
      "  return true;\n"
      "}\n"
      "\n"
      "// True when the only way this storage leaves the frame is the return: no callee\n"
      "// receives it, the programmer wrote no release for it, and no store puts it where\n"
      "// the frame does not own it. That is the shape a direct recursive call has when\n"
      "// its result becomes the result of the function, and it is what makes forwarding\n"
      "// sound: the callee fills the storage this activation is already returning, so\n"
      "// both belong to the arena this activation was given.\n"
      "bool storage_leaves_only_through_return(\n"
      "    const Function& function, const std::unordered_set<int>& aliases) {\n"
      "  std::unordered_set<int> local_slots;\n"
      "  for (const Op& op : function.operations())\n"
      "    if (op.kind == OpKind::Alloca && op.result.is_valid())\n"
      "      local_slots.insert(op.result.id);\n"
      "\n"
      "  bool returned = false;\n"
      "  for (const Op& op : function.operations()) {\n"
      "    if (op.kind == OpKind::Return) {\n"
      "      if (op.operand.is_valid() && aliases.count(op.operand.id) != 0)\n"
      "        returned = true;\n"
      "      continue;\n"
      "    }\n"
      "    if (op.kind == OpKind::Call) {\n"
      "      // A callee may keep the pointer or free it. Either takes the storage out of\n"
      "      // the arena's control, so this is not a chain the handle may travel down.\n"
      "      for (const Value& argument : op.arguments)\n"
      "        if (argument.is_valid() && aliases.count(argument.id) != 0) return false;\n"
      "      if ((op.lhs.is_valid() && aliases.count(op.lhs.id) != 0) ||\n"
      "          (op.operand.is_valid() && aliases.count(op.operand.id) != 0))\n"
      "        return false;\n"
      "      continue;\n"
      "    }\n"
      "    if (op.kind == OpKind::Store) {\n"
      "      if (!op.operand.is_valid() || aliases.count(op.operand.id) == 0) continue;\n"
      "      // Binding it to a slot this activation owns is bookkeeping, not an escape.\n"
      "      if (!op.lhs.is_valid() || local_slots.count(op.lhs.id) == 0) return false;\n"
      "    }\n"
      "  }\n"
      "  return returned;\n"
      "}\n"
      "\n"
      "}  // namespace\n")],
    [C],
    "feat(tir): recognize storage that leaves the frame only through the return",
)

# ------------------------------------------------- 3/4. classify a self-call
step(
    "forwarding map",
    [(C,
      "  std::unordered_map<std::string, std::vector<std::pair<int, std::string>>> escaped;\n",
      "  std::unordered_map<std::string, std::vector<std::pair<int, std::string>>> escaped;\n"
      "  // Direct self-calls whose storage is this function's own returned storage. The\n"
      "  // handle that gets forwarded is this activation's, so the site only counts once\n"
      "  // promotion gives that activation a handle.\n"
      "  std::unordered_map<std::string, std::unordered_set<int>> forwarded;\n")],
    [C],
    "feat(tir): collect direct self-calls whose storage is the returned storage",
)

step(
    "self-call branch",
    [(C,
      "      // Recursion has no single caller's frame to bound, and an arena only holds\n"
      "      // plain data, so both are rejected here rather than at lowering.\n"
      "      const bool promotable =\n"
      "          !caller_chooses_allocator && op.callee != caller &&\n"
      "          op.result.type.is_pointer() &&\n"
      "          is_arena_eligible_payload(op.result.type.element_type());\n"
      "      if (!promotable) {\n",
      "      // An arena holds plain data only, so a payload with an owner, a managed\n"
      "      // reference or a destructor is rejected here rather than at lowering.\n"
      "      const bool arena_payload =\n"
      "          op.result.type.is_pointer() &&\n"
      "          is_arena_eligible_payload(op.result.type.element_type());\n"
      "      if (arena_payload && !caller_chooses_allocator && op.callee == caller) {\n"
      "        // A direct self-call. Recursion has no other caller's frame to bound it,\n"
      "        // but it does have this activation's arena: when the storage it returns is\n"
      "        // the storage this function returns, the whole chain is one allocation and\n"
      "        // the handle can travel down it instead of a null.\n"
      "        const std::unordered_set<int> aliases =\n"
      "            storage_alias_closure(*function, op.result.id);\n"
      "        if (storage_leaves_only_through_return(*function, aliases))\n"
      "          forwarded[caller].insert(op.result.id);\n"
      "        else\n"
      "          escaped[caller].emplace_back(op.result.id, op.callee);\n"
      "        // The callee still has a call site that does not bound the result, so its\n"
      "        // body keeps the null arm for whatever caller arrives without a handle.\n"
      "        state.any_escaping = true;\n"
      "        continue;\n"
      "      }\n"
      "\n"
      "      const bool promotable =\n"
      "          !caller_chooses_allocator && op.callee != caller && arena_payload;\n"
      "      if (!promotable) {\n")],
    [C],
    "feat(tir): mark a returning self-call as a forwarding site",
)

step(
    "promotion filter",
    [(C,
      "    if (!kept.empty())\n"
      "      plan.escaping_call_results.emplace(entry.first, std::move(kept));\n"
      "  }\n"
      "  return plan;\n",
      "    if (!kept.empty())\n"
      "      plan.escaping_call_results.emplace(entry.first, std::move(kept));\n"
      "  }\n"
      "  // Forwarding needs a handle to forward. A function with no bounded caller keeps\n"
      "  // the general allocator and its self-call keeps passing null.\n"
      "  for (auto& entry : forwarded)\n"
      "    if (plan.promoted_callees.count(entry.first) != 0)\n"
      "      plan.forwarded_call_results.emplace(entry.first, std::move(entry.second));\n"
      "  return plan;\n")],
    [C],
    "feat(tir): keep forwarding only for callees that gained the handle",
)

# ------------------------------------------------------- 5/6. release aliases
step(
    "aliases member",
    [(L,
      "  std::unordered_set<int> arena_param_sites_;\n"
      "  // Call sites served from this activation's arena, and the region publishing\n",
      "  std::unordered_set<int> arena_param_sites_;\n"
      "  // Every value that names the storage those sites fill. A release of one of them\n"
      "  // is only valid when the caller passed null: a real handle means the arena owns\n"
      "  // the storage and frees it wholesale.\n"
      "  std::unordered_set<int> arena_param_aliases_;\n"
      "  // Call sites served from this activation's arena, and the region publishing\n")],
    [L],
    "refactor(lowering): give the translator the aliases of its arena sites",
)

step(
    "aliases plumbing",
    [(L,
      "                     std::unordered_set<int> arena_param_sites,\n"
      "                     std::unordered_map<int, std::size_t> arena_call_regions,\n",
      "                     std::unordered_set<int> arena_param_sites,\n"
      "                     std::unordered_set<int> arena_param_aliases,\n"
      "                     std::unordered_map<int, std::size_t> arena_call_regions,\n"),
     (L,
      "        arena_param_sites_(std::move(arena_param_sites)),\n"
      "        arena_call_regions_(std::move(arena_call_regions)),\n",
      "        arena_param_sites_(std::move(arena_param_sites)),\n"
      "        arena_param_aliases_(std::move(arena_param_aliases)),\n"
      "        arena_call_regions_(std::move(arena_call_regions)),\n"),
     (L,
      "    std::unordered_set<int> arena_param_sites;\n"
      "    if (promoted_callee) {\n",
      "    std::unordered_set<int> arena_param_sites;\n"
      "    std::unordered_set<int> arena_param_aliases;\n"
      "    if (promoted_callee) {\n"),
     (L,
      "      for (const auto& entry : callee_lifetimes.sites())\n"
      "        if (entry.second.reason == tir::EscapeReason::Returned)\n"
      "          arena_param_sites.insert(entry.first);\n",
      "      for (const auto& entry : callee_lifetimes.sites())\n"
      "        if (entry.second.reason == tir::EscapeReason::Returned) {\n"
      "          arena_param_sites.insert(entry.first);\n"
      "          arena_param_aliases.insert(entry.second.aliases.begin(),\n"
      "                                     entry.second.aliases.end());\n"
      "        }\n"),
     (L,
      "        std::move(arena_param_sites), std::move(selection.arena_call_regions),\n",
      "        std::move(arena_param_sites), std::move(arena_param_aliases),\n"
      "        std::move(selection.arena_call_regions),\n")],
    [L],
    "refactor(lowering): collect the aliases of a promoted callee's returned storage",
)

# ------------------------------------------------------ 7/8. conditional release
step(
    "emit_release_unless_arena",
    [(L,
      "  // One cold failure block serves every bounds check in the function. The\n",
      "  // A promoted callee can reach a release of the storage it returns: a path that\n"
      "  // returns something else still drops the binding. The arena owns that storage\n"
      "  // only when the caller supplied a handle, so the release is emitted on the null\n"
      "  // path alone; the arena's own destroy releases the rest.\n"
      "  void emit_release_unless_arena(mlir::Value pointer, const Type& payload,\n"
      "                                 mlir::Location loc) {\n"
      "    if (caller_arena_arg_index_ < 0) return;\n"
      "    const mlir::Type ptr = llvm_ptr_type(ctx_);\n"
      "    mlir::Value coerced = pointer;\n"
      "    if (!mlir::isa<mlir::LLVM::LLVMPointerType>(coerced.getType()))\n"
      "      coerced = builder_.create<mlir::LLVM::IntToPtrOp>(loc, ptr, coerced)\n"
      "                    .getResult();\n"
      "    mlir::Value handle = func_op_.getArgument(\n"
      "        static_cast<unsigned>(caller_arena_arg_index_));\n"
      "    mlir::Value missing =\n"
      "        builder_.create<mlir::LLVM::ZeroOp>(loc, ptr).getResult();\n"
      "    mlir::Value absent = builder_.create<mlir::LLVM::ICmpOp>(\n"
      "        loc, mlir::LLVM::ICmpPredicate::eq, handle, missing).getResult();\n"
      "\n"
      "    mlir::Block* release_block = func_op_.addBlock();\n"
      "    mlir::Block* continue_block = func_op_.addBlock();\n"
      "    builder_.create<mlir::LLVM::CondBrOp>(loc, absent, release_block,\n"
      "                                          continue_block);\n"
      "\n"
      "    builder_.setInsertionPointToStart(release_block);\n"
      "    emit_gc_root_unregistration(coerced, payload, loc);\n"
      "    auto release_fn = ensure_runtime_fn(\n"
      "        module_, builder_, \"nrq_memory_deallocate_checked\",\n"
      "        mlir::LLVM::LLVMVoidType::get(ctx_), {ptr});\n"
      "    builder_.create<mlir::LLVM::CallOp>(loc, release_fn,\n"
      "                                        mlir::ValueRange{coerced});\n"
      "    builder_.create<mlir::LLVM::BrOp>(loc, continue_block);\n"
      "\n"
      "    builder_.setInsertionPointToStart(continue_block);\n"
      "  }\n"
      "\n"
      "  // One cold failure block serves every bounds check in the function. The\n")],
    [L],
    "refactor(lowering): add a release that runs only without an arena handle",
)

step(
    "release guard",
    [(L,
      "          auto fn = ensure_runtime_fn(module_, builder_, \"nrq_memory_deallocate_checked\",\n"
      "                                     mlir::LLVM::LLVMVoidType::get(ctx_),\n"
      "                                     {llvm_ptr_type(ctx_)});\n"
      "          if (!args.empty()) {\n"
      "            mlir::Value pointer = args[0];\n",
      "          auto fn = ensure_runtime_fn(module_, builder_, \"nrq_memory_deallocate_checked\",\n"
      "                                     mlir::LLVM::LLVMVoidType::get(ctx_),\n"
      "                                     {llvm_ptr_type(ctx_)});\n"
      "          if (!args.empty() && caller_arena_arg_index_ >= 0 &&\n"
      "              arena_param_aliases_.count(op.arguments[0].id) != 0) {\n"
      "            // A promoted callee's returned storage lives in the caller's arena when\n"
      "            // a handle arrived, and on the general allocator when null did. This\n"
      "            // release is on a path where the storage is not handed back, so it is\n"
      "            // valid only for the null path: the arena frees in bulk.\n"
      "            emit_release_unless_arena(args[0],\n"
      "                                      op.arguments[0].type.element_type(), loc);\n"
      "            return true;\n"
      "          }\n"
      "          if (!args.empty()) {\n"
      "            mlir::Value pointer = args[0];\n")],
    [L],
    "fix(lowering): release arena-served storage only when no handle arrived",
)

# --------------------------------------------------------------- 9. report
step(
    "report",
    [(L,
      "    const std::unordered_set<int>& escaping_call_results) {\n",
      "    const std::unordered_set<int>& escaping_call_results,\n"
      "    const std::unordered_set<int>& forwarded_call_results) {\n"),
     (L,
      "    if (escaping_call_results.count(op.result.id) == 0) continue;\n",
      "    const bool forwarded = forwarded_call_results.count(op.result.id) != 0;\n"
      "    if (!forwarded && escaping_call_results.count(op.result.id) == 0) continue;\n"),
     (L,
      "    line += \" -> gc (escaping call site, null arena handle passed to \" + op.callee +\n"
      "            \")\";\n",
      "    if (forwarded) {\n"
      "      // The chain fills this activation's arena, so the site names the handle it\n"
      "      // handed down rather than claiming the general allocator.\n"
      "      line += \" -> arena (forwarded this activation's handle to \" + op.callee +\n"
      "              \")\";\n"
      "    } else {\n"
      "      line += \" -> gc (escaping call site, null arena handle passed to \" +\n"
      "              op.callee + \")\";\n"
      "    }\n"),
     (L,
      "    if (inspect_cdmm)\n"
      "      for (std::string& line : cdmm_report(lowered_fn, stack_allocations, selection,\n"
      "                                           promoted_callee,\n"
      "                                           arena_plan.partial(tir_fn->name()),\n"
      "                                           escaping_call_results))\n",
      "    std::unordered_set<int> forwarded_call_results;\n"
      "    if (const auto sites = arena_plan.forwarded_call_results.find(tir_fn->name());\n"
      "        sites != arena_plan.forwarded_call_results.end())\n"
      "      forwarded_call_results = sites->second;\n"
      "    if (inspect_cdmm)\n"
      "      for (std::string& line : cdmm_report(lowered_fn, stack_allocations, selection,\n"
      "                                           promoted_callee,\n"
      "                                           arena_plan.partial(tir_fn->name()),\n"
      "                                           escaping_call_results,\n"
      "                                           forwarded_call_results))\n")],
    [L],
    "feat(cli): name a forwarding site in the CDMM report",
)

# -------------------------------------------------- 10/11. handle forwarding
step(
    "forwarded member",
    [(L,
      "  std::unordered_set<std::string> promoted_callees_;\n",
      "  std::unordered_set<std::string> promoted_callees_;\n"
      "  // Recursive call sites that forward this activation's own arena handle. They are\n"
      "  // the chain that fills one chunk: the outermost bounded caller created it, and\n"
      "  // each activation hands the same handle to the next.\n"
      "  std::unordered_set<int> forwarded_call_results_;\n")],
    [L],
    "refactor(lowering): give the translator the forwarded call sites",
)

step(
    "forwarded plumbing",
    [(L,
      "                     std::unordered_set<std::string> promoted_callees)\n",
      "                     std::unordered_set<std::string> promoted_callees,\n"
      "                     std::unordered_set<int> forwarded_call_results)\n"),
     (L,
      "        promoted_callees_(std::move(promoted_callees)),\n",
      "        promoted_callees_(std::move(promoted_callees)),\n"
      "        forwarded_call_results_(std::move(forwarded_call_results)),\n"),
     (L,
      "        arena_plan.promoted_callees);\n",
      "        arena_plan.promoted_callees, std::move(forwarded_call_results));\n")],
    [L],
    "refactor(lowering): carry the forwarding set into the translator",
)

step(
    "forwarding emission",
    [(L,
      "        if (promoted_callees_.count(op.callee) != 0) {\n"
      "          mlir::Value handle;\n"
      "          const auto promoted = op.result.is_valid()\n"
      "                                    ? arena_call_regions_.find(op.result.id)\n"
      "                                    : arena_call_regions_.end();\n"
      "          if (promoted != arena_call_regions_.end()) {\n",
      "        if (promoted_callees_.count(op.callee) != 0) {\n"
      "          mlir::Value handle;\n"
      "          const bool forwarded = op.result.is_valid() &&\n"
      "                                 forwarded_call_results_.count(op.result.id) != 0;\n"
      "          const auto promoted = op.result.is_valid()\n"
      "                                    ? arena_call_regions_.find(op.result.id)\n"
      "                                    : arena_call_regions_.end();\n"
      "          if (forwarded) {\n"
      "            // A direct recursive call that returns what this activation returns:\n"
      "            // hand it the handle this activation was given, so the whole chain\n"
      "            // fills one chunk and the outermost caller releases it once.\n"
      "            if (caller_arena_arg_index_ < 0) {\n"
      "              diag_.error(\"NRQ4005\", op.location,\n"
      "                          \"internal: forwarded call has no arena parameter\");\n"
      "              return false;\n"
      "            }\n"
      "            handle = func_op_.getArgument(\n"
      "                static_cast<unsigned>(caller_arena_arg_index_));\n"
      "          } else if (promoted != arena_call_regions_.end()) {\n")],
    [L],
    "feat(lowering): forward the activation's own arena handle to a self-call",
)

# --------------------------------------------------------- 12. attribute fix
step(
    "argument attributes",
    [(L,
      "        argument_attrs.push_back(attrs.getDictionary(&context));\n"
      "      }\n"
      "      func_op.setArgAttrsAttr(builder.getArrayAttr(argument_attrs));\n",
      "        argument_attrs.push_back(attrs.getDictionary(&context));\n"
      "      }\n"
      "      // The trailing arena handle is not a source parameter, so it has no facts\n"
      "      // to state, but the array still has to cover every argument of the type.\n"
      "      if (promoted_callee)\n"
      "        argument_attrs.push_back(mlir::DictionaryAttr::get(&context));\n"
      "      func_op.setArgAttrsAttr(builder.getArrayAttr(argument_attrs));\n")],
    [L],
    "fix(lowering): keep argument attributes in step with the arena parameter",
)

for path in CODE:
    if read(path) != read(os.path.join(FINAL, os.path.basename(path))):
        sys.exit("replay differs from the finished file: " + path)
print("replay matches the finished files")
