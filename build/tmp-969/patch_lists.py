import pathlib

CR = chr(13)
LF = chr(10)


def read(path):
    with open(path, "r", newline="", encoding="utf-8") as handle:
        return handle.read().replace(CR + LF, LF)


def write(path, text):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


# 1. `result.ok`/`result.err` must move a struct payload out of its binding too:
# the binding is the owner and the Result becomes the new one, exactly as for an
# owned string.
path = "compiler/lib/Sema/TypeChecker.cpp"
text = read(path)
old = """    if (wanted.is_owned_string() || wanted.is_owned_pointer() ||
        wanted.is_owned_array() || wanted.is_dynamic_array() || wanted.is_soa())
      payload.set_transfers_ownership();"""
new = """    if (wanted.is_owned_string() || wanted.is_owned_pointer() ||
        wanted.is_owned_array() || wanted.is_dynamic_array() ||
        wanted.is_soa() || wanted.is_struct())
      payload.set_transfers_ownership();"""
if old not in text:
    raise SystemExit("result transfer marker missing")
text = text.replace(old, new, 1)

# 2. `text.element` reads a list element as a borrowed view and `text.join_list`
# joins the stored strings into one owned buffer. Both take the list's address
# as a plain pointer and read the header ({items, len, cap}) the runtime owns.
anchor = """  if (call.callee() == "text.split_count") {"""
sema = """  if (call.callee() == "text.element") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'text.element' takes the list and the element index");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::string_type();
    }
    const Type list_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (list_type.is_valid() && !list_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'text.element' requires the address of a string list");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'text.element' index must be an integer");
    return Type::string_type();
  }
  if (call.callee() == "text.join_list") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'text.join_list' takes the list and the separator");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type list_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type separator_type =
        check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (list_type.is_valid() && !list_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'text.join_list' requires the address of a string list");
    if (separator_type.is_valid() && !separator_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'text.join_list' separator must be a string");
    return Type::owned_string_type();
  }
"""
if anchor not in text:
    raise SystemExit("text.split_count marker missing")
text = text.replace(anchor, sema + anchor, 1)
write(path, text)

# 3. Lowering: the two calls and their runtime signatures.
path = "compiler/lib/Lowering/TirToMlir.cpp"
text = read(path)
anchor = """        } else if (callee == "text.split_count") {"""
lowering = """        } else if (callee == "text.element") {
          runtime_sym = "nrq_string_list_element";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_), builder_.getI64Type()};
        } else if (callee == "text.join_list") {
          runtime_sym = "nrq_string_join_list";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_)};
"""
if anchor not in text:
    raise SystemExit("lowering anchor missing")
text = text.replace(anchor, lowering + anchor, 1)
text = text.replace(
    '      "text.lower",    "text.upper",     "text.starts_with",\n',
    '      "text.lower",    "text.upper",     "text.starts_with",\n'
    '      "text.element",  "text.join_list",\n', 1)
write(path, text)

# 4. Runtime declarations and implementations.
path = "runtime/include/nirqoba/runtime/string_ops.h"
text = read(path)
anchor = "int64_t nrq_string_split_count(const char* text, const char* delimiter);\n"
if anchor not in text:
    raise SystemExit("string_ops marker missing")
addition = """
// The `index`th element of a `List<string_owned>` as a borrowed view, or the
// empty string for an index outside it. The list's layout is the three-word
// header `{ items, len, cap }` with the element strings stored inline, and the
// answer is not a copy: the list still owns the buffer, so the caller must not
// release it.
const char* nrq_string_list_element(const void* list, int64_t index);

// Joins the strings of a `List<string_owned>` with `separator` between them,
// newly allocated. Reading the list's storage directly means no element is
// moved out of it, so the list can still release every string once.
char* nrq_string_join_list(const void* list, const char* separator);
"""
text = text.replace(anchor, anchor + addition, 1)
write(path, text)

path = "runtime/src/string_windows.cpp"
text = read(path)
text += r"""
namespace {
struct StringListHeader {
    char* const* items;
    int64_t len;
    int64_t cap;
};
}  // namespace

const char* nrq_string_list_element(const void* list, int64_t index) {
    if (list == nullptr || index < 0) return "";
    const auto* header = static_cast<const StringListHeader*>(list);
    if (index >= header->len) return "";
    const char* element = header->items[index];
    return element ? element : "";
}

char* nrq_string_join_list(const void* list, const char* separator) {
    if (list == nullptr) return own_copy("", 0);
    const auto* header = static_cast<const StringListHeader*>(list);
    const char* between = or_empty(separator);
    const size_t between_length = std::strlen(between);
    int64_t total = 0;
    int64_t index = 0;
    while (index < header->len) {
        const char* element = header->items[index];
        total += element ? static_cast<int64_t>(std::strlen(element)) : 0;
        if (index + 1 < header->len)
            total += static_cast<int64_t>(between_length);
        ++index;
    }
    char* buffer = nrq_owned_text_allocate(total + 1);
    if (!buffer) return nullptr;
    char* out = buffer;
    index = 0;
    while (index < header->len) {
        const char* element = header->items[index];
        if (element) {
            const size_t length = std::strlen(element);
            if (length != 0) {
                std::memcpy(out, element, length);
                out += length;
            }
        }
        if (index + 1 < header->len && between_length != 0) {
            std::memcpy(out, between, between_length);
            out += between_length;
        }
        ++index;
    }
    *out = '\0';
    return buffer;
}
"""
write(path, text)
print("lists patched")
