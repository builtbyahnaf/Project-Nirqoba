// DataLayout.cpp — how Nirqoba values are laid out in memory, shared by the
// lowering and the `--emit=layout` report.

#include "nirqoba/Lowering/DataLayout.h"

#include <algorithm>
#include <set>
#include <sstream>
#include <utility>

#include "nirqoba/TIR/IR.h"

namespace nirq {

namespace {

// Collects every struct and ADT type reachable from `type`, nested ones included.
void collect_struct_types(const Type& type, std::vector<Type>& found,
                          std::set<std::string>& seen,
                          std::vector<Type>& adts,
                          std::set<std::string>& seen_adts) {
  if (!type.is_valid()) return;
  if (type.is_array()) {
    collect_struct_types(type.element_type(), found, seen, adts, seen_adts);
    return;
  }
  if (type.is_struct()) {
    if (!seen.insert(type.struct_name()).second) return;
    found.push_back(type);
    for (const auto& field : type.struct_fields()) {
      collect_struct_types(field.second, found, seen, adts, seen_adts);
    }
    return;
  }
  if (type.is_adt()) {
    if (!seen_adts.insert(type.adt_name()).second) return;
    adts.push_back(type);
    for (const AdtVariant& variant : type.adt_variants()) {
      if (variant.has_payload()) {
        collect_struct_types(variant.payload_type(), found, seen, adts, seen_adts);
      }
    }
    return;
  }
  if (type.is_tuple()) {
    for (const Type& field : type.tuple_elements()) {
      collect_struct_types(field, found, seen, adts, seen_adts);
    }
  }
}

}  // namespace

AdtUnionMetrics compute_adt_layout(const Type& adt_type) {
  AdtUnionMetrics metrics;
  if (!adt_type.is_adt()) return metrics;
  for (const AdtVariant& variant : adt_type.adt_variants()) {
    if (!variant.has_payload()) continue;
    const Type payload = variant.payload_type();
    const uint64_t psize = type_size(payload);
    const uint64_t palign = std::max<uint64_t>(1, type_alignment(payload));
    metrics.max_payload_size = std::max(metrics.max_payload_size, psize);
    metrics.max_payload_align = std::max(metrics.max_payload_align, palign);
  }
  if (metrics.max_payload_size == 0) {
    metrics.alignment = 4;
    metrics.total_size = 4;
    return metrics;
  }
  metrics.alignment = std::max<uint64_t>(4, metrics.max_payload_align);
  metrics.payload_offset =
      (4 + metrics.max_payload_align - 1) & ~(metrics.max_payload_align - 1);
  metrics.unit_count =
      (metrics.max_payload_size + metrics.max_payload_align - 1) /
      metrics.max_payload_align;
  const uint64_t union_bytes = metrics.unit_count * metrics.max_payload_align;
  metrics.total_size =
      ((metrics.payload_offset + union_bytes) + metrics.alignment - 1) &
      ~(metrics.alignment - 1);
  return metrics;
}

uint64_t adt_payload_offset(const Type& adt_type) {
  return compute_adt_layout(adt_type).payload_offset;
}

uint64_t type_alignment(const Type& type) {
  if (type.is_adt()) return compute_adt_layout(type).alignment;
  // A container value is one pointer to its payload block, so it occupies and
  // aligns like a pointer, not like its element struct.
  if (type.is_soa()) return sizeof(void*);
  // {buffer, length, capacity} is three pointer-aligned words.
  if (type.is_dynamic_array()) return 8;
  // A task handle, a queue handle and a coroutine lock are each one opaque
  // pointer to runtime state, so they occupy and align like a pointer.
  if (type.is_pointer() || type.is_managed_pointer() || type.is_string() ||
      type.is_owned_array() || type.is_array_view() || type.is_task() ||
      type.is_channel() || type.is_stream() || type.is_async_mutex() ||
      type.is_async_semaphore() || type.is_function())
    return 8;
  if (type.is_array()) return type_alignment(type.element_type());
  if (type.is_struct() || type.is_tuple()) {
    uint64_t alignment = 1;
    if (type.is_struct()) {
      for (const auto& field : type.struct_fields())
        alignment = std::max(alignment, type_alignment(field.second));
    } else {
      for (const Type& field : type.tuple_elements())
        alignment = std::max(alignment, type_alignment(field));
    }
    return alignment;
  }
  if (type.is_float()) {
    if (type.is_f32()) return 4;
    if (type.is_f64()) return 8;
    if (type.is_f16()) return 2;
    return 1;
  }
  if (type.is_ternary()) return 1;
  if (type.is_quantized_float()) {
    // A minifloat is lowered to an LLVM integer of its width, so its
    // alignment follows the same power-of-two rounding: i4/i8 -> 1, i12/i16
    // -> 2, and i24 -> 4 even though its store size is 3.
    const int width = type.bit_width();
    if (width >= 24) return 4;
    if (width >= 9) return 2;
    return 1;
  }
  if (type.is_integer() || type.is_char()) {
    const int width = type.bit_width();
    // LLVM rounds a 24-bit scalar's alloc size and alignment up to 4 bytes.
    if (width == 24) return 4;
    return std::max<uint64_t>(1, std::min<uint64_t>(8, (width + 7) / 8));
  }
  return 1;
}

std::vector<std::size_t> aggregate_physical_order(const Type& type) {
  std::vector<std::size_t> order;
  const std::size_t field_count = type.is_struct()
      ? type.struct_fields().size()
      : (type.is_tuple() ? type.tuple_elements().size() : 0);
  order.resize(field_count);
  for (std::size_t index = 0; index < field_count; ++index) order[index] = index;
  // `@repr(C)` is the one aggregate whose byte layout C defines: the fields keep
  // declaration order and the ABI's padding, so there is nothing to sort.
  if (type.is_repr_c()) return order;
  std::vector<uint64_t> alignments;
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields()) {
      alignments.push_back(type_alignment(field.second));
    }
  } else if (type.is_tuple()) {
    for (const Type& field : type.tuple_elements()) {
      alignments.push_back(type_alignment(field));
    }
  } else {
    return order;
  }
  std::stable_sort(order.begin(), order.end(), [&](std::size_t lhs, std::size_t rhs) {
    return alignments[lhs] > alignments[rhs];
  });
  return order;
}

int aggregate_physical_index(const Type& type, int declaration_index) {
  if (declaration_index < 0) return declaration_index;
  const std::vector<std::size_t> order = aggregate_physical_order(type);
  for (std::size_t physical = 0; physical < order.size(); ++physical) {
    if (order[physical] == static_cast<std::size_t>(declaration_index)) {
      return static_cast<int>(physical);
    }
  }
  return declaration_index;
}

int aggregate_declaration_index(const Type& type, std::size_t physical_index) {
  const std::vector<std::size_t> order = aggregate_physical_order(type);
  if (physical_index >= order.size()) return static_cast<int>(physical_index);
  return static_cast<int>(order[physical_index]);
}

void for_each_field_in_layout_order(const Type& type,
                                    const std::function<void(const Type&)>& visit) {
  const std::vector<std::size_t> order = aggregate_physical_order(type);
  for (std::size_t physical : order) {
    if (type.is_struct()) {
      visit(type.struct_fields()[physical].second);
    } else {
      visit(type.tuple_elements()[physical]);
    }
  }
}

uint64_t type_size(const Type& type) {
  if (type.is_adt()) return compute_adt_layout(type).total_size;
  // A container value is one pointer to its payload block, so it occupies and
  // aligns like a pointer, not like its element struct.
  if (type.is_soa()) return sizeof(void*);
  // One buffer pointer plus a length and a capacity, both 64-bit.
  if (type.is_dynamic_array()) return 24;
  if (type.is_pointer() || type.is_managed_pointer() || type.is_string() ||
      type.is_task() || type.is_channel() || type.is_stream() ||
      type.is_async_mutex() || type.is_async_semaphore())
    return 8;
  if (type.is_owned_array() || type.is_array_view() || type.is_function()) return 16;
  // A sub-byte element packs densely: two `int4`/`uint4` per byte, four `t1` per
  // byte, and the last byte holds the remaining bits. Any other element keeps
  // its own stride, so `int12[3]` is six bytes.
  if (type.is_array()) {
    if (type.element_type().is_bit_packed_element()) {
      const uint64_t bits = static_cast<uint64_t>(type.array_length()) *
                            static_cast<uint64_t>(type.element_type().packed_bit_width());
      return (bits + 7) / 8;
    }
    return type.array_length() * type_size(type.element_type());
  }
  if (type.is_struct() || type.is_tuple()) {
    uint64_t size = 0;
    uint64_t aggregate_alignment = 1;
    for_each_field_in_layout_order(type, [&](const Type& field_type) {
      const uint64_t alignment = type_alignment(field_type);
      aggregate_alignment = std::max(aggregate_alignment, alignment);
      size = (size + alignment - 1) & ~(alignment - 1);
      size += type_size(field_type);
    });
    return (size + aggregate_alignment - 1) & ~(aggregate_alignment - 1);
  }
  if (type.is_float()) {
    if (type.is_f32()) return 4;
    if (type.is_f64()) return 8;
    if (type.is_f16()) return 2;
    // A quantized float is a bit pattern: it occupies enough bytes for its width.
    return std::max<uint64_t>(1, (type.bit_width() + 7) / 8);
  }
  if (type.is_quantized_float()) {
    // LLVM's alloc size for i24 is 4 bytes even though its store size is 3.
    if (type.bit_width() == 24) return 4;
    return std::max<uint64_t>(1, (type.bit_width() + 7) / 8);
  }
  if (type.is_bool()) return 1;
  if (type.is_integer() || type.is_char()) {
    if (type.bit_width() == 24) return 4;
    return std::max<uint64_t>(1, (type.bit_width() + 7) / 8);
  }
  return 0;
}

AggregateLayout describe_aggregate(const Type& type) {
  AggregateLayout layout;
  layout.name = type.is_struct() ? type.struct_name() : "tuple";
  layout.size = type_size(type);
  layout.alignment = type_alignment(type);
  const std::vector<std::size_t> order = aggregate_physical_order(type);
  const bool is_struct = type.is_struct();
  uint64_t offset = 0;
  uint64_t used = 0;
  uint64_t interior_padding = 0;
  for (std::size_t physical = 0; physical < order.size(); ++physical) {
    const std::size_t declaration = order[physical];
    FieldLayout field;
    if (is_struct) {
      field.name = type.struct_fields()[declaration].first;
      field.type = type.struct_fields()[declaration].second;
    } else {
      field.name = "." + std::to_string(declaration);
      field.type = type.tuple_elements()[declaration];
    }
    field.alignment = type_alignment(field.type);
    const uint64_t aligned = (offset + field.alignment - 1) & ~(field.alignment - 1);
    interior_padding += aligned - offset;
    offset = aligned;
    field.offset = offset;
    if (offset >= 64) ++layout.fields_beyond_first_line;
    field.size = type_size(field.type);
    offset += field.size;
    used += field.size;
    layout.fields.push_back(std::move(field));
  }
  layout.interior_padding = interior_padding;
  layout.trailing_padding = layout.size > used + interior_padding
                                ? layout.size - used - interior_padding
                                : 0;
  layout.padding = layout.interior_padding + layout.trailing_padding;
  layout.cache_lines = layout.size == 0 ? 0 : (layout.size + 63) / 64;

  // Same fields, declaration order: the difference is the padding the physical
  // order removed.
  uint64_t declaration_size = 0;
  uint64_t declaration_alignment = 1;
  auto append_declared = [&](const Type& field_type) {
    const uint64_t alignment = type_alignment(field_type);
    declaration_alignment = std::max(declaration_alignment, alignment);
    declaration_size = (declaration_size + alignment - 1) & ~(alignment - 1);
    declaration_size += type_size(field_type);
  };
  if (is_struct) {
    for (const auto& field : type.struct_fields()) append_declared(field.second);
  } else {
    for (const Type& field : type.tuple_elements()) append_declared(field);
  }
  layout.declaration_size =
      (declaration_size + declaration_alignment - 1) & ~(declaration_alignment - 1);
  return layout;
}

SoaLayout describe_soa(const Type& soa_type) {
  SoaLayout layout;
  const Type element = soa_type.soa_element();
  if (!element.is_struct()) return layout;
  layout.name = element.struct_name();
  // The column order is the struct's physical field order, so a container and an
  // array of the same struct agree on which field comes first. Offsets accumulate
  // in element bytes and nothing here depends on the element count.
  uint64_t running_bytes = 0;
  for (const std::size_t declaration : aggregate_physical_order(element)) {
    const auto& field = element.struct_fields()[declaration];
    SoaColumn column;
    column.name = field.first;
    column.type = field.second;
    column.element_bytes = type_size(field.second);
    column.alignment = type_alignment(field.second);
    column.index_in_bytes = running_bytes;
    running_bytes += column.element_bytes;
    layout.alignment = std::max(layout.alignment, column.alignment);
    layout.columns.push_back(std::move(column));
  }
  layout.element_bytes = running_bytes;
  return layout;
}

std::string print_data_layout(const tir::Module& module) {
  std::vector<Type> structs;
  std::set<std::string> seen;
  std::vector<Type> adts;
  std::set<std::string> seen_adts;
  for (const auto& function : module.functions()) {
    if (!function) continue;
    collect_struct_types(function->return_type(), structs, seen, adts, seen_adts);
    for (const auto& parameter : function->parameters()) {
      collect_struct_types(parameter.type, structs, seen, adts, seen_adts);
    }
    for (const auto& op : function->operations()) {
      collect_struct_types(op.result.type, structs, seen, adts, seen_adts);
      collect_struct_types(op.operand.type, structs, seen, adts, seen_adts);
      collect_struct_types(op.lhs.type, structs, seen, adts, seen_adts);
      collect_struct_types(op.rhs.type, structs, seen, adts, seen_adts);
      for (const auto& argument : op.arguments) {
        collect_struct_types(argument.type, structs, seen, adts, seen_adts);
      }
    }
  }

  std::ostringstream out;
  out << "// data layout: widest-alignment-first fields, natural alignment\n";
  // A module can mention a `soa<T>` without any struct value reaching it, and that
  // container still has a layout to report, so the empty-aggregate exit has to know
  // about it.
  bool any_soa = false;
  for (const auto& function : module.functions()) {
    if (!function) continue;
    if (function->return_type().is_soa()) { any_soa = true; break; }
    for (const auto& parameter : function->parameters())
      if (parameter.type.is_soa()) { any_soa = true; break; }
    if (any_soa) break;
  }
  if (structs.empty() && adts.empty() && !any_soa) {
    out << "// no aggregate types\n";
    return out.str();
  }
  for (const Type& type : structs) {
    const AggregateLayout layout = describe_aggregate(type);
    const uint64_t per_line = layout.size == 0 ? 0 : (64 + layout.size - 1) / layout.size;
    out << "struct " << layout.name << " {\n";
    out << "  size " << layout.size << " align " << layout.alignment
        << " padding " << layout.padding << " (interior " << layout.interior_padding
        << ", trailing " << layout.trailing_padding << ") cache-lines "
        << layout.cache_lines << " fields-beyond-line "
        << layout.fields_beyond_first_line << " elements_per_cache_line " << per_line
        << " declared " << layout.declaration_size << "\n";
    for (const FieldLayout& field : layout.fields) {
      out << "  " << field.name << " : " << field.type.to_string() << " @ " << field.offset
          << " (" << field.size << " bytes, align " << field.alignment << ")\n";
    }
    out << "}\n";
  }
  for (const Type& adt : adts) {
    const AdtUnionMetrics metrics = compute_adt_layout(adt);
    out << "adt " << adt.adt_name() << " {\n";
    out << "  size " << metrics.total_size << " align " << metrics.alignment
        << " tag @ 0 (4 bytes, align 4) payload @ " << metrics.payload_offset
        << " (" << (metrics.unit_count * metrics.max_payload_align)
        << " bytes, align " << metrics.max_payload_align << ")\n";
    for (const AdtVariant& variant : adt.adt_variants()) {
      out << "  " << variant.name << " tag " << variant.tag;
      if (variant.has_payload()) {
        const Type payload = variant.payload_type();
        out << " payload " << payload.to_string() << " (" << type_size(payload)
            << " bytes, align " << type_alignment(payload) << ")";
      } else {
        out << " (unit)";
      }
      out << "\n";
    }
    out << "}\n";
  }
  // SoA containers are reported in element units. A column's byte offset depends
  // on the element count, which the type does not carry, so the report states the
  // inputs of the formula rather than inventing a count.
  std::set<std::string> printed_soa;
  for (const auto& function : module.functions()) {
    if (!function) continue;
    std::vector<Type> soa_types;
    if (function->return_type().is_soa()) soa_types.push_back(function->return_type());
    for (const auto& parameter : function->parameters())
      if (parameter.type.is_soa()) soa_types.push_back(parameter.type);
    for (const Type& soa_type : soa_types) {
      const SoaLayout layout = describe_soa(soa_type);
      if (layout.columns.empty() || !printed_soa.insert(layout.name).second) continue;
      out << "soa " << layout.name << " element " << layout.element_bytes
          << " align " << layout.alignment << " columns " << layout.columns.size() << "\n";
      for (const SoaColumn& column : layout.columns) {
        out << "  " << column.name << " : " << column.type.to_string() << " index "
            << column.index_in_bytes << " (element " << column.element_bytes
            << " bytes, align " << column.alignment << ")" << "\n";
      }
    }
  }
  return out.str();
}

}  // namespace nirq
