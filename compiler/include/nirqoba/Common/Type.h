// The Nirqoba type model (Phase 1, 2, 3 & 4).
//
// Extensible value type covering all language scalar and aggregate types:
// - Signed integers: int8, int16, int32, int64, int (= 64-bit machine word)
// - Unsigned integers: uint, uint8, uint16, uint32, uint64, byte (= uint8)
// - Sub-byte and odd widths: int4, uint4, int12, uint12, int24, uint24
// - Ternary: t1 (-1, 0, 1)
// - Floating point: float (32-bit), double (64-bit), float16 (binary16)
// - Quantized floats: float4, float8, float12, float24 and ufloat*
// - Boolean: bool
// - Character: char (32-bit Unicode scalar)
// - String: string (UTF-8)
// - Void: void
// - Fixed-size arrays: T[N]
// - Dynamic arrays: T[]
// - Tuples: (T1, T2, ...)
// - Structs: struct Name
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nirq {

// Ownership category of a value, parameter or return.
//
// The category is part of the semantic model, not a Sema-only annotation: TIR
// carries it on every value record so lowering and verification can agree on
// who is responsible for a value's lifetime. `Trivial` is used for values with
// no ownership semantics (integers, booleans, ordinary struct fields of such
// types); the remaining categories are the ones the migration plan requires.
enum class ValueOwnership {
  Trivial,
  Owned,             // deterministic owner: this value must be destroyed once
  Manual,            // explicit manual owner released through manual_release
  Borrowed,          // immutable non-owning access, lifetime-bound to its source
  MutableBorrowed,   // exclusive non-owning access, lifetime-bound to its source
  Shared,            // explicit reference-counted owner
  GcManaged,         // collector-managed reference; the collector owns the lifetime
  Raw,               // raw/manual pointer with no compiler-managed lifetime
  ArenaBound,        // lifetime owned by an enclosing arena (Phase 5)
  Weak,              // non-owning weak reference (Phase 6)
};

// True for categories that carry a destruction or release obligation.
// `Manual` is owning: its release is explicit, with a compiler-scheduled
// fallback, and it never converts to `Owned`. `GcManaged` is excluded
// deliberately: the collector, not lexical cleanup, is responsible for
// reclaiming managed objects.
bool is_owning_ownership(ValueOwnership ownership);

// True for non-owning access categories, including weak references.
bool is_borrowing_ownership(ValueOwnership ownership);

// True when the category may be moved to a new owner by an ordinary transfer.
// Borrowed, raw and GC-managed values cannot be transferred as owned values.
bool is_transferable_ownership(ValueOwnership ownership);

// True when the category requires an explicit release/destruction operation to
// discharge its obligation. Shared values are released through their control
// block; arena-bound values are released with their arena.
bool requires_destruction(ValueOwnership ownership);

// Stable lowercase spelling used by TIR printing, MLIR attributes and tests.
std::string_view ownership_name(ValueOwnership ownership);

enum class TypeKind {
  Error,
  Void,
  Bool,
  Int,
  I8,
  I16,
  I32,
  I64,
  U8,
  U16,
  U32,
  U64,
  F32,
  F64,
  // 0.963-beta: sub-byte and non-power-of-two integer widths. They are
  // ordinary values of their stated width; only an array packs them, and the
  // packing is a layout decision, not a different value.
  I4,
  U4,
  I12,
  U12,
  I24,
  U24,
  // 1.58-bit ternary: -1, 0, 1, stored in two bits.
  Ternary,
  // IEEE binary16, and the quantized floats. A quantized float's value is a
  // bit pattern of the stated width: it converts to and from `float`, but it
  // is not an IEEE value, so arithmetic on one is refused.
  F16,
  F4,
  F8,
  F12,
  F24,
  UF4,
  UF8,
  UF12,
  UF16,
  UF24,
  Char,
  String,
  // A string whose buffer the language owns and frees. It has the same runtime
  // representation as `String` (one pointer, mangled `ptr`), which is why it is a
  // distinct kind rather than a distinct ABI: the kind is what lets the checker
  // attach a destructor and the verifier accept Owned ownership without granting
  // either to a borrowed string.
  OwnedString,
  Array,
  DynamicArray,
  OwnedArray,
  OwnedPointer,
  SharedPointer,
  ArrayView,
  Pointer,
  ManagedPointer,
  Tuple,
  Struct,
  // A C-style enum: an integer-backed value whose identity is its declaration and
  // whose value set is closed. The kind exists so a `switch` can ask which
  // variants exist; everywhere a value is read it is the integer it is backed by.
  Enum,
  // Structure of arrays over a struct type: the field set is the struct's, and
  // the payload is one contiguous column per field. Distinct from OwnedArray so
  // no existing path can mistake one for the other.
  Soa,
  // Typed handle to a scheduled coroutine task (`Task<T>`). Represented at
  // runtime as an opaque pointer to a reference-counted scheduler Task.
  Task,
  // A typed message queue (`Channel<T>`) and its one-way sibling (`Stream<T>`),
  // plus the coroutine-safe mutex. All three are opaque runtime handles: one
  // pointer wide, never owning the messages they carry, and never printable.
  Channel,
  Stream,
  AsyncMutex,
  AsyncSemaphore,
  // First-class function / closure value (`fn(T1, T2) -> R`), represented at
  // runtime as a two-word fat pointer `{ code_ptr, env_ptr }`. A C-FFI function
  // pointer (`ptr fn(T1, T2) -> R` or `ptr function`) is a `Pointer` to `Function`.
  Function,
  // Payload-bearing algebraic data type (`enum Option<T> { Some(T), None }`),
  // lowered as `{ i32 tag, [N x unit] payload }` with a tag-switched drop-walk.
  Adt,
  // An associated-type projection (`T::Item`, `Container::Item`). It is a
  // placeholder until Sema resolves the owner's implementation binding; no
  // value of this kind survives into lowering.
  AssociatedType,
};

class Type;

// Payload for aggregate types. Declared here and defined *after* `Type`, because
// it stores a `Type` by value and `Type` is only complete once its own body ends.
// `Type` holds it behind a shared_ptr, so an incomplete type is sufficient there.
struct TypeData;

// One variant of a payload-bearing enum / ADT, carrying its runtime discriminator
// tag and zero or more payload types. Declared after `Type` below.
struct AdtVariant;

class Type {
 public:
  Type() = default;
  explicit Type(TypeKind kind) : kind_(kind) {}

  static Type error() { return Type(TypeKind::Error); }
  static Type void_type() { return Type(TypeKind::Void); }
  static Type bool_type() { return Type(TypeKind::Bool); }
  static Type int_type() { return Type(TypeKind::Int); }
  static Type i8_type() { return Type(TypeKind::I8); }
  static Type i16_type() { return Type(TypeKind::I16); }
  static Type i32_type() { return Type(TypeKind::I32); }
  static Type i64_type() { return Type(TypeKind::I64); }
  static Type u8_type() { return Type(TypeKind::U8); }
  static Type u16_type() { return Type(TypeKind::U16); }
  static Type u32_type() { return Type(TypeKind::U32); }
  static Type u64_type() { return Type(TypeKind::U64); }
  static Type byte_type() { return Type(TypeKind::U8); }
  static Type f32_type() { return Type(TypeKind::F32); }
  static Type f64_type() { return Type(TypeKind::F64); }
  static Type int8_type() { return Type(TypeKind::I8); }
  static Type int16_type() { return Type(TypeKind::I16); }
  static Type int32_type() { return Type(TypeKind::I32); }
  static Type int64_type() { return Type(TypeKind::I64); }
  static Type uint_type() { return Type(TypeKind::U32); }
  static Type uint8_type() { return Type(TypeKind::U8); }
  static Type uint16_type() { return Type(TypeKind::U16); }
  static Type uint32_type() { return Type(TypeKind::U32); }
  static Type uint64_type() { return Type(TypeKind::U64); }
  static Type int4_type() { return Type(TypeKind::I4); }
  static Type uint4_type() { return Type(TypeKind::U4); }
  static Type int12_type() { return Type(TypeKind::I12); }
  static Type uint12_type() { return Type(TypeKind::U12); }
  static Type int24_type() { return Type(TypeKind::I24); }
  static Type uint24_type() { return Type(TypeKind::U24); }
  static Type ternary_type() { return Type(TypeKind::Ternary); }
  static Type float32_type() { return Type(TypeKind::F32); }
  static Type float64_type() { return Type(TypeKind::F64); }
  static Type float16_type() { return Type(TypeKind::F16); }
  static Type float4_type() { return Type(TypeKind::F4); }
  static Type float8_type() { return Type(TypeKind::F8); }
  static Type float12_type() { return Type(TypeKind::F12); }
  static Type float24_type() { return Type(TypeKind::F24); }
  static Type ufloat4_type() { return Type(TypeKind::UF4); }
  static Type ufloat8_type() { return Type(TypeKind::UF8); }
  static Type ufloat12_type() { return Type(TypeKind::UF12); }
  static Type ufloat16_type() { return Type(TypeKind::UF16); }
  static Type ufloat24_type() { return Type(TypeKind::UF24); }
  static Type char_type() { return Type(TypeKind::Char); }
  static Type string_type() { return Type(TypeKind::String); }
  static Type owned_string_type() { return Type(TypeKind::OwnedString); }

  // A `@Nullable` scalar, boxed as the struct `{present: bool, value: T}`. A
  // scalar has no spare bit pattern for "no value", so presence is stored
  // alongside the value; the box is a struct so the existing aggregate lowering
  // addresses both halves in one stack slot and both are always initialized -
  // absence is `present == false`, not an undefined payload.
  static Type nullable_scalar_type(Type value_type);

  // `Result<T, E>`: one of two outcomes, never both. Lowered as the struct
  // `{tag: bool, value: T, error: E}` so it lives in a stack slot with no
  // allocation of its own; the half that is not live is always zero-filled, which
  // is why destroying the value destroys at most one payload.

  static Type array_type(Type element_type, std::size_t length);
  // A fixed array whose length is a compile-time parameter name (`T[N]`). The
  // length stays symbolic inside a generic template and is replaced by a real
  // length when the template is instantiated; it never reaches lowering.
  static Type symbolic_array_type(Type element_type, std::string length_symbol);
  static Type dynamic_array_type(Type element_type);
  static Type owned_array_type(Type element_type);
  static Type owned_pointer_type(Type element_type);
  static Type owned_pointer_type(Type element_type, std::string resource_domain);
  static Type shared_pointer_type(Type element_type);
  static Type array_view_type(Type element_type);
  static Type pointer_type(Type element_type);
  // `readonly T&`: a non-owning, non-mutable reference used by the readonly
  // borrow system. It has the runtime representation of a pointer to T, and is
  // kept as a distinct type so display, equality and diagnostics preserve the
  // read-only contract instead of treating it as a raw pointer.
  static Type readonly_reference_type(Type element_type);
  static Type managed_pointer_type(Type element_type);
  static Type tuple_type(std::vector<Type> elements);
  // `repr_c` pins the struct's layout to declaration order, which is the layout
  // a C compiler produces for the same field list. A struct without it keeps the
  // language's widest-field-first order.
  static Type struct_type(std::string name, std::vector<std::pair<std::string, Type>> fields = {},
                          std::string generic_base = {}, std::vector<Type> type_args = {},
                          bool repr_c = false);
  static Type generic_type(std::string base_name, std::vector<Type> type_arguments);
  static Type adt_type(std::string name, std::vector<AdtVariant> variants = {},
                       std::string generic_base = {}, std::vector<Type> type_args = {});
  // An enum type is named after its declaration. Its variants are not part of the
  // type: the checker's enum catalog owns them, because exhaustiveness is a
  // question about the declaration rather than about a value.
  static Type enum_type(std::string name);
  static Type soa_type(Type element_type);
  static Type task_type(Type element_type);
  static Type channel_type(Type element_type);
  static Type stream_type(Type element_type);
  static Type async_mutex_type();
  static Type async_semaphore_type();
  static Type function_type(std::vector<Type> parameter_types, Type return_type);
  static Type any_function_type();
  static Type associated_type(std::string owner, std::string member);

  TypeKind kind() const { return kind_; }

  bool is_valid() const { return kind_ != TypeKind::Error; }

  // Physical footprint of a value of this type, and the alignment it needs.
  // Both answer 0 for a type whose layout is not fixed (aggregates with fields,
  // tuples), so a caller that needs a size cannot silently act on a guess: the
  // dynamic array initializer, for instance, must refuse to emit
  // nrq_array_create with a zero element size rather than allocate nothing.
  //
  // dynamic_array<T> is {ptr buffer, i64 length, i64 capacity}, so its size is
  // three words regardless of T; T only decides the element size passed to the
  // allocator, which is why element_type() is queried separately.
  std::uint32_t byte_size() const {
    switch (kind_) {
      case TypeKind::Bool:
      case TypeKind::I8:
      case TypeKind::U8:
        return 1;
      case TypeKind::I16:
      case TypeKind::U16:
        return 2;
      // A `char` is a Unicode scalar stored as an i32 (see the lowering), so a
      // lone char, a `char[]` stride and a channel message all agree on 4.
      case TypeKind::Char:
      case TypeKind::I32:
      case TypeKind::U32:
      case TypeKind::F32:
        return 4;
      // A 24-bit scalar is an LLVM i24, whose alloc size and ABI alignment are
      // rounded up to 4 bytes; a struct or array stride must use that, not 3.
      case TypeKind::I24:
      case TypeKind::U24:
      case TypeKind::F24:
      case TypeKind::UF24:
        return 4;
      // The quantized widths occupy a whole number of bytes on their own; an
      // array of one packs densely instead, which is a storage decision the
      // array layout makes.
      case TypeKind::I4:
      case TypeKind::U4:
      case TypeKind::F4:
      case TypeKind::F8:
      case TypeKind::UF4:
      case TypeKind::UF8:
      case TypeKind::Ternary:
        return 1;
      case TypeKind::I12:
      case TypeKind::U12:
      case TypeKind::F16:
      case TypeKind::UF16:
      case TypeKind::F12:
      case TypeKind::UF12:
        return 2;
      // The integer default is 64-bit, which is what the type mangler already
      // records (`int` prints as DA_i64 inside an array element).
      case TypeKind::Int:
      case TypeKind::I64:
      case TypeKind::Enum:
      case TypeKind::U64:
      case TypeKind::F64:
      case TypeKind::String:
      case TypeKind::OwnedString:
      case TypeKind::Pointer:
      case TypeKind::OwnedPointer:
      case TypeKind::SharedPointer:
      case TypeKind::ManagedPointer:
      case TypeKind::Task:
      case TypeKind::Channel:
      case TypeKind::Stream:
      case TypeKind::AsyncMutex:
      case TypeKind::AsyncSemaphore:
        return 8;
      case TypeKind::DynamicArray:
        return 24;
      case TypeKind::Function:
        return 16;
      default:
        return 0;
    }
  }

  std::uint8_t alignment() const {
    const std::uint32_t size = byte_size();
    if (size == 0) return 0;
    return static_cast<std::uint8_t>(size < 8 ? size : 8);
  }
  bool is_void() const { return kind_ == TypeKind::Void; }
  bool is_bool() const { return kind_ == TypeKind::Bool; }
  // An owned string is a string at every use site: it can be read, indexed,
  // compared and passed wherever text is expected. Only ownership and cleanup
  // ask the more specific question below.
  bool is_string() const {
    return kind_ == TypeKind::String || kind_ == TypeKind::OwnedString;
  }
  bool is_owned_string() const { return kind_ == TypeKind::OwnedString; }
  // A boxed `@Nullable` scalar. Recognised by the shape the factory above builds,
  // because the box is a compiler-created struct with no declaration in source.
  bool is_nullable_scalar() const;
  // The `value` half of a nullable scalar, or an invalid type for anything else.
  Type nullable_value_type() const;
  // The canonical `Result<T, E>`: the source-declared enum the standard library
  // declares and the language's own error paths share. There is no built-in box,
  // so the answer is the enum's own name.
  bool is_result() const;
  // The payload `Ok` carries, and the payload `Err` carries.
  Type result_value_type() const;
  Type result_error_type() const;
  // The canonical `Option<T>`: the source-declared enum with `Some` and `None`
  // variants. Used by explicit propagation to return absence without an error.
  bool is_option() const;
  // The payload `Some` carries.
  Type option_value_type() const;
  bool is_char() const { return kind_ == TypeKind::Char; }
  bool is_f32() const { return kind_ == TypeKind::F32; }
  bool is_f64() const { return kind_ == TypeKind::F64; }
  bool is_u64() const { return kind_ == TypeKind::U64; }
  bool is_f16() const { return kind_ == TypeKind::F16; }
  bool is_ternary() const { return kind_ == TypeKind::Ternary; }
  // A custom float: a bit pattern of its width that converts to and from a
  // standard float, without being one.
  bool is_custom_float() const {
    return kind_ == TypeKind::F4 || kind_ == TypeKind::F8 ||
           kind_ == TypeKind::F12 || kind_ == TypeKind::F24;
  }
  bool is_unsigned_float() const {
    return kind_ == TypeKind::UF4 || kind_ == TypeKind::UF8 ||
           kind_ == TypeKind::UF12 || kind_ == TypeKind::UF16 ||
           kind_ == TypeKind::UF24;
  }
  bool is_quantized_float() const {
    return is_custom_float() || is_unsigned_float();
  }
  // A width that is not a whole number of bytes: such a value still occupies
  // whole bytes on its own, and an array of it packs densely.
  bool is_odd_width() const {
    return is_ternary() || kind_ == TypeKind::I4 || kind_ == TypeKind::U4 ||
           kind_ == TypeKind::I12 || kind_ == TypeKind::U12;
  }
  bool is_quantized() const { return is_odd_width() || is_quantized_float(); }
  // The sub-byte widths an array packs densely: two `int4`/`uint4` per byte and
  // four `t1` per byte. A lone value still occupies a whole byte.
  bool is_bit_packed_element() const {
    return is_ternary() || kind_ == TypeKind::I4 || kind_ == TypeKind::U4;
  }
  // Bits one packed element occupies inside the byte that holds it.
  int packed_bit_width() const { return is_ternary() ? 2 : 4; }
  // The exponent width a quantized float reserves. `float16` is IEEE binary16,
  // so it never takes the minifloat path.
  int minifloat_exponent_bits() const {
    switch (kind_) {
      case TypeKind::F4:
      case TypeKind::UF4: return 2;
      case TypeKind::F8:
      case TypeKind::UF8: return 4;
      case TypeKind::F12:
      case TypeKind::UF12: return 5;
      case TypeKind::UF16: return 6;
      case TypeKind::F24:
      case TypeKind::UF24: return 8;
      default: return 0;
    }
  }
  bool minifloat_has_sign() const { return !is_unsigned_float(); }
  bool is_array() const { return kind_ == TypeKind::Array; }
  bool is_dynamic_array() const { return kind_ == TypeKind::DynamicArray; }
  bool is_owned_array() const { return kind_ == TypeKind::OwnedArray; }
  bool is_owned_pointer() const { return kind_ == TypeKind::OwnedPointer; }
  bool is_shared_pointer() const { return kind_ == TypeKind::SharedPointer; }
  bool is_array_view() const { return kind_ == TypeKind::ArrayView; }
  bool is_pointer() const {
    return kind_ == TypeKind::Pointer || kind_ == TypeKind::OwnedPointer ||
           kind_ == TypeKind::SharedPointer;
  }
  bool is_readonly_reference() const;
  bool is_managed_pointer() const { return kind_ == TypeKind::ManagedPointer; }
  // An owned pointer that names the runtime resource domain responsible for
  // releasing it (file, socket, mutex, mapping or secure). The domain travels
  // with the type so construction, moves and destruction all see it.
  bool is_resource_pointer() const;
  const std::string& resource_domain() const;
  bool is_tuple() const { return kind_ == TypeKind::Tuple; }
  bool is_struct() const { return kind_ == TypeKind::Struct; }
  // `@repr(C)`: the struct's fields are stored in declaration order with the C
  // ABI's padding, so its bytes are the ones a C declaration of the same fields
  // would produce.
  bool is_repr_c() const;
  void set_repr_c(bool repr_c);
  bool is_enum() const { return kind_ == TypeKind::Enum; }
  bool is_adt() const { return kind_ == TypeKind::Adt; }
  bool is_associated_type() const { return kind_ == TypeKind::AssociatedType; }
  const std::string& associated_owner() const;
  const std::string& associated_member() const;
  // The declared name of an enum type, stored where a struct keeps its own.
  const std::string& enum_name() const;
  const std::string& adt_name() const { return struct_name(); }
  const std::vector<AdtVariant>& adt_variants() const;
  bool has_type_arguments() const;
  const std::string& generic_base_name() const;
  const std::vector<Type>& type_arguments() const;
  bool is_soa() const { return kind_ == TypeKind::Soa; }
  // The struct whose field set this SoA presents.
  Type soa_element() const { return is_soa() ? element_type() : Type::error(); }
  bool is_task() const { return kind_ == TypeKind::Task; }
  bool is_channel() const { return kind_ == TypeKind::Channel; }
  bool is_stream() const { return kind_ == TypeKind::Stream; }
  bool is_async_mutex() const { return kind_ == TypeKind::AsyncMutex; }
  bool is_async_semaphore() const { return kind_ == TypeKind::AsyncSemaphore; }
  bool is_function() const { return kind_ == TypeKind::Function; }
  bool is_any_function() const;
  bool is_c_function_pointer() const {
    return kind_ == TypeKind::Pointer && element_type().is_function();
  }
  // An unqualified `ptr void` is an opaque FFI handle (such as Win32 `HWND`,
  // `HDC`, `HINSTANCE`, or `LPVOID`): `void` cannot be allocated by CDMM, so
  // it travels as a trivial unowned pointer value without automatic deallocation.
  bool is_opaque_void_pointer() const {
    return kind_ == TypeKind::Pointer && !is_owned_pointer() &&
           !is_shared_pointer() && element_type().is_void();
  }
  bool is_unowned_ffi_pointer() const {
    return is_c_function_pointer() || is_opaque_void_pointer();
  }
  // The type of one message in a channel or stream, or an invalid type for
  // anything else.
  Type message_type() const {
    return (is_channel() || is_stream()) ? element_type() : Type::error();
  }
  // True for the element types a message can carry. A message travels as its
  // 64-bit representation, so the payload has to fit in one word and must not
  // own storage the queue would then have to release. An `owned` or `shared`
  // pointer owns the block it names, so it is refused even though both are
  // pointer kinds; a raw or managed pointer does not own anything.
  static bool is_message_element(const Type& type) {
    const bool unowned_pointer =
        type.is_pointer() && !type.is_owned_pointer() &&
        !type.is_shared_pointer();
    return type.is_integer() || type.is_bool() || type.is_float() ||
           unowned_pointer || type.is_managed_pointer();
  }

  bool is_signed_integer() const {
    return kind_ == TypeKind::Int || kind_ == TypeKind::I8 ||
           kind_ == TypeKind::I16 || kind_ == TypeKind::I32 ||
           kind_ == TypeKind::I64 || kind_ == TypeKind::I4 ||
           kind_ == TypeKind::I12 || kind_ == TypeKind::I24 ||
           kind_ == TypeKind::Ternary;
  }

  bool is_unsigned_integer() const {
    return kind_ == TypeKind::U8 || kind_ == TypeKind::U16 ||
           kind_ == TypeKind::U32 || kind_ == TypeKind::U64 ||
           kind_ == TypeKind::U4 || kind_ == TypeKind::U12 ||
           kind_ == TypeKind::U24;
  }

  // An enum is integer-backed: it compares, switches and prints as its value.
  // The enum kind is kept for diagnostics and exhaustiveness, not to make the
  // value unreadable as the integer it is.
  bool is_integer() const {
    return is_signed_integer() || is_unsigned_integer() || is_enum();
  }

  bool is_float() const {
    return kind_ == TypeKind::F32 || kind_ == TypeKind::F64 ||
           kind_ == TypeKind::F16;
  }

  // Numeric covers quantized values too: they compare and convert, but only the
  // standard floats take arithmetic (a quantized float's bit pattern does not
  // add), which is why `has_arithmetic()` asks separately.
  bool is_numeric() const {
    return is_integer() || is_float() || is_quantized_float() || is_ternary();
  }

  bool has_arithmetic() const {
    return is_integer() || is_float();
  }

  bool is_int() const {
    return kind_ == TypeKind::Int || kind_ == TypeKind::I64;
  }

  int bit_width() const {
    switch (kind_) {
      case TypeKind::Bool: return 1;
      case TypeKind::I8:
      case TypeKind::U8: return 8;
      case TypeKind::I16:
      case TypeKind::U16:
      case TypeKind::F16:
      case TypeKind::UF16: return 16;
      case TypeKind::I32:
      case TypeKind::U32:
      case TypeKind::F32:
      case TypeKind::Char: return 32;
      case TypeKind::Int:
      case TypeKind::I64:
      case TypeKind::Enum:
      case TypeKind::U64:
      case TypeKind::F64: return 64;
      case TypeKind::I4:
      case TypeKind::U4:
      case TypeKind::F4:
      case TypeKind::UF4: return 4;
      case TypeKind::F8:
      case TypeKind::UF8: return 8;
      case TypeKind::I12:
      case TypeKind::U12:
      case TypeKind::F12:
      case TypeKind::UF12: return 12;
      case TypeKind::I24:
      case TypeKind::U24:
      case TypeKind::F24:
      case TypeKind::UF24: return 24;
      case TypeKind::Ternary: return 2;
      default: return 0;
    }
  }

  Type element_type() const;
  std::size_t array_length() const;
  // Empty unless this is a fixed array whose length is still a generic value
  // parameter name.
  const std::string& array_length_symbol() const;
  bool is_symbolic_array() const;
  const std::vector<Type>& tuple_elements() const;
  const std::string& struct_name() const;
  const std::vector<std::pair<std::string, Type>>& struct_fields() const;
  const std::vector<Type>& function_parameters() const;
  Type function_return_type() const;

  std::string to_string() const;
  std::string mangle() const;

  friend bool operator==(const Type& lhs, const Type& rhs);
  friend bool operator!=(const Type& lhs, const Type& rhs) { return !(lhs == rhs); }

 private:
  TypeKind kind_ = TypeKind::Error;
  std::shared_ptr<TypeData> data_;
};

struct AdtVariant {
  std::string name;
  int tag = 0;
  std::vector<Type> payload_types;

  bool has_payload() const { return !payload_types.empty(); }
  Type payload_type() const {
    if (payload_types.empty()) return Type::void_type();
    if (payload_types.size() == 1) return payload_types.front();
    return Type::tuple_type(payload_types);
  }
};

struct TypeData {
  Type element_type;
  // Set on a `TypeKind::Pointer` that is a `readonly T&` reference rather than
  // a raw pointer. Defaults to false so every existing pointer type is unchanged.
  bool readonly_reference = false;
  std::size_t length = 0;
  // Non-empty for a fixed array whose length is a generic value parameter name.
  std::string length_symbol;
  std::vector<Type> tuple_elements;
  std::string struct_name;
  std::vector<std::pair<std::string, Type>> struct_fields;
  bool repr_c = false;
  std::string resource_domain;
  std::vector<Type> function_parameters;
  Type function_return_type;
  bool any_function = false;
  std::vector<AdtVariant> adt_variants;
  std::string generic_base_name;
  std::vector<Type> type_arguments;
  // Associated-type projection owner and member (`T::Item` -> owner "T",
  // member "Item").
  std::string associated_owner;
  std::string associated_member;
};

Type parse_type_name(std::string_view spelling);

// True when storage of this type can live in an arena: every leaf is plain data
// and every pointer names another payload of the same kind, so a bulk release
// needs no destructor and no collector root. A recursive struct is eligible -
// its own pointer fields are the reason a linked list or a tree can be built in
// one chunk - while owned text, containers, shared and managed references and
// resource handles all need a release an arena cannot describe.
bool arena_eligible_payload(const Type& type);

// The declared fields of every struct a program names, keyed by the struct's
// name. A struct value carries its own fields, but a *field* that names another
// struct keeps nothing but that name, so an analysis that walks a type graph by
// name needs this catalog to descend through it.
using StructFieldTable =
    std::unordered_map<std::string, std::vector<std::pair<std::string, Type>>>;

// True when `type`'s aggregate can close a cycle that deterministic release
// cannot break: a loop of owning edges with a reference count somewhere on it.
// A loop of unique owners is not a cycle - the closing edge would give the object
// a second owner, which no well-formed program can write - so a tree of
// `owned ptr` fields stays a tree. A borrow, a weak reference, a raw pointer and
// an array view do not keep their target alive at all, and a collector-managed
// pointer leaves the cycle to the collector.
//
// This is a property of the type, not of a program's runtime graph: it says the
// shape *allows* a cycle, which is the strongest statement the type alone can
// make before the program runs. Detecting that a particular graph does close one
// is a flow-sensitive question this predicate deliberately does not answer.
bool is_structurally_cyclic(const Type& type, const StructFieldTable& table);

// True when destroying a value of this type means destroying its fields rather
// than returning one block: a struct whose fields are owned or shared pointers, and
// nothing else that owns storage. Recursive structures are the reason the
// distinction exists - the release of a node is the release of the node's own
// pointer fields plus the node's block, and the same sentence describes its child.
// A payload that also holds text, an array, a container or a resource handle keeps
// the field walk its literal registered, so it answers false here.
bool aggregate_owns_pointer_fields(const Type& type, const StructFieldTable& table);

}  // namespace nirq
