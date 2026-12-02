// DataLayout.h — the single description of how Nirqoba values are laid out in
// memory. Both the lowering and the `--emit=layout` report read it, so the
// offsets the compiler generates and the offsets it reports cannot disagree.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "nirqoba/Common/Type.h"

namespace nirq {

namespace tir {
class Module;
}

// Byte size and alignment of a value of this type.
uint64_t type_size(const Type& type);
uint64_t type_alignment(const Type& type);

// Tagged-union layout metrics for an algebraic data type:
// `{ i32 tag, [unit_count x unit(max_payload_align)] payload }`.
struct AdtUnionMetrics {
  uint64_t payload_offset = 0;
  uint64_t max_payload_size = 0;
  uint64_t max_payload_align = 1;
  uint64_t unit_count = 0;
  uint64_t total_size = 4;
  uint64_t alignment = 4;
};
AdtUnionMetrics compute_adt_layout(const Type& adt_type);
uint64_t adt_payload_offset(const Type& adt_type);

// Nirqoba aggregates are layout-private: the language has no FFI, `sizeof`,
// unions or type punning, so no code the compiler does not lower itself can
// observe a struct's byte layout. Fields are therefore stored widest-alignment
// first (declaration order breaking ties), which removes interior padding and
// keeps wide fields on naturally aligned offsets.
std::vector<std::size_t> aggregate_physical_order(const Type& type);

// Declaration index -> index of the same field in the physical layout. Every
// address the lowering computes indexes the aggregate with this value, whether
// the aggregate was named directly or reached through a pointer: the stored type
// is in physical order, so the declaration index is never the GEP index.
int aggregate_physical_index(const Type& type, int declaration_index);

// Physical index -> declaration index, i.e. the inverse of the above.
int aggregate_declaration_index(const Type& type, std::size_t physical_index);

// Visits every field of the aggregate in physical layout order.
void for_each_field_in_layout_order(const Type& type,
                                    const std::function<void(const Type&)>& visit);

struct FieldLayout {
  std::string name;
  Type type;
  uint64_t offset = 0;
  uint64_t size = 0;
  uint64_t alignment = 1;
};

struct AggregateLayout {
  std::string name;
  uint64_t size = 0;
  uint64_t alignment = 1;
  // `padding` is `interior_padding + trailing_padding`. The split matters: an
  // interior gap is waste that ordering could remove, while trailing padding is
  // what makes the stride a multiple of the alignment and is unavoidable.
  uint64_t padding = 0;
  uint64_t interior_padding = 0;
  uint64_t trailing_padding = 0;
  // Cache lines the value can touch, and how many fields begin past the first
  // line. Both are what a hot/cold decision would have to improve.
  uint64_t cache_lines = 0;
  uint64_t fields_beyond_first_line = 0;
  // What the same fields would have cost in declaration order, so the padding
  // eliminated by the physical order is visible in the report.
  uint64_t declaration_size = 0;
  std::vector<FieldLayout> fields;
};

// One column of a `soa<T>` container.
struct SoaColumn {
  std::string name;
  Type type;
  // Position of this column among the container's columns, in physical field
  // order. Byte offsets depend on the element count, so they are derived rather
  // than stored: base_bytes(column, count) = index_in_bytes(column) * count.
  uint64_t index_in_bytes = 0;
  uint64_t element_bytes = 0;
  uint64_t alignment = 1;
};

// Layout of a `soa<T>` container, which is the only place column arithmetic is
// defined. The payload is one contiguous column per field, so:
//
//   column_base(count, c)  = payload + c.index_in_bytes * count
//   column_element(c, i)   = column_base(count, c) + i * c.element_bytes
//   payload_bytes(count)   = count * element_bytes
//
// `element_bytes` is the sum of the field sizes, i.e. the size of one logical
// element spread across the columns, and `index_in_bytes` is the running sum of
// the earlier columns' element sizes.
struct SoaLayout {
  std::string name;
  uint64_t element_bytes = 0;
  uint64_t alignment = 1;
  std::vector<SoaColumn> columns;
  // Bytes the payload needs for `count` elements.
  uint64_t payload_bytes(uint64_t count) const { return count * element_bytes; }
};

// Column layout of a `soa<T>`. `soa_type` must satisfy `is_soa()`.
SoaLayout describe_soa(const Type& soa_type);

// Layout of a struct or tuple: field offsets and sizes in physical order plus
// the bytes wasted on padding.
AggregateLayout describe_aggregate(const Type& type);

// Human-readable layout report for every aggregate the module mentions,
// including how many elements of each type fit in a 64-byte x86-64 cache line.
std::string print_data_layout(const tir::Module& module);

}  // namespace nirq
