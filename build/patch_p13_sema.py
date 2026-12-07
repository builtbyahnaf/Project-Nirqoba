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
    print('patched', path)

# ---------------------------------------------------------------- Semaphore type
patch('compiler/include/nirqoba/Common/Type.h', [
("""  Channel,
  Stream,
  AsyncMutex,
};""",
"""  Channel,
  Stream,
  AsyncMutex,
  AsyncSemaphore,
};"""),
("""  static Type async_mutex_type();
""",
"""  static Type async_mutex_type();
  static Type async_semaphore_type();
"""),
("""      case TypeKind::AsyncMutex:
        return 8;""",
"""      case TypeKind::AsyncMutex:
      case TypeKind::AsyncSemaphore:
        return 8;"""),
("""  bool is_async_mutex() const { return kind_ == TypeKind::AsyncMutex; }
""",
"""  bool is_async_mutex() const { return kind_ == TypeKind::AsyncMutex; }
  bool is_async_semaphore() const { return kind_ == TypeKind::AsyncSemaphore; }
"""),
])

patch('compiler/lib/Common/Type.cpp', [
("""Type Type::async_mutex_type() { return Type(TypeKind::AsyncMutex); }""",
"""Type Type::async_mutex_type() { return Type(TypeKind::AsyncMutex); }

Type Type::async_semaphore_type() { return Type(TypeKind::AsyncSemaphore); }"""),
("""    case TypeKind::AsyncMutex:
      return "Mutex";""",
"""    case TypeKind::AsyncMutex:
      return "Mutex";
    case TypeKind::AsyncSemaphore:
      return "Semaphore";"""),
("""    case TypeKind::AsyncMutex:
      return "AM";""",
"""    case TypeKind::AsyncMutex:
      return "AM";
    case TypeKind::AsyncSemaphore:
      return "AS";"""),
])

patch('compiler/lib/Lowering/TirToMlir.cpp', [
("""      type.is_channel() || type.is_stream() || type.is_async_mutex())""",
"""      type.is_channel() || type.is_stream() || type.is_async_mutex() ||
      type.is_async_semaphore())"""),
])

patch('compiler/lib/Frontend/Parser.cpp', [
("""    } else if (name == "Mutex") {""",
"""    } else if (name == "Semaphore") {
      base_type = Type::async_semaphore_type();
    } else if (name == "Mutex") {"""),
])

# ---------------------------------------------------------------- Sema builtins
SEMA = """
  // Typed channels (`Channel<T>`), asynchronous streams (`Stream<T>`), and the
  // coroutine-safe synchronization handles. A message is one 64-bit word, so its
  // type has to be a scalar that fits in one: a type that owned storage would
  // leave the queue holding a value nobody releases.
  //
  // The asynchronous operations are typed as `Task<bool>` rather than as
  // suspending calls of their own: the runtime hands back a completion token for
  // the coroutine to await, so suspension, cancellation and scope lifetimes are
  // the ones `await` already has.
  if (call.callee() == "channel.create" || call.callee() == "stream.create") {
    const bool channel_kind = call.callee() == "channel.create";
    const std::string& name = call.callee();
    Type element;
    if (call.has_generic_argument()) {
      element = resolve_aggregate_type(call.generic_argument());
      call.set_generic_argument(element);
      if (element.is_valid() && !Type::is_message_element(element)) {
        diagnostics_.error(diag::kTypeMismatch, call.location(),
                           "'" + name + "' carries one-word messages, not '" +
                               element.to_string() + "'");
      }
    } else {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'" + name + "' needs its message type: write '" + name +
                             "<int>(capacity)'");
    }
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + name + "' takes one capacity");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return channel_kind ? Type::channel_type(element)
                          : Type::stream_type(element);
    }
    const Type capacity_type =
        check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (capacity_type.is_valid() && !capacity_type.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + name + "' capacity must be an integer: 0 is a "
                         "rendezvous, a positive value bounds the buffer and a "
                         "negative value leaves it unbounded");
    }
    return channel_kind ? Type::channel_type(element) : Type::stream_type(element);
  }
  if (call.callee() == "Mutex.create" || call.callee() == "Semaphore.create") {
    const bool mutex_kind = call.callee() == "Mutex.create";
    const size_t wanted = mutex_kind ? 0 : 1;
    if (call.arguments().size() != wanted) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes " +
                             (mutex_kind ? "no arguments" : "one permit count"));
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return mutex_kind ? Type::async_mutex_type()
                        : Type::async_semaphore_type();
    }
    if (!mutex_kind) {
      const Type permits_type =
          check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (permits_type.is_valid() && !permits_type.is_integer()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'Semaphore.create' takes an integer permit count");
      }
    }
    return mutex_kind ? Type::async_mutex_type()
                      : Type::async_semaphore_type();
  }

  // A handle argument names the queue or lock the operation acts on. Checking it
  // here means every entry below sees one resolved type.
  auto check_handle_argument = [&](size_t index, bool channel_kind,
                                   bool stream_kind, bool mutex_kind,
                                   bool semaphore_kind) -> Type {
    if (index >= call.arguments().size()) return Type::error();
    const Type handle =
        check_expression(const_cast<Expr&>(*call.arguments()[index]));
    if (!handle.is_valid()) return handle;
    const bool matches = (channel_kind && handle.is_channel()) ||
                         (stream_kind && handle.is_stream()) ||
                         (mutex_kind && handle.is_async_mutex()) ||
                         (semaphore_kind && handle.is_async_semaphore());
    if (!matches) {
      const char* expected = channel_kind   ? "Channel<T>"
                             : stream_kind  ? "Stream<T>"
                             : mutex_kind   ? "Mutex"
                                            : "Semaphore";
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                         "'" + call.callee() + "' expects a '" + expected +
                             "' handle, found '" + handle.to_string() + "'");
      return Type::error();
    }
    return handle;
  };

  // The receive side writes through the address of a local: the coroutine's
  // frame keeps that slot alive across the suspension, and the runtime writes the
  // message into it when the operation completes.
  auto check_out_slot = [&](size_t index, const Type& element) -> bool {
    if (index >= call.arguments().size()) return false;
    const Expr& argument = *call.arguments()[index];
    const Type slot_type = check_expression(const_cast<Expr&>(argument));
    if (!slot_type.is_valid()) return false;
    const bool is_address_of =
        argument.kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(argument).op() == UnaryOp::AddressOf;
    if (!is_address_of || !slot_type.is_pointer() ||
        (element.is_valid() && slot_type.element_type() != element)) {
      diagnostics_.error(
          diag::kTypeMismatch, argument.location(),
          "'" + call.callee() + "' writes through '&' of a '" +
              (element.is_valid() ? element.to_string() : "message") +
              "' local, found '" + slot_type.to_string() + "'");
      return false;
    }
    return true;
  };

  if (call.callee() == "channel.send" || call.callee() == "stream.push") {
    const bool channel_kind = call.callee() == "channel.send";
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes the handle and one message");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::task_type(Type::bool_type());
    }
    const Type handle = check_handle_argument(0, channel_kind, !channel_kind,
                                              false, false);
    const Type message =
        check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type element = handle.message_type();
    if (message.is_valid() && element.is_valid() && message != element) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'" + call.callee() + "' sends a '" +
                             element.to_string() + "', not a '" +
                             message.to_string() + "'");
    } else if (message.is_valid() &&
               !Type::is_message_element(message)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'" + call.callee() + "' carries one-word messages, not '" +
                             message.to_string() + "'");
    }
    return Type::task_type(Type::bool_type());
  }
  if (call.callee() == "channel.receive" || call.callee() == "stream.take" ||
      call.callee() == "channel.try_receive") {
    const bool async_receive = call.callee() != "channel.try_receive";
    const bool channel_kind = call.callee() != "stream.take";
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes the handle and an output slot");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return async_receive ? Type::task_type(Type::bool_type())
                           : Type::bool_type();
    }
    const Type handle =
        check_handle_argument(0, channel_kind, !channel_kind, false, false);
    check_out_slot(1, handle.message_type());
    return async_receive ? Type::task_type(Type::bool_type())
                         : Type::bool_type();
  }
  if (call.callee() == "stream.ready") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'stream.ready' takes one stream handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::task_type(Type::bool_type());
    }
    check_handle_argument(0, false, true, false, false);
    return Type::task_type(Type::bool_type());
  }
  if (call.callee() == "channel.try_send") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'channel.try_send' takes the handle and one message");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type handle = check_handle_argument(0, true, false, false, false);
    const Type message =
        check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type element = handle.message_type();
    if (message.is_valid() && element.is_valid() && message != element) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'channel.try_send' sends a '" + element.to_string() +
                             "', not a '" + message.to_string() + "'");
    }
    return Type::int_type();
  }
  if (call.callee() == "channel.close" || call.callee() == "channel.release" ||
      call.callee() == "stream.close" || call.callee() == "stream.release") {
    const bool channel_kind = call.callee().rfind("channel.", 0) == 0;
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type handle = check_handle_argument(0, channel_kind, !channel_kind,
                                              false, false);
    if (handle.is_valid() && call.callee().find("release") != std::string::npos &&
        !checking_deferred_cleanup_) {
      // Releasing hands the handle away: the binding no longer owns it, and the
      // fallback cleanup the declaration registered must not run for it.
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
      if (owner != nullptr && owner->allocation_id != 0)
        symbols_.mark_allocation_moved(owner->allocation_id);
    }
    return Type::void_type();
  }
  if (call.callee() == "stream.fail") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'stream.fail' takes the stream and one error code");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    check_handle_argument(0, false, true, false, false);
    const Type code = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (code.is_valid() && !code.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'stream.fail' takes an integer error code, not '" +
                             code.to_string() + "'");
    }
    return Type::void_type();
  }
  if (call.callee() == "channel.length" || call.callee() == "stream.length" ||
      call.callee() == "stream.error" || call.callee() == "semaphore.count") {
    const std::string& name = call.callee();
    const bool channel_kind = name.rfind("channel.", 0) == 0;
    const bool stream_kind = name.rfind("stream.", 0) == 0;
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + name + "' takes one handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    check_handle_argument(0, channel_kind, stream_kind, false, !channel_kind && !stream_kind);
    return Type::int_type();
  }
  if (call.callee() == "channel.is_closed" || call.callee() == "stream.is_closed") {
    const bool channel_kind = call.callee().rfind("channel.", 0) == 0;
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::bool_type();
    }
    check_handle_argument(0, channel_kind, !channel_kind, false, false);
    return Type::bool_type();
  }

  // The coroutine-safe mutex shares the `mutex.*` spelling with the native lock
  // and is told apart by its handle type, so this dispatch has to run before the
  // native mutex operations below.
  if (call.callee() == "mutex.lock" || call.callee() == "mutex.try_lock" ||
      call.callee() == "mutex.unlock" || call.callee() == "mutex.is_locked" ||
      call.callee() == "mutex.release") {
    Type handle;
    if (!call.arguments().empty()) {
      handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    }
    if (handle.is_async_mutex()) {
      if (call.arguments().size() != 1) {
        diagnostics_.error(diag::kPrintArity, call.location(),
                           "'" + call.callee() + "' takes one mutex");
        for (const ExprPtr& argument : call.arguments())
          check_expression(const_cast<Expr&>(*argument));
      }
      if (call.callee() == "mutex.lock") return Type::task_type(Type::bool_type());
      if (call.callee() == "mutex.try_lock" || call.callee() == "mutex.is_locked")
        return Type::bool_type();
      if (call.callee() == "mutex.release" && !checking_deferred_cleanup_) {
        const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
        const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
        if (owner != nullptr && owner->allocation_id != 0)
          symbols_.mark_allocation_moved(owner->allocation_id);
      }
      return Type::void_type();
    }
  }
  if (call.callee() == "semaphore.acquire" ||
      call.callee() == "semaphore.try_acquire" ||
      call.callee() == "semaphore.release" ||
      call.callee() == "semaphore.destroy") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one semaphore");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    check_handle_argument(0, false, false, false, true);
    if (call.callee() == "semaphore.acquire") {
      return Type::task_type(Type::bool_type());
    }
    if (call.callee() == "semaphore.try_acquire") return Type::bool_type();
    if (call.callee() == "semaphore.destroy" && !checking_deferred_cleanup_) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
      if (owner != nullptr && owner->allocation_id != 0)
        symbols_.mark_allocation_moved(owner->allocation_id);
    }
    return Type::void_type();
  }

  // `with_timeout(duration) { ... }` is a statement, not a call, so the call form
  // only exists to report a misplaced use.
  if (call.callee() == "with_timeout") {
    diagnostics_.error(
        diag::kTypeMismatch, call.location(),
        "'with_timeout' is a block: write 'with_timeout(milliseconds) { ... }'");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::void_type();
  }
"""

patch('compiler/lib/Sema/TypeChecker.cpp', [
("""    if (name == "task.__await_finish" || name == "task.__release_raw" ||
        name == "task.__set_result") {
      if (!require_arity(1)) return Type::void_type();
      check_expression(const_cast<Expr&>(*call.arguments()[0]));
      return Type::void_type();
    }
  }
""", """    if (name == "task.__await_finish" || name == "task.__release_raw" ||
        name == "task.__set_result") {
      if (!require_arity(1)) return Type::void_type();
      check_expression(const_cast<Expr&>(*call.arguments()[0]));
      return Type::void_type();
    }
""" + SEMA),

# producers of handles get their release registered automatically
("""  if (callee == "mutex.create") return "mutex.destroy";""",
"""  if (callee == "mutex.create") return "mutex.destroy";
  // A queue or lock handle owns runtime state, so its binding releases it on
  // scope exit exactly like a file handle does.
  if (callee == "channel.create") return "channel.release";
  if (callee == "stream.create") return "stream.release";
  if (callee == "Mutex.create") return "mutex.release";
  if (callee == "Semaphore.create") return "semaphore.destroy";"""),
])
