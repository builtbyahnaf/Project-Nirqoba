#include "nirqoba/Common/Type.h"

#include <unordered_set>

namespace nirq {

bool is_owning_ownership(ValueOwnership ownership) {
  // ArenaBound storage is owned by its arena, not by the individual binding.
  // It therefore creates no per-value drop obligation; reset/destroy releases
  // the whole region in bulk.
  return ownership == ValueOwnership::Owned ||
         ownership == ValueOwnership::Manual ||
         ownership == ValueOwnership::Shared;
}

bool is_borrowing_ownership(ValueOwnership ownership) {
  return ownership == ValueOwnership::Borrowed ||
         ownership == ValueOwnership::MutableBorrowed ||
         ownership == ValueOwnership::Weak;
}

bool is_transferable_ownership(ValueOwnership ownership) {
  return ownership == ValueOwnership::Owned ||
         ownership == ValueOwnership::Manual ||
         ownership == ValueOwnership::Shared;
}

bool requires_destruction(ValueOwnership ownership) {
  return ownership == ValueOwnership::Owned ||
         ownership == ValueOwnership::Manual ||
         ownership == ValueOwnership::Shared;
}

std::string_view ownership_name(ValueOwnership ownership) {
  switch (ownership) {
    case ValueOwnership::Trivial: return "trivial";
    case ValueOwnership::Owned: return "owned";
    case ValueOwnership::Manual: return "manual";
    case ValueOwnership::Borrowed: return "borrowed";
    case ValueOwnership::MutableBorrowed: return "mutable_borrowed";
    case ValueOwnership::Shared: return "shared";
    case ValueOwnership::GcManaged: return "gc_managed";
    case ValueOwnership::Raw: return "raw";
    case ValueOwnership::ArenaBound: return "arena_bound";
    case ValueOwnership::Weak: return "weak";
  }
  return "unknown";
}
using namespace std;

namespace {

bool adt_payload_arena_eligible(const Type& type,
                                std::unordered_set<std::string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_integer() || type.is_float() || type.is_bool() || type.is_char())
    return true;
  if (type.is_pointer()) {
    return !type.is_owned_pointer() && !type.is_shared_pointer() &&
           !type.is_managed_pointer() &&
           adt_payload_arena_eligible(type.element_type(), active);
  }
  if (type.is_array()) {
    return type.array_length() > 0 &&
           adt_payload_arena_eligible(type.element_type(), active);
  }
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements()) {
      if (!adt_payload_arena_eligible(element, active)) return false;
    }
    return true;
  }
  if (type.is_struct()) {
    if (!active.insert(type.struct_name()).second) return true;
    const vector<pair<string, Type>>& fields = type.struct_fields();
    if (fields.empty()) {
      active.erase(type.struct_name());
      return false;
    }
    bool eligible = true;
    for (const pair<string, Type>& field : fields) {
      if (!adt_payload_arena_eligible(field.second, active)) {
        eligible = false;
        break;
      }
    }
    active.erase(type.struct_name());
    return eligible;
  }
  if (type.is_adt()) {
    if (!active.insert(type.adt_name()).second) return true;
    bool eligible = true;
    for (const AdtVariant& variant : type.adt_variants()) {
      if (variant.has_payload() &&
          !adt_payload_arena_eligible(variant.payload_type(), active)) {
        eligible = false;
        break;
      }
    }
    active.erase(type.adt_name());
    return eligible;
  }
  return false;
}

bool arena_eligible_payload(const Type& type,
                            std::unordered_set<std::string>& active) {
  if (!type.is_valid()) return false;
  // Scalar payloads have no ownership: nothing to trace, nothing to destroy.
  if (type.is_integer() || type.is_float() || type.is_bool() || type.is_char())
    return true;
  if (type.is_array())
    return type.array_length() > 0 &&
           arena_eligible_payload(type.element_type(), active);
  if (type.is_tuple()) {
    const vector<Type>& elements = type.tuple_elements();
    if (elements.empty()) return false;
    for (const Type& element : elements)
      if (!arena_eligible_payload(element, active)) return false;
    return true;
  }
  if (type.is_struct()) {
    // A struct that names itself through a pointer is the node in progress, and it
    // is eligible exactly when the rest of it is: assume it while its own fields
    // are visited instead of recursing forever. A named reference reached this way
    // carries no field list of its own, so this check has to come first.
    if (!active.insert(type.struct_name()).second) return true;
    const vector<pair<string, Type>>& fields = type.struct_fields();
    if (fields.empty()) {
      active.erase(type.struct_name());
      return false;
    }
    bool eligible = true;
    for (const pair<string, Type>& field : fields)
      if (!arena_eligible_payload(field.second, active)) {
        eligible = false;
        break;
      }
    active.erase(type.struct_name());
    return eligible;
  }
  if (type.is_adt()) {
    // The C arena teardown registry operates on fixed struct field offsets, not
    // discriminator-switched unions, so ADTs are arena-eligible only when every
    // variant payload is pure value data without destructors or GC/shared refs.
    return adt_payload_arena_eligible(type, active);
  }
  if (type.is_managed_pointer()) return false;
  if (type.is_pointer()) {
    // A C function pointer is a raw code address with no owned or managed storage.
    if (type.is_c_function_pointer()) return true;
    // Only storage the compiler frees. A shared token is reference counted, and a
    // resource handle names a runtime destructor: a file handle is the one domain
    // the teardown registry can name, so it may travel through a chunk and the
    // rest stay out until the registry grows a kind for them.
    if (type.is_shared_pointer()) return false;
    if (type.is_resource_pointer()) return type.resource_domain() == "file";
    return arena_eligible_payload(type.element_type(), active);
  }
  // Owned text, a dynamic container and an owned array own storage, but a release
  // can be named for them: the arena records a field teardown when it allocates,
  // so the chunk releases each field's storage before it releases the chunk.
  // A container's element type must itself be arena-eligible: a GC or shared
  // reference inside the buffer would outlive the chunk's teardown and dangle.
  // Array views and SoA containers still cannot be described that way and stay
  // out of the arena.
  if (type.is_owned_string()) return true;
  if (type.is_dynamic_array() || type.is_owned_array())
    return arena_eligible_payload(type.element_type(), active);
  return false;
}

}  // namespace

bool arena_eligible_payload(const Type& type) {
  std::unordered_set<std::string> active;
  return arena_eligible_payload(type, active);
}

namespace {
static const vector<Type> kEmptyTypes;
static const string kEmptyString;
static const vector<pair<string, Type>> kEmptyFields;
static const vector<AdtVariant> kEmptyAdtVariants;

string sanitize_mangle_component(const string& name) {
  // Every character that is not alphanumeric is spelled `_hh`, its byte in
  // hexadecimal. Folding punctuation to a bare `_` made distinct spellings share
  // a component (`A<B_C, D>` and `A<B, C_D>`), which gives two types one link
  // symbol; an escape is decodable, so it cannot collide.
  static constexpr char kHex[] = "0123456789abcdef";
  string out;
  out.reserve(name.size());
  for (char c : name) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9')) {
      out.push_back(c);
    } else {
      const unsigned char byte = static_cast<unsigned char>(c);
      out.push_back('_');
      out.push_back(kHex[byte >> 4]);
      out.push_back(kHex[byte & 0x0F]);
    }
  }
  return out;
}
}  // namespace

Type Type::array_type(Type element_type, size_t length) {
  Type t(TypeKind::Array);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  t.data_->length = length;
  return t;
}

Type Type::symbolic_array_type(Type element_type, string length_symbol) {
  Type t(TypeKind::Array);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  t.data_->length_symbol = std::move(length_symbol);
  return t;
}

Type Type::dynamic_array_type(Type element_type) {
  Type t(TypeKind::DynamicArray);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::soa_type(Type element_type) {
  Type t(TypeKind::Soa);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::task_type(Type element_type) {
  Type t(TypeKind::Task);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::channel_type(Type element_type) {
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

Type Type::async_semaphore_type() { return Type(TypeKind::AsyncSemaphore); }

Type Type::function_type(vector<Type> parameter_types, Type return_type) {
  Type t(TypeKind::Function);
  t.data_ = make_shared<TypeData>();
  t.data_->function_parameters = move(parameter_types);
  t.data_->function_return_type = return_type;
  return t;
}

Type Type::any_function_type() {
  Type t(TypeKind::Function);
  t.data_ = make_shared<TypeData>();
  t.data_->any_function = true;
  t.data_->function_return_type = Type::void_type();
  return t;
}

Type Type::associated_type(string owner, string member) {
  Type t(TypeKind::AssociatedType);
  t.data_ = make_shared<TypeData>();
  t.data_->associated_owner = move(owner);
  t.data_->associated_member = move(member);
  return t;
}

const string& Type::associated_owner() const {
  return data_ ? data_->associated_owner : kEmptyString;
}

const string& Type::associated_member() const {
  return data_ ? data_->associated_member : kEmptyString;
}

bool Type::is_any_function() const {
  return kind_ == TypeKind::Function && data_ && data_->any_function;
}

const vector<Type>& Type::function_parameters() const {
  return data_ ? data_->function_parameters : kEmptyTypes;
}

Type Type::function_return_type() const {
  return data_ ? data_->function_return_type : Type::error();
}

Type Type::owned_array_type(Type element_type) {
  Type t(TypeKind::OwnedArray);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::owned_pointer_type(Type element_type) {
  Type t(TypeKind::OwnedPointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::owned_pointer_type(Type element_type, std::string resource_domain) {
  Type t = owned_pointer_type(element_type);
  t.data_->resource_domain = std::move(resource_domain);
  return t;
}

bool Type::is_resource_pointer() const {
  return kind_ == TypeKind::OwnedPointer && data_ && !data_->resource_domain.empty();
}

const std::string& Type::resource_domain() const {
  static const std::string empty;
  return data_ ? data_->resource_domain : empty;
}

Type Type::shared_pointer_type(Type element_type) {
  Type t(TypeKind::SharedPointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::array_view_type(Type element_type) {
  Type t(TypeKind::ArrayView);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::pointer_type(Type element_type) {
  Type t(TypeKind::Pointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

bool Type::is_readonly_reference() const {
  return kind_ == TypeKind::Pointer && data_ && data_->readonly_reference;
}

Type Type::readonly_reference_type(Type element_type) {
  Type t(TypeKind::Pointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  t.data_->readonly_reference = true;
  return t;
}

Type Type::managed_pointer_type(Type element_type) {
  Type t(TypeKind::ManagedPointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::tuple_type(vector<Type> elements) {
  Type t(TypeKind::Tuple);
  t.data_ = make_shared<TypeData>();
  t.data_->tuple_elements = move(elements);
  return t;
}

Type Type::nullable_scalar_type(Type value_type) {
  return struct_type("__nrq_nullable_" + value_type.to_string(),
                     {{"present", Type::bool_type()}, {"value", value_type}});
}

bool Type::is_nullable_scalar() const {
  return kind_ == TypeKind::Struct && data_ &&
         data_->struct_name.rfind("__nrq_nullable_", 0) == 0;
}

Type Type::nullable_value_type() const {
  if (!is_nullable_scalar() || data_->struct_fields.size() < 2)
    return Type::error();
  return data_->struct_fields[1].second;
}

namespace {
// A declaration's name with or without the module it was registered under:
// `Result` and `result.Result` both name the same enum.
bool names(const std::string& name, const char* wanted) {
  if (name == wanted) return true;
  const std::string suffix = std::string(".") + wanted;
  return name.size() > suffix.size() &&
         name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}
}  // namespace

bool Type::is_result() const {
  // A generic instance is named after its arguments (`Result<int, string>`), so
  // the declared name it was built from is the second half of the answer.
  if (!is_adt()) return false;
  if (names(adt_name(), "Result")) return true;
  return !generic_base_name().empty() && names(generic_base_name(), "Result");
}

Type Type::result_value_type() const {
  if (!is_result()) return Type::error();
  for (const AdtVariant& variant : adt_variants()) {
    if (variant.name == "Ok" && !variant.payload_types.empty())
      return variant.payload_types.front();
  }
  return Type::error();
}

Type Type::result_error_type() const {
  if (!is_result()) return Type::error();
  for (const AdtVariant& variant : adt_variants()) {
    if (variant.name == "Err" && !variant.payload_types.empty())
      return variant.payload_types.front();
  }
  return Type::error();
}

bool Type::is_option() const {
  if (!is_adt()) return false;
  if (names(adt_name(), "Option")) return true;
  return !generic_base_name().empty() && names(generic_base_name(), "Option");
}

Type Type::option_value_type() const {
  if (!is_option()) return Type::error();
  for (const AdtVariant& variant : adt_variants()) {
    if (variant.name == "Some" && !variant.payload_types.empty())
      return variant.payload_types.front();
  }
  return Type::error();
}

Type Type::struct_type(string name, vector<pair<string, Type>> fields,
                         string generic_base, vector<Type> type_args,
                         bool repr_c) {
  Type t(TypeKind::Struct);
  t.data_ = make_shared<TypeData>();
  t.data_->struct_name = move(name);
  t.data_->struct_fields = move(fields);
  t.data_->generic_base_name = move(generic_base);
  t.data_->type_arguments = move(type_args);
  t.data_->repr_c = repr_c;
  return t;
}

bool Type::is_repr_c() const {
  return kind_ == TypeKind::Struct && data_ != nullptr && data_->repr_c;
}

void Type::set_repr_c(bool repr_c) {
  if (kind_ != TypeKind::Struct || data_ == nullptr || data_->repr_c == repr_c) return;
  // `data_` is shared with every copy of the type, so the flag is set on a fresh
  // payload instead of mutating a type another value may still describe.
  auto copy = make_shared<TypeData>(*data_);
  copy->repr_c = repr_c;
  data_ = std::move(copy);
}

Type Type::generic_type(string base_name, vector<Type> type_arguments) {
  string formatted = base_name + "<";
  for (size_t i = 0; i < type_arguments.size(); ++i) {
    if (i > 0) formatted += ", ";
    formatted += type_arguments[i].to_string();
  }
  formatted += ">";
  Type t(TypeKind::Struct);
  t.data_ = make_shared<TypeData>();
  t.data_->struct_name = move(formatted);
  t.data_->generic_base_name = move(base_name);
  t.data_->type_arguments = move(type_arguments);
  return t;
}

Type Type::adt_type(string name, vector<AdtVariant> variants,
                      string generic_base, vector<Type> type_args) {
  Type t(TypeKind::Adt);
  t.data_ = make_shared<TypeData>();
  t.data_->struct_name = move(name);
  t.data_->adt_variants = move(variants);
  t.data_->generic_base_name = move(generic_base);
  t.data_->type_arguments = move(type_args);
  return t;
}

Type Type::enum_type(string name) {
  Type t(TypeKind::Enum);
  t.data_ = make_shared<TypeData>();
  t.data_->struct_name = move(name);
  return t;
}

const string& Type::enum_name() const { return struct_name(); }

const vector<AdtVariant>& Type::adt_variants() const {
  return data_ ? data_->adt_variants : kEmptyAdtVariants;
}

bool Type::has_type_arguments() const {
  return data_ && !data_->type_arguments.empty();
}

const string& Type::generic_base_name() const {
  return data_ ? data_->generic_base_name : kEmptyString;
}

const vector<Type>& Type::type_arguments() const {
  return data_ ? data_->type_arguments : kEmptyTypes;
}

Type Type::element_type() const {
  return data_ ? data_->element_type : Type::error();
}

size_t Type::array_length() const {
  return data_ ? data_->length : 0;
}

const string& Type::array_length_symbol() const {
  return data_ ? data_->length_symbol : kEmptyString;
}

bool Type::is_symbolic_array() const {
  return kind_ == TypeKind::Array && data_ != nullptr &&
         !data_->length_symbol.empty();
}

const vector<Type>& Type::tuple_elements() const {
  return data_ ? data_->tuple_elements : kEmptyTypes;
}

const string& Type::struct_name() const {
  return data_ ? data_->struct_name : kEmptyString;
}

const vector<pair<string, Type>>& Type::struct_fields() const {
  return data_ ? data_->struct_fields : kEmptyFields;
}

string Type::to_string() const {
  switch (kind_) {
    case TypeKind::Void: return "void";
    case TypeKind::Bool: return "bool";
    case TypeKind::Int: return "int";
    case TypeKind::I8: return "int8";
    case TypeKind::I16: return "int16";
    case TypeKind::I32: return "int32";
    case TypeKind::I64: return "int64";
    case TypeKind::U8: return "uint8";
    case TypeKind::U16: return "uint16";
    case TypeKind::U32: return "uint32";
    case TypeKind::U64: return "uint64";
    case TypeKind::I4: return "int4";
    case TypeKind::U4: return "uint4";
    case TypeKind::I12: return "int12";
    case TypeKind::U12: return "uint12";
    case TypeKind::I24: return "int24";
    case TypeKind::U24: return "uint24";
    case TypeKind::Ternary: return "t1";
    case TypeKind::F32: return "float";
    case TypeKind::F64: return "double";
    case TypeKind::F16: return "float16";
    case TypeKind::F4: return "float4";
    case TypeKind::F8: return "float8";
    case TypeKind::F12: return "float12";
    case TypeKind::F24: return "float24";
    case TypeKind::UF4: return "ufloat4";
    case TypeKind::UF8: return "ufloat8";
    case TypeKind::UF12: return "ufloat12";
    case TypeKind::UF16: return "ufloat16";
    case TypeKind::UF24: return "ufloat24";
    case TypeKind::Char: return "char";
    case TypeKind::String: return "string";
    case TypeKind::OwnedString: return "string_owned";
    case TypeKind::Array:
      return element_type().to_string() + "[" +
             (is_symbolic_array() ? array_length_symbol()
                                  : std::to_string(array_length())) +
             "]";
    case TypeKind::DynamicArray:
      return element_type().to_string() + "[]";
    case TypeKind::OwnedArray:
      return "owned_array<" + element_type().to_string() + ">";
    case TypeKind::Soa:
      return "soa<" + element_type().to_string() + ">";
    case TypeKind::Task:
      return "Task<" + element_type().to_string() + ">";
    case TypeKind::Channel:
      return "Channel<" + element_type().to_string() + ">";
    case TypeKind::Stream:
      return "Stream<" + element_type().to_string() + ">";
    case TypeKind::AsyncMutex:
      return "Mutex";
    case TypeKind::AsyncSemaphore:
      return "Semaphore";
    case TypeKind::OwnedPointer:
      if (!resource_domain().empty())
        return "owned " + resource_domain() + " ptr " +
               element_type().to_string();
      return "owned_ptr<" + element_type().to_string() + ">";
    case TypeKind::SharedPointer:
      return "shared_ptr<" + element_type().to_string() + ">";
    case TypeKind::ArrayView:
      return "array_view<" + element_type().to_string() + ">";
    case TypeKind::Pointer:
      if (is_readonly_reference()) {
        return "readonly " + element_type().to_string() + "&";
      }
      if (element_type().is_function()) {
        return "ptr " + element_type().to_string();
      }
      return element_type().to_string() + "*";
    case TypeKind::ManagedPointer:
      return "managed<" + element_type().to_string() + ">";
    case TypeKind::Function: {
      if (is_any_function()) return "function";
      string s = "fn(";
      const auto& params = function_parameters();
      for (size_t i = 0; i < params.size(); ++i) {
        if (i > 0) s += ", ";
        s += params[i].to_string();
      }
      s += ") -> " + function_return_type().to_string();
      return s;
    }
    case TypeKind::Tuple: {
      string s = "(";
      const auto& elems = tuple_elements();
      for (size_t i = 0; i < elems.size(); ++i) {
        if (i > 0) s += ", ";
        s += elems[i].to_string();
      }
      s += ")";
      return s;
    }
    case TypeKind::Struct:
    case TypeKind::Enum:
    case TypeKind::Adt:
      return struct_name();
    case TypeKind::AssociatedType:
      return associated_owner() + "::" + associated_member();
    case TypeKind::Error: return "<error>";
  }
  return "<error>";
}

string Type::mangle() const {
  switch (kind_) {
    case TypeKind::Void: return "void";
    case TypeKind::Bool: return "i1";
    case TypeKind::Int:
    case TypeKind::I64: return "i64";
    case TypeKind::I8: return "i8";
    case TypeKind::U8: return "u8";
    case TypeKind::I16: return "i16";
    case TypeKind::U16: return "u16";
    case TypeKind::I32: return "i32";
    case TypeKind::U32: return "u32";
    // A char is a distinct type even though it is carried in an i32 register:
    // two instantiations that differ only by char-versus-int are different
    // functions and may not share a symbol.
    case TypeKind::Char: return "c32";
    case TypeKind::U64: return "u64";
    case TypeKind::F32: return "f32";
    case TypeKind::F64: return "f64";
    // A quantized width keeps its datum in the mangling: two types of different
    // widths are different types at the ABI too.
    case TypeKind::I4: return "i4";
    case TypeKind::U4: return "u4";
    case TypeKind::I12: return "i12";
    case TypeKind::U12: return "u12";
    case TypeKind::I24: return "i24";
    case TypeKind::U24: return "u24";
    case TypeKind::Ternary: return "i2";
    case TypeKind::F16: return "f16";
    case TypeKind::F4:
    case TypeKind::F8:
    case TypeKind::F12:
    case TypeKind::F24: return "q" + std::to_string(bit_width());
    case TypeKind::UF4:
    case TypeKind::UF8:
    case TypeKind::UF12:
    case TypeKind::UF16:
    case TypeKind::UF24: return "uq" + std::to_string(bit_width());
    case TypeKind::String: return "ptr";
    // An owned string carries a release obligation, so it is not the borrowed
    // spelling of the same thing at the ABI.
    case TypeKind::OwnedString: return "ostr";
    case TypeKind::Array:
      if (is_symbolic_array())
        return "AS" + std::to_string(array_length_symbol().size()) + "_" +
               sanitize_mangle_component(array_length_symbol()) + "_" +
               element_type().mangle();
      return "A" + std::to_string(array_length()) + "_" + element_type().mangle();
    case TypeKind::DynamicArray:
      return "DA_" + element_type().mangle();
    case TypeKind::OwnedArray:
      return "OA_" + element_type().mangle();
    case TypeKind::Soa:
      return "SOA_" + element_type().mangle();
    case TypeKind::Task:
      return "TK_" + element_type().mangle();
    case TypeKind::Channel:
      return "CH_" + element_type().mangle();
    case TypeKind::Stream:
      return "ST_" + element_type().mangle();
    case TypeKind::AsyncMutex:
      return "AM";
    case TypeKind::AsyncSemaphore:
      return "AS";
    case TypeKind::ArrayView:
      return "AV_" + element_type().mangle();
    case TypeKind::Pointer:
      return is_readonly_reference() ? "RR_" + element_type().mangle()
                                     : "P_" + element_type().mangle();
    case TypeKind::OwnedPointer:
      if (!resource_domain().empty())
        return "OPD" + resource_domain() + "_" + element_type().mangle();
      return "OP_" + element_type().mangle();
    case TypeKind::SharedPointer:
      return "SP_" + element_type().mangle();
    case TypeKind::ManagedPointer:
      return "MP_" + element_type().mangle();
    case TypeKind::Tuple: {
      string s = "T" + std::to_string(tuple_elements().size());
      for (const auto& elem : tuple_elements()) {
        s += "_" + elem.mangle();
      }
      return s;
    }
    case TypeKind::Struct: {
      if (struct_name().find('<') != string::npos) {
        string sanitized = sanitize_mangle_component(struct_name());
        return "SG" + std::to_string(sanitized.size()) + "_" + sanitized;
      }
      return "S" + std::to_string(struct_name().size()) + struct_name();
    }
    case TypeKind::Enum:
      return "E" + std::to_string(enum_name().size()) + enum_name();
    case TypeKind::Adt: {
      string sanitized = sanitize_mangle_component(adt_name());
      return "ADT" + std::to_string(sanitized.size()) + "_" + sanitized;
    }
    case TypeKind::Function: {
      if (is_any_function()) return "FN_ANY";
      string s = "FN" + std::to_string(function_parameters().size());
      for (const auto& param : function_parameters()) {
        s += "_" + param.mangle();
      }
      s += "_R_" + function_return_type().mangle();
      return s;
    }
    case TypeKind::AssociatedType: {
      const string owner = sanitize_mangle_component(associated_owner());
      const string member = sanitize_mangle_component(associated_member());
      return "AT" + std::to_string(owner.size()) + "_" + owner + "_" +
             std::to_string(member.size()) + "_" + member;
    }
    case TypeKind::Error: return "error";
  }
  return "error";
}

bool operator==(const Type& lhs, const Type& rhs) {
  if (lhs.kind_ != rhs.kind_) {
    if ((lhs.kind_ == TypeKind::Int && rhs.kind_ == TypeKind::I64) ||
        (lhs.kind_ == TypeKind::I64 && rhs.kind_ == TypeKind::Int)) {
      return true;
    }
    return false;
  }

  switch (lhs.kind_) {
    case TypeKind::Array:
      if (lhs.is_symbolic_array() || rhs.is_symbolic_array()) {
        return lhs.is_symbolic_array() == rhs.is_symbolic_array() &&
               lhs.array_length_symbol() == rhs.array_length_symbol() &&
               lhs.element_type() == rhs.element_type();
      }
      return lhs.array_length() == rhs.array_length() &&
             lhs.element_type() == rhs.element_type();
    case TypeKind::DynamicArray:
    case TypeKind::OwnedArray:
    case TypeKind::SharedPointer:
    case TypeKind::ArrayView:
    case TypeKind::Soa:
      return lhs.element_type() == rhs.element_type();
    case TypeKind::OwnedPointer:
      return lhs.element_type() == rhs.element_type() &&
             lhs.resource_domain() == rhs.resource_domain();
    case TypeKind::Pointer:
      return lhs.element_type() == rhs.element_type() &&
             lhs.is_readonly_reference() == rhs.is_readonly_reference();
    case TypeKind::ManagedPointer:
      return lhs.element_type() == rhs.element_type();
    case TypeKind::Task:
    case TypeKind::Channel:
    case TypeKind::Stream:
      return lhs.element_type() == rhs.element_type();
    case TypeKind::Tuple: {
      const auto& l = lhs.tuple_elements();
      const auto& r = rhs.tuple_elements();
      if (l.size() != r.size()) return false;
      for (size_t i = 0; i < l.size(); ++i) {
        if (l[i] != r[i]) return false;
      }
      return true;
    }
    case TypeKind::Struct:
      return lhs.struct_name() == rhs.struct_name();
    case TypeKind::Enum:
      return lhs.enum_name() == rhs.enum_name();
    case TypeKind::Adt:
      return lhs.adt_name() == rhs.adt_name();
    case TypeKind::AssociatedType:
      return lhs.associated_owner() == rhs.associated_owner() &&
             lhs.associated_member() == rhs.associated_member();
    case TypeKind::Function: {
      if (lhs.is_any_function() || rhs.is_any_function()) {
        return lhs.is_any_function() == rhs.is_any_function();
      }
      const auto& l = lhs.function_parameters();
      const auto& r = rhs.function_parameters();
      if (l.size() != r.size()) return false;
      for (size_t i = 0; i < l.size(); ++i) {
        if (l[i] != r[i]) return false;
      }
      return lhs.function_return_type() == rhs.function_return_type();
    }
    default:
      return true;
  }
}

Type parse_type_name(string_view spelling) {
  if (spelling == "void") return Type::void_type();
  if (spelling == "bool") return Type::bool_type();
  if (spelling == "int") return Type::int_type();
  // Canonical spellings of 0.963-beta.
  if (spelling == "int8") return Type::int8_type();
  if (spelling == "int16") return Type::int16_type();
  if (spelling == "int32") return Type::int32_type();
  if (spelling == "int64") return Type::int64_type();
  if (spelling == "uint") return Type::uint_type();
  if (spelling == "uint8") return Type::uint8_type();
  if (spelling == "uint16") return Type::uint16_type();
  if (spelling == "uint32") return Type::uint32_type();
  if (spelling == "uint64") return Type::uint64_type();
  // The machine-word spellings: `isize` is the same type as `int`, so a value
  // crosses between them without a cast; `usize` is the unsigned word.
  if (spelling == "isize") return Type::int_type();
  if (spelling == "usize") return Type::uint64_type();
  if (spelling == "int4") return Type::int4_type();
  if (spelling == "uint4") return Type::uint4_type();
  if (spelling == "int12") return Type::int12_type();
  if (spelling == "uint12") return Type::uint12_type();
  if (spelling == "int24") return Type::int24_type();
  if (spelling == "uint24") return Type::uint24_type();
  if (spelling == "t1") return Type::ternary_type();
  if (spelling == "float") return Type::float32_type();
  if (spelling == "double") return Type::float64_type();
  if (spelling == "float16") return Type::float16_type();
  if (spelling == "float4") return Type::float4_type();
  if (spelling == "float8") return Type::float8_type();
  if (spelling == "float12") return Type::float12_type();
  if (spelling == "float24") return Type::float24_type();
  if (spelling == "ufloat4") return Type::ufloat4_type();
  if (spelling == "ufloat8") return Type::ufloat8_type();
  if (spelling == "ufloat12") return Type::ufloat12_type();
  if (spelling == "ufloat16") return Type::ufloat16_type();
  if (spelling == "ufloat24") return Type::ufloat24_type();
  // Deprecated spellings, kept so a 0.961-beta source keeps building.
  if (spelling == "i8") return Type::int8_type();
  if (spelling == "i16") return Type::int16_type();
  if (spelling == "i32") return Type::int32_type();
  if (spelling == "i64") return Type::int64_type();
  if (spelling == "u8") return Type::uint8_type();
  if (spelling == "u16") return Type::uint16_type();
  if (spelling == "u32") return Type::uint32_type();
  if (spelling == "u64") return Type::uint64_type();
  if (spelling == "byte") return Type::byte_type();
  if (spelling == "f32") return Type::float32_type();
  if (spelling == "f64") return Type::float64_type();
  if (spelling == "char") return Type::char_type();
  if (spelling == "string") return Type::string_type();
  if (spelling == "string_owned") return Type::owned_string_type();
  return Type::error();
}

namespace {

// A deterministic owner releases its target once, so a chain of them is a tree:
// unique ownership makes a cycle impossible in a well-formed program. A shared
// pointer keeps a count that includes itself, so a cycle through one never reaches
// zero - that is the edge deterministic release cannot break, and the only one
// that makes a payload structurally cyclic.
bool counts_references(const Type& field) {
  return field.kind() == TypeKind::SharedPointer;
}

// A field whose payload the walk must enter. Ownership decides whether the walk
// may cross the edge at all; whether a count was crossed rides along with the
// frame, so the cycle test can ask what kind of loop it found.
bool carries_the_walk_forward(const Type& field) {
  switch (field.kind()) {
    case TypeKind::OwnedPointer:
    case TypeKind::SharedPointer:
    case TypeKind::OwnedArray:
    case TypeKind::DynamicArray:
      return true;
    // A borrow, a raw pointer, a view and a weak reference do not keep their
    // target alive, and a collector-managed reference hands the cycle to the
    // collector, so none of them carries a lifetime question forward.
    default:
      return false;
  }
}

// The fields of `type`'s struct: the table is authoritative when it knows the
// name, and the type's own copy answers for a struct the table never saw.
const std::vector<std::pair<std::string, Type>>* declared_fields(
    const Type& type, const StructFieldTable& table) {
  const auto found = table.find(type.struct_name());
  if (found != table.end() && !found->second.empty()) return &found->second;
  return type.struct_fields().empty() ? nullptr : &type.struct_fields();
}

// One frame of the walk: the struct being entered, and whether a reference count
// was crossed on the way to it.
struct Frame {
  std::string name;
  bool counted = false;
};

bool field_closes_a_cycle(const Type& field, const StructFieldTable& table,
                          std::vector<Frame>& path, bool edge_counted);

// Walks one aggregate's fields, reporting whether any of them leads back to a
// struct already on the path through a reference count. `edge_counted` says
// whether the edge that entered this aggregate crossed a reference count; it is
// recorded on the aggregate's own frame. The path bounds the walk: a struct is
// entered once, so a type graph no program could build answers instead of
// recursing forever.
bool aggregate_closes_a_cycle(const Type& type, const StructFieldTable& table,
                              std::vector<Frame>& path, bool edge_counted) {
  if (!type.is_struct()) return false;
  const std::string& name = type.struct_name();
  if (name.empty()) return false;
  for (std::size_t i = 0; i < path.size(); ++i) {
    if (path[i].name != name) continue;
    // The loop closes here. It is a memory-management cycle only when a
    // reference count is crossed on an edge that is *inside* the loop: the
    // closing edge, or an edge entering a frame after the repeated one. The
    // repeated frame's own count describes the edge that first entered it from
    // outside the loop, so it must not make `A -> B -> B` look counted.
    bool loop_counted = edge_counted;
    for (std::size_t j = i + 1; j < path.size(); ++j)
      if (path[j].counted) loop_counted = true;
    return loop_counted;
  }
  const auto* fields = declared_fields(type, table);
  if (fields == nullptr) return false;
  path.push_back(Frame{name, edge_counted});
  for (const auto& field : *fields) {
    // A field stored inline is part of this allocation, so the edge to it is
    // not a reference-count edge. A pointer field computes its own edge.
    if (!field_closes_a_cycle(field.second, table, path, false)) continue;
    path.pop_back();
    return true;
  }
  path.pop_back();
  return false;
}

bool adt_closes_a_cycle(const Type& type, const StructFieldTable& table,
                        std::vector<Frame>& path, bool edge_counted) {
  if (!type.is_adt()) return false;
  const std::string& name = type.adt_name();
  if (name.empty()) return false;
  for (std::size_t i = 0; i < path.size(); ++i) {
    if (path[i].name != name) continue;
    // Same rule as the struct walk: only a counted edge inside the loop makes
    // the cycle a reference-count cycle.
    bool loop_counted = edge_counted;
    for (std::size_t j = i + 1; j < path.size(); ++j)
      if (path[j].counted) loop_counted = true;
    return loop_counted;
  }
  if (type.adt_variants().empty()) return false;
  path.push_back(Frame{name, edge_counted});
  for (const AdtVariant& variant : type.adt_variants()) {
    if (!variant.has_payload()) continue;
    for (const Type& payload : variant.payload_types) {
      if (!field_closes_a_cycle(payload, table, path, false)) continue;
      path.pop_back();
      return true;
    }
  }
  path.pop_back();
  return false;
}

bool field_closes_a_cycle(const Type& field, const StructFieldTable& table,
                          std::vector<Frame>& path, bool edge_counted) {
  // A struct or ADT stored inline is part of the same allocation, so walking it
  // is walking the parent's own fields; it inherits the edge that entered it.
  if (field.is_struct())
    return aggregate_closes_a_cycle(field, table, path, edge_counted);
  if (field.is_adt())
    return adt_closes_a_cycle(field, table, path, edge_counted);
  // A tuple, a fixed array and a view are anonymous inline wrappers: they add no
  // frame, so the edge that entered them is the edge that enters their element.
  if (field.is_tuple()) {
    for (const Type& elem : field.tuple_elements()) {
      if (field_closes_a_cycle(elem, table, path, edge_counted)) return true;
    }
    return false;
  }
  if (field.is_array())
    return field_closes_a_cycle(field.element_type(), table, path, edge_counted);
  if (!carries_the_walk_forward(field)) return false;
  // Crossing this field is a fresh edge: it is counted only when the pointer
  // itself counts references, regardless of how the parent was entered.
  const bool counted_now = counts_references(field);
  const Type element = field.element_type();
  return element.is_valid() &&
         field_closes_a_cycle(element, table, path, counted_now);
}

}  // namespace

bool is_structurally_cyclic(const Type& type, const StructFieldTable& table) {
  std::vector<Frame> path;
  return field_closes_a_cycle(type, table, path, false);
}

bool aggregate_owns_pointer_fields(const Type& type,
                                   const StructFieldTable& table) {
  if (!type.is_struct()) return false;
  const auto* fields = declared_fields(type, table);
  if (fields == nullptr) return false;
  bool owns_pointer = false;
  for (const auto& field : *fields) {
    const Type& field_type = field.second;
    if (field_type.is_owned_pointer() || field_type.is_shared_pointer()) {
      // A resource handle's release is its domain's destructor, not a block free,
      // so a payload carrying one is not described by the pointer walk.
      if (field_type.is_resource_pointer()) return false;
      owns_pointer = true;
      continue;
    }
    // Every other kind that owns storage is the field walk's business, and an
    // aggregate stored inline would need that walk to descend into it.
    if (field_type.is_owned_string() || field_type.is_dynamic_array() ||
        field_type.is_owned_array() || field_type.is_soa() ||
        field_type.is_resource_pointer())
      return false;
    if (field_type.is_struct() && !field_type.struct_fields().empty())
      return false;
  }
  return owns_pointer;
}

}  // namespace nirq
