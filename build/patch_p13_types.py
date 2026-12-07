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

patch('compiler/include/nirqoba/Common/Type.h', [
("""  // Typed handle to a scheduled coroutine task (`Task<T>`). Represented at
  // runtime as an opaque pointer to a reference-counted scheduler Task.
  Task,
};""",
"""  // Typed handle to a scheduled coroutine task (`Task<T>`). Represented at
  // runtime as an opaque pointer to a reference-counted scheduler Task.
  Task,
  // A typed message queue (`Channel<T>`) and its one-way sibling (`Stream<T>`),
  // plus the coroutine-safe mutex. All three are opaque runtime handles: one
  // pointer wide, never owning the messages they carry, and never printable.
  Channel,
  Stream,
  AsyncMutex,
};"""),

("""  static Type task_type(Type element_type);
""",
"""  static Type task_type(Type element_type);
  static Type channel_type(Type element_type);
  static Type stream_type(Type element_type);
  static Type async_mutex_type();
"""),

("""      case TypeKind::Task:
        return 8;""",
"""      case TypeKind::Task:
      case TypeKind::Channel:
      case TypeKind::Stream:
      case TypeKind::AsyncMutex:
        return 8;"""),

("""  bool is_task() const { return kind_ == TypeKind::Task; }
""",
"""  bool is_task() const { return kind_ == TypeKind::Task; }
  bool is_channel() const { return kind_ == TypeKind::Channel; }
  bool is_stream() const { return kind_ == TypeKind::Stream; }
  bool is_async_mutex() const { return kind_ == TypeKind::AsyncMutex; }
  // The type of one message in a channel or stream, or an invalid type for
  // anything else.
  Type message_type() const {
    return (is_channel() || is_stream()) ? element_type() : Type::error();
  }
  // True for the element types a message can carry. A message travels as its
  // 64-bit representation, so the payload has to fit in one word and must not
  // own storage the queue would then have to release.
  static bool is_message_element(const Type& type) {
    return type.is_integer() || type.is_bool() || type.is_float() ||
           type.is_pointer();
  }
"""),
])

patch('compiler/lib/Common/Type.cpp', [
("""Type Type::owned_array_type(Type element_type) {""",
"""Type Type::channel_type(Type element_type) {
  Type t(TypeKind::Channel);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::stream_type(Type element_type) {
  Type t(TypeKind::Stream);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::async_mutex_type() { return Type(TypeKind::AsyncMutex); }

Type Type::owned_array_type(Type element_type) {"""),

("""    case TypeKind::Task:
      return "Task<" + element_type().to_string() + ">";""",
"""    case TypeKind::Task:
      return "Task<" + element_type().to_string() + ">";
    case TypeKind::Channel:
      return "Channel<" + element_type().to_string() + ">";
    case TypeKind::Stream:
      return "Stream<" + element_type().to_string() + ">";
    case TypeKind::AsyncMutex:
      return "Mutex";"""),

("""    case TypeKind::Task:
      return "TK_" + element_type().mangle();""",
"""    case TypeKind::Task:
      return "TK_" + element_type().mangle();
    case TypeKind::Channel:
      return "CH_" + element_type().mangle();
    case TypeKind::Stream:
      return "ST_" + element_type().mangle();
    case TypeKind::AsyncMutex:
      return "AM";"""),

("""    case TypeKind::Task:
      return lhs.element_type() == rhs.element_type();""",
"""    case TypeKind::Task:
    case TypeKind::Channel:
    case TypeKind::Stream:
      return lhs.element_type() == rhs.element_type();"""),
])

patch('compiler/lib/Lowering/TirToMlir.cpp', [
("""  if (type.is_pointer() || type.is_managed_pointer() || type.is_task())""",
"""  if (type.is_pointer() || type.is_managed_pointer() || type.is_task() ||
      type.is_channel() || type.is_stream() || type.is_async_mutex())"""),
])

patch('compiler/lib/Frontend/Parser.cpp', [
("""  } else if (check(TokenKind::Identifier) && peek().text == "Task" &&
             peek(1).kind == TokenKind::Less) {""",
"""  } else if (check(TokenKind::Identifier) && peek().text == "Channel" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the channel message type");
    base_type = Type::channel_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "Stream" &&
             peek(1).kind == TokenKind::Less) {
    advance();
    advance();
    Type element_type = parse_type_annotation();
    expect(TokenKind::Greater, "after the stream element type");
    base_type = Type::stream_type(element_type);
  } else if (check(TokenKind::Identifier) && peek().text == "Task" &&
             peek(1).kind == TokenKind::Less) {"""),

("""      else if (bare == "Task") base_type = Type::task_type(argument);""",
"""      else if (bare == "Task") base_type = Type::task_type(argument);
      else if (bare == "Channel") base_type = Type::channel_type(argument);
      else if (bare == "Stream") base_type = Type::stream_type(argument);"""),

("""    } else {
      base_type = Type::struct_type(name);
    }""",
"""    } else if (name == "Mutex") {
      // The coroutine-safe lock is a runtime handle with no fields to resolve,
      // so its spelling is a keyword rather than a struct reference.
      base_type = Type::async_mutex_type();
    } else {
      base_type = Type::struct_type(name);
    }"""),
])

patch('compiler/lib/Sema/TypeChecker.cpp', [
("""  if (type.is_task())
    return Type::task_type(resolve_aggregate_type(type.element_type(), active));""",
"""  if (type.is_task())
    return Type::task_type(resolve_aggregate_type(type.element_type(), active));
  if (type.is_channel())
    return Type::channel_type(resolve_aggregate_type(type.element_type(), active));
  if (type.is_stream())
    return Type::stream_type(resolve_aggregate_type(type.element_type(), active));
  if (type.is_async_mutex()) return Type::async_mutex_type();"""),
])
