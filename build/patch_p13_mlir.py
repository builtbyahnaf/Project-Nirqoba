import sys

def patch(path, pairs):
    with open(path, 'rb') as f:
        data = f.read().decode('utf-8')
    crlf = '\r\n' in data
    text = data.replace('\r\n', '\n')
    for old, new in pairs:
        n = text.count(old)
        if n != 1:
            print('ANCHOR COUNT %d in %s:\n%s' % (n, path, old[:300]))
            sys.exit(1)
        text = text.replace(old, new)
    if crlf:
        text = text.replace('\n', '\r\n')
    with open(path, 'wb') as f:
        f.write(text.encode('utf-8'))
    print('patched', path, 'crlf=%s' % crlf)

ANCHOR = """        if (op.callee == "task.__release_raw" && args.size() == 1) {"""

BLOCK = """        // Channels, streams and the coroutine-safe synchronization handles.
        //
        // A message travels as one 64-bit word: the send side packs the payload
        // here, and the receive side writes the same width back through the
        // address of the awaiting coroutine's local. A handle is an opaque
        // pointer, so these calls need no ownership bookkeeping of their own.
        const bool async_handle_call =
            !op.arguments.empty() &&
            (op.arguments[0].type.is_async_mutex() ||
             op.arguments[0].type.is_async_semaphore());
        if (op.callee == "channel.create" || op.callee == "stream.create") {
          auto create_fn = ensure_runtime_fn(
              module_, builder_,
              op.callee == "channel.create" ? "nrq_channel_create"
                                            : "nrq_stream_create",
              llvm_ptr_type(ctx_), {builder_.getI64Type()});
          mlir::Value handle =
              builder_.create<mlir::LLVM::CallOp>(loc, create_fn,
                                                 mlir::ValueRange{args[0]})
                  .getResult();
          if (op.result.is_valid()) set(op.result, handle);
          return true;
        }
        if (op.callee == "channel.send" || op.callee == "stream.push") {
          auto send_fn = ensure_runtime_fn(
              module_, builder_,
              op.callee == "channel.send" ? "nrq_channel_send" : "nrq_stream_push",
              llvm_ptr_type(ctx_),
              {llvm_ptr_type(ctx_), builder_.getI64Type()});
          mlir::Value bits = pack_to_i64(args[1], op.arguments[1].type);
          mlir::Value token =
              builder_.create<mlir::LLVM::CallOp>(loc, send_fn,
                                                 mlir::ValueRange{args[0], bits})
                  .getResult();
          if (op.result.is_valid()) set(op.result, token);
          return true;
        }
        if (op.callee == "channel.receive" || op.callee == "channel.try_receive" ||
            op.callee == "stream.take") {
          const bool async_form = op.callee != "channel.try_receive" &&
                                  op.callee != "stream.take";
          const bool stream_form = op.callee == "stream.take";
          const char* symbol = op.callee == "channel.receive"
                                   ? "nrq_channel_receive"
                                   : (op.callee == "channel.try_receive"
                                          ? "nrq_channel_try_receive"
                                          : "nrq_stream_take");
          // The slot's width decides how many bytes of the message are written
          // back: a bool or a char takes one and an int takes all eight.
          std::uint32_t slot_size = 8;
          if (op.arguments[1].type.is_pointer()) {
            const std::uint32_t declared =
                op.arguments[1].type.element_type().byte_size();
            if (declared != 0) slot_size = declared;
          }
          mlir::Value size_const =
              builder_.create<mlir::LLVM::ConstantOp>(
                  loc, builder_.getI64Type(),
                  builder_.getI64IntegerAttr(static_cast<int64_t>(slot_size)))
                  .getResult();
          auto receive_fn = ensure_runtime_fn(
              module_, builder_, symbol,
              async_form && !stream_form ? llvm_ptr_type(ctx_)
                                         : builder_.getI32Type(),
              {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_), builder_.getI64Type()});
          mlir::Value rc =
              builder_.create<mlir::LLVM::CallOp>(
                  loc, receive_fn,
                  mlir::ValueRange{args[0], args[1], size_const})
                  .getResult();
          if (op.result.is_valid())
            set(op.result, adapt_runtime_result(rc, op.result.type, loc));
          return true;
        }
        if (op.callee == "stream.ready") {
          auto ready_fn = ensure_runtime_fn(module_, builder_, "nrq_stream_ready",
                                            llvm_ptr_type(ctx_),
                                            {llvm_ptr_type(ctx_)});
          mlir::Value token =
              builder_.create<mlir::LLVM::CallOp>(loc, ready_fn,
                                                 mlir::ValueRange{args[0]})
                  .getResult();
          if (op.result.is_valid()) set(op.result, token);
          return true;
        }
        if (op.callee == "channel.close" || op.callee == "channel.release" ||
            op.callee == "stream.close" || op.callee == "stream.release") {
          const char* symbol = op.callee == "channel.close" ? "nrq_channel_close"
                               : op.callee == "channel.release"
                                   ? "nrq_channel_release"
                               : op.callee == "stream.close" ? "nrq_stream_close"
                                                             : "nrq_stream_release";
          auto release_fn = ensure_runtime_fn(
              module_, builder_, symbol, mlir::LLVM::LLVMVoidType::get(ctx_),
              {llvm_ptr_type(ctx_)});
          builder_.create<mlir::LLVM::CallOp>(loc, release_fn,
                                              mlir::ValueRange{args[0]});
          return true;
        }
        if (op.callee == "stream.fail") {
          auto fail_fn = ensure_runtime_fn(
              module_, builder_, "nrq_stream_fail",
              mlir::LLVM::LLVMVoidType::get(ctx_),
              {llvm_ptr_type(ctx_), builder_.getI64Type()});
          builder_.create<mlir::LLVM::CallOp>(
              loc, fail_fn, mlir::ValueRange{args[0], args[1]});
          return true;
        }
        if (op.callee == "channel.length" || op.callee == "stream.length" ||
            op.callee == "stream.error" || op.callee == "semaphore.count") {
          const char* symbol = op.callee == "channel.length"
                                   ? "nrq_channel_length"
                               : op.callee == "stream.length"
                                   ? "nrq_stream_length"
                               : op.callee == "stream.error"
                                   ? "nrq_stream_error"
                                   : "nrq_asem_count";
          auto query_fn = ensure_runtime_fn(module_, builder_, symbol,
                                            builder_.getI64Type(),
                                            {llvm_ptr_type(ctx_)});
          mlir::Value value =
              builder_.create<mlir::LLVM::CallOp>(loc, query_fn,
                                                 mlir::ValueRange{args[0]})
                  .getResult();
          if (op.result.is_valid()) set(op.result, value);
          return true;
        }
        if (op.callee == "channel.is_closed" || op.callee == "stream.is_closed") {
          auto closed_fn = ensure_runtime_fn(
              module_, builder_,
              op.callee == "channel.is_closed" ? "nrq_channel_is_closed"
                                               : "nrq_stream_is_closed",
              builder_.getI32Type(), {llvm_ptr_type(ctx_)});
          mlir::Value rc =
              builder_.create<mlir::LLVM::CallOp>(loc, closed_fn,
                                                 mlir::ValueRange{args[0]})
                  .getResult();
          if (op.result.is_valid())
            set(op.result, adapt_runtime_result(rc, op.result.type, loc));
          return true;
        }

        // The coroutine-safe mutex shares its spelling with the native lock and
        // is told apart by the handle type, which the checker already resolved.
        if (async_handle_call && op.callee.rfind("mutex.", 0) == 0) {
          const bool void_result = op.callee == "mutex.unlock" ||
                                   op.callee == "mutex.release";
          const bool task_result = op.callee == "mutex.lock";
          const char* symbol = op.callee == "mutex.lock"      ? "nrq_amutex_lock"
                               : op.callee == "mutex.try_lock" ? "nrq_amutex_try_lock"
                               : op.callee == "mutex.unlock"   ? "nrq_amutex_unlock"
                               : op.callee == "mutex.is_locked" ? "nrq_amutex_is_locked"
                                                               : "nrq_amutex_release";
          mlir::Type ret_ty = void_result
                                  ? mlir::LLVM::LLVMVoidType::get(ctx_)
                                  : (task_result ? llvm_ptr_type(ctx_)
                                                 : builder_.getI32Type());
          auto mutex_fn = ensure_runtime_fn(module_, builder_, symbol, ret_ty,
                                            {llvm_ptr_type(ctx_)});
          auto call = builder_.create<mlir::LLVM::CallOp>(
              loc, mutex_fn, mlir::ValueRange{args[0]});
          if (!void_result && op.result.is_valid())
            set(op.result, adapt_runtime_result(call.getResult(), op.result.type,
                                                loc));
          return true;
        }
        if (op.callee == "Mutex.create" || op.callee == "Semaphore.create") {
          const bool mutex_kind = op.callee == "Mutex.create";
          auto create_fn = ensure_runtime_fn(
              module_, builder_,
              mutex_kind ? "nrq_amutex_create" : "nrq_asem_create",
              llvm_ptr_type(ctx_),
              mutex_kind ? std::vector<mlir::Type>{}
                         : std::vector<mlir::Type>{builder_.getI64Type()});
          auto call = mutex_kind
                          ? builder_.create<mlir::LLVM::CallOp>(loc, create_fn,
                                                                mlir::ValueRange{})
                          : builder_.create<mlir::LLVM::CallOp>(
                                loc, create_fn, mlir::ValueRange{args[0]});
          if (op.result.is_valid()) set(op.result, call.getResult());
          return true;
        }
        if (async_handle_call && op.callee.rfind("semaphore.", 0) == 0) {
          const bool void_result = op.callee == "semaphore.release" ||
                                   op.callee == "semaphore.destroy";
          const bool task_result = op.callee == "semaphore.acquire";
          const char* symbol =
              op.callee == "semaphore.acquire"       ? "nrq_asem_acquire"
              : op.callee == "semaphore.try_acquire" ? "nrq_asem_try_acquire"
              : op.callee == "semaphore.release"     ? "nrq_asem_release"
                                                     : "nrq_asem_destroy";
          mlir::Type ret_ty = void_result
                                  ? mlir::LLVM::LLVMVoidType::get(ctx_)
                                  : (task_result ? llvm_ptr_type(ctx_)
                                                 : builder_.getI32Type());
          auto sem_fn = ensure_runtime_fn(module_, builder_, symbol, ret_ty,
                                          {llvm_ptr_type(ctx_)});
          auto call = builder_.create<mlir::LLVM::CallOp>(
              loc, sem_fn, mlir::ValueRange{args[0]});
          if (!void_result && op.result.is_valid())
            set(op.result, adapt_runtime_result(call.getResult(), op.result.type,
                                                loc));
          return true;
        }

"""

patch('compiler/lib/Lowering/TirToMlir.cpp', [
(ANCHOR, BLOCK + ANCHOR),
])
