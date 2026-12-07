import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:140])
    return t.replace(old, new)


# ------------------------------------------------------------------ IR
p, t, crlf = load("compiler/include/nirqoba/TIR/IR.h")
t = sub(
    t,
    "  // Phase 16a algebraic data types:",
    """  // A static interface table. `result` is the address of an immutable global
  // array of function addresses; `callee` names that global and `release_callees`
  // holds its entries in slot order, slot 0 being the drop entry. The table is
  // built once at compile time, so a coercion is a pointer, not a construction.
  VtableRef,
  // Phase 16a algebraic data types:""",
)
save(p, t, crlf)
print("IR.h")

# ------------------------------------------------------------------ printing
p, t, crlf = load("compiler/lib/TIR/Printing.cpp")
t = sub(
    t,
    """        case tir::OpKind::FunctionRef:
          out << " @" << op.callee << " : " << op.result.type.mangle();
          break;""",
    """        case tir::OpKind::FunctionRef:
          out << " @" << op.callee << " : " << op.result.type.mangle();
          break;
        case tir::OpKind::VtableRef:
          out << " @" << op.callee << " [";
          for (size_t i = 0; i < op.release_callees.size(); ++i) {
            if (i > 0) out << ", ";
            out << op.release_callees[i];
          }
          out << "] : " << op.result.type.mangle();
          break;""",
)
save(p, t, crlf)
print("Printing.cpp")

# ------------------------------------------------------------------ MLIR
p, t, crlf = load("compiler/lib/Lowering/TirToMlir.cpp")
t = sub(
    t,
    "      case tir::OpKind::CallIndirect: {",
    """      case tir::OpKind::VtableRef: {
        // One immutable global per implementation: an array of function addresses
        // whose slot 0 is the concrete type's drop entry and whose remaining slots
        // are the interface's methods in declaration order. The coercion only takes
        // the table's address, so a loop that coerces pays no construction cost.
        const std::string& global_sym = op.callee;
        auto global = module_.lookupSymbol<mlir::LLVM::GlobalOp>(global_sym);
        if (!global) {
          // Every entry is reached through the same trampoline a first-class
          // function value uses, so a `func.func` becomes an addressable pointer.
          auto ensure_entry_trampoline = [&](const std::string& target_sym) -> bool {
            const std::string tramp_sym = "__nrq_trampoline_" + target_sym;
            if (module_.lookupSymbol<mlir::LLVM::LLVMFuncOp>(tramp_sym)) return true;
            const auto found_fn = module_functions_.find(target_sym);
            if (found_fn == module_functions_.end() || found_fn->second == nullptr) {
              diag_.error("NRQ4005", op.location,
                          "internal: unresolved interface table entry '" + target_sym + "'");
              return false;
            }
            const tir::Function& target_fn = *found_fn->second;
            mlir::Type ret_mlir;
            if (target_fn.return_type().is_void()) {
              ret_mlir = mlir::LLVM::LLVMVoidType::get(ctx_);
            } else {
              ret_mlir = tir_type_to_mlir(target_fn.return_type(), ctx_, builder_);
              if (!ret_mlir) return false;
            }
            std::vector<mlir::Type> param_mlir;
            for (const auto& p : target_fn.parameters()) {
              mlir::Type pty = tir_type_to_mlir(p.type, ctx_, builder_);
              if (!pty) return false;
              param_mlir.push_back(pty);
            }
            mlir::OpBuilder::InsertionGuard guard(builder_);
            builder_.setInsertionPointToEnd(module_.getBody());
            auto tramp_ty = mlir::LLVM::LLVMFunctionType::get(ret_mlir, param_mlir);
            auto tramp_fn = builder_.create<mlir::LLVM::LLVMFuncOp>(
                loc, tramp_sym, tramp_ty, mlir::LLVM::Linkage::Internal);
            mlir::Block* entry = new mlir::Block();
            tramp_fn.getBody().push_back(entry);
            llvm::SmallVector<mlir::Value> fwd_args;
            for (mlir::Type pty : param_mlir)
              fwd_args.push_back(entry->addArgument(pty, loc));
            builder_.setInsertionPointToStart(entry);
            if (target_fn.return_type().is_void()) {
              builder_.create<mlir::func::CallOp>(loc, target_sym, mlir::TypeRange{},
                                                   fwd_args);
              builder_.create<mlir::LLVM::ReturnOp>(loc, mlir::ValueRange{});
            } else {
              auto call_target = builder_.create<mlir::func::CallOp>(
                  loc, target_sym, mlir::TypeRange{ret_mlir}, fwd_args);
              builder_.create<mlir::LLVM::ReturnOp>(loc, call_target.getResult(0));
            }
            return true;
          };

          for (const std::string& target : op.release_callees)
            if (!ensure_entry_trampoline(target)) return false;

          auto array_type = mlir::LLVM::LLVMArrayType::get(
              llvm_ptr_type(ctx_),
              static_cast<unsigned>(op.release_callees.size()));
          {
            mlir::OpBuilder::InsertionGuard guard(builder_);
            builder_.setInsertionPointToEnd(module_.getBody());
            global = builder_.create<mlir::LLVM::GlobalOp>(
                loc, array_type, /*isConstant=*/true, mlir::LLVM::Linkage::Internal,
                global_sym, mlir::Attribute{}, /*alignment=*/8);
          }
          mlir::Region& region = global.getInitializerRegion();
          region.push_back(new mlir::Block());
          mlir::OpBuilder::InsertionGuard guard(builder_);
          builder_.setInsertionPointToStart(&region.front());
          mlir::Value table =
              builder_.create<mlir::LLVM::UndefOp>(loc, array_type).getResult();
          for (std::size_t i = 0; i < op.release_callees.size(); ++i) {
            mlir::Value address = builder_
                .create<mlir::LLVM::AddressOfOp>(
                    loc, llvm_ptr_type(ctx_),
                    "__nrq_trampoline_" + op.release_callees[i])
                .getResult();
            table = builder_
                .create<mlir::LLVM::InsertValueOp>(
                    loc, table, address,
                    builder_.getDenseI64ArrayAttr({static_cast<int64_t>(i)}))
                .getResult();
          }
          builder_.create<mlir::LLVM::ReturnOp>(loc, mlir::ValueRange{table});
        }
        mlir::Value address =
            builder_.create<mlir::LLVM::AddressOfOp>(loc, llvm_ptr_type(ctx_), global_sym)
                .getResult();
        set(op.result, address);
        return true;
      }

      case tir::OpKind::CallIndirect: {""",
)
save(p, t, crlf)
print("TirToMlir.cpp")
