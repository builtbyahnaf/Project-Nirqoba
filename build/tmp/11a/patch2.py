import io


def patch(path, pairs):
    text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")
    for old, new in pairs:
        assert text.count(old) == 1, (path, old[:90])
        text = text.replace(old, new, 1)
    io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))


# --- header -----------------------------------------------------------------
patch("runtime/include/nirqoba/runtime/gc.h", [
    ("""// Allocates a zero-initialized managed object. The trace callback visits only
// fields which contain managed references; scalar fields must not be visited.
// A null callback describes an object with no managed references.
void* nrq_gc_allocate(size_t bytes, nrq_gc_trace_fn trace);""",
     """// Allocates a zero-initialized managed object. The trace callback visits only
// fields which contain managed references; scalar fields must not be visited.
// A null callback describes an object with no managed references.
void* nrq_gc_allocate(size_t bytes, nrq_gc_trace_fn trace);
// Records which payload words hold a reference count. Marking walks managed
// references, so a count inside a collected object is not a traced edge: the
// object is the count's last owner, and the sweep drops it. Offsets are relative
// to the payload and must describe a pointer-sized word. Registering the same
// object twice replaces its table.
void nrq_gc_register_shared_fields(void* object, const size_t* offsets,
                                   size_t count);
// Number of live registrations. A registration is dropped when the object is
// reclaimed, so this is the direct measure of objects still awaiting a sweep.
size_t nrq_gc_shared_field_registrations(void);"""),
])

# --- implementation ---------------------------------------------------------
patch("runtime/src/gc.cpp", [
    ("""// Managed payloads are trivial or hold managed references, so a reclaimed span
// has nothing to run before it is reused. Keeping the operation named here makes
// the absence of a finalizer a deliberate contract rather than an omission.
inline void forget_object_storage(const ObjectRef&) {}""",
     """// Reference counts held by collector storage are registered per object, because
// a layout only describes traced edges and two payloads of the same geometry can
// differ in which words carry a count.
void release_registered_shared_fields(void* payload);

// A reclaimed payload has nothing to run before its span is reused, except the
// reference counts it still holds: sweeping the object makes the collector their
// last owner, so they are dropped here. Everything else is either a traced
// reference (the collector keeps it alive) or plain bytes.
inline void forget_object_storage(const ObjectRef& object) {
  release_registered_shared_fields(object_payload(object));
}

namespace {
struct SharedFieldRegistrations {
  std::mutex mutex;
  std::unordered_map<void*, std::vector<uint32_t>> fields;
};

SharedFieldRegistrations& shared_field_registrations() {
  static SharedFieldRegistrations registry;
  return registry;
}
}  // namespace

void nrq_gc_register_shared_fields(void* object, const size_t* offsets,
                                   size_t count) {
  if (object == nullptr || offsets == nullptr || count == 0) return;
  std::vector<uint32_t> narrowed;
  try {
    narrowed.reserve(count);
    for (size_t index = 0; index < count; ++index) {
      if (offsets[index] > UINT32_MAX) return;
      narrowed.push_back(static_cast<uint32_t>(offsets[index]));
    }
  } catch (...) {
    return;
  }
  SharedFieldRegistrations& registry = shared_field_registrations();
  std::lock_guard<std::mutex> lock(registry.mutex);
  registry.fields[object] = std::move(narrowed);
}

size_t nrq_gc_shared_field_registrations(void) {
  SharedFieldRegistrations& registry = shared_field_registrations();
  std::lock_guard<std::mutex> lock(registry.mutex);
  return registry.fields.size();
}

void release_registered_shared_fields(void* payload) {
  if (payload == nullptr) return;
  std::vector<uint32_t> offsets;
  {
    SharedFieldRegistrations& registry = shared_field_registrations();
    std::lock_guard<std::mutex> lock(registry.mutex);
    const auto found = registry.fields.find(payload);
    if (found == registry.fields.end()) return;
    offsets = std::move(found->second);
    registry.fields.erase(found);
  }
  // The registry lock is released first: a final count drops storage, which takes
  // the shared-control lock, and the sweep already holds the heap lock.
  for (uint32_t offset : offsets) {
    void* value = nullptr;
    std::memcpy(&value, static_cast<unsigned char*>(payload) + offset,
                sizeof(void*));
    if (value != nullptr) nrq_memory_shared_release(value);
  }
}"""),
])

print("runtime patched")
