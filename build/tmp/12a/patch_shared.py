import io


def patch(path, pairs):
    text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")
    for old, new in pairs:
        assert text.count(old) == 1, (path, old[:90])
        text = text.replace(old, new, 1)
    io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))


# --- Sema: shared storage may hold a payload with destructible fields -------
patch("compiler/lib/Sema/TypeChecker.cpp", [
    ("""    const Type payload_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    if (requires_deterministic_cleanup(payload_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "shared allocations cannot contain '" + payload_type.to_string() +
              "': the final release frees storage without running field destruction");
      return Type::error();
    }
    return Type::pointer_type(payload_type);""",
     """    const Type payload_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    // A shared allocation's final release is the one release of that storage, so
    // the fields it holds are destroyed there. The lowering registers one teardown
    // per destructible field with the runtime, and the last release runs them
    // before it frees the block - a shared payload may therefore carry anything a
    // stack local may.
    return Type::pointer_type(payload_type);"""),
])

# --- runtime: a registry of field teardowns per shared payload --------------
patch("runtime/include/nirqoba/runtime/allocator.h", [
    ("""int32_t nrq_memory_shared_release(void* pointer);""",
     """int32_t nrq_memory_shared_release(void* pointer);

// Registers one field teardown for a shared payload. `context` uses the same
// encoding the arena and pool registries use (the field's pointer word with the
// release kind in the three low bits), so one destructor reads it and nothing
// crosses the boundary as a function pointer.
//
// The record is consumed by the payload's final release, which is the only release
// that frees the storage: a release that merely decrements the count leaves the
// fields alone, because another owner still reads them. Returns one when the record
// was made, zero when the payload or context is null.
int32_t nrq_memory_shared_register_teardown(void* object, void* context);"""),
])
print("sema and header patched")
