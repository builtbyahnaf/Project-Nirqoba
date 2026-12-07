import io

path = "compiler/lib/Lowering/TirToMlir.cpp"
text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")


def sub(old, new):
    global text
    assert text.count(old) == 1, old[:110]
    text = text.replace(old, new, 1)


# 1. A catalog-driven walk: the declared field types carry the ownership the
#    erased struct layout no longer does.
sub("""static void collect_shared_reference_offsets(const Type& type, uint64_t base,
                                             std::vector<uint64_t>& offsets) {""",
    """// The struct layout a value carries has its pointer ownership erased: a
// `shared ptr T` field and a raw `T*` field have the same physical word. The
// catalog the checker published keeps the declared types, so a walk that needs to
// know which words hold a count reads the catalog for aggregate fields and the
// value's own type for everything else.
static void collect_catalog_shared_offsets(const Type& type,
                                           const StructFieldTable& table,
                                           uint64_t base,
                                           std::vector<uint64_t>& offsets) {
  const Type& resolved = type;
  if (resolved.is_shared_pointer()) {
    offsets.push_back(base);
    return;
  }
  if (resolved.is_array()) {
    const uint64_t stride = type_size(resolved.element_type());
    for (std::size_t index = 0; index < resolved.array_length(); ++index)
      collect_catalog_shared_offsets(resolved.element_type(), table,
                                     base + index * stride, offsets);
    return;
  }
  if (!resolved.is_struct() && !resolved.is_tuple()) return;
  const auto found = table.find(resolved.struct_name());
  if (found == table.end() || found->second.empty()) {
    collect_shared_reference_offsets(resolved, base, offsets);
    return;
  }
  uint64_t field_offset = 0;
  for (const std::pair<std::string, Type>& field : found->second) {
    const uint64_t alignment = type_alignment(field.second);
    field_offset = (field_offset + alignment - 1) & ~(alignment - 1);
    collect_catalog_shared_offsets(field.second, table, base + field_offset,
                                   offsets);
    field_offset += type_size(field.second);
  }
}

static void collect_shared_reference_offsets(const Type& type, uint64_t base,
                                             std::vector<uint64_t>& offsets) {""")

# 2. The translator keeps a view of the catalog.
sub("""  std::unordered_map<int, Type> struct_field_addresses_;""",
    """  std::unordered_map<int, Type> struct_field_addresses_;
  // The declared field types of every struct in the program. Aggregate layouts in
  // TIR have their pointer ownership erased, so a store through a field address or
  // a collected payload's reference counts are read from here.
  const StructFieldTable* struct_types_ = nullptr;""")

sub("""                     std::unordered_map<std::string, PayloadTeardowns>
                         payload_field_releases)""",
    """                     std::unordered_map<std::string, PayloadTeardowns>
                         payload_field_releases,
                     const StructFieldTable* struct_types)""")

sub("""        payload_field_releases_(std::move(payload_field_releases)),""",
    """        payload_field_releases_(std::move(payload_field_releases)),
        struct_types_(struct_types),""")

sub("""        std::move(selection.activation_sites), std::move(collector_sites),
        serves_from_caller, payload_field_releases);""",
    """        std::move(selection.activation_sites), std::move(collector_sites),
        serves_from_caller, payload_field_releases, struct_types);""")

# 3. A field address records the declared field type, so the overwrite protocol
#    knows a shared field from a raw one.
sub("""        if (!op.operand.is_valid() && op.result.is_valid() &&
            (base_pointee.is_struct() || base_pointee.is_tuple()))
          struct_field_addresses_.emplace(op.result.id, op.result.type);""",
    """        if (!op.operand.is_valid() && op.result.is_valid() &&
            (base_pointee.is_struct() || base_pointee.is_tuple())) {
          Type field_type = op.result.type;
          if (struct_types_ != nullptr && base_pointee.is_struct() &&
              op.field_index >= 0) {
            const auto entry =
                struct_types_->find(base_pointee.struct_name());
            if (entry != struct_types_->end() &&
                static_cast<std::size_t>(op.field_index) < entry->second.size())
              field_type = entry->second[op.field_index].second;
          }
          struct_field_addresses_.emplace(op.result.id, field_type);
        }""")

# 4. The collected payload's reference counts come from the catalog too, and the
#    debug probe goes.
sub("""            std::vector<uint64_t> shared_offsets;
            collect_shared_reference_offsets(payload, 0, shared_offsets);""",
    """            std::vector<uint64_t> shared_offsets;
            if (struct_types_ != nullptr)
              collect_catalog_shared_offsets(payload, *struct_types_, 0,
                                             shared_offsets);
            else
              collect_shared_reference_offsets(payload, 0, shared_offsets);""")

lines = text.split("\n")
lines = [line for line in lines if "[dbg] payload=" not in line]
text = "\n".join(lines)

io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))
print("catalog threaded")
