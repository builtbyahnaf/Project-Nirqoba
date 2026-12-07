import io

p = "docs/memory-model/cdmm.md"
raw = io.open(p, encoding="utf-8", newline="").read()
s = raw.replace("\r\n", "\n").rstrip("\n")
s += """

### Managed fields in arena storage

An arena releases a chunk, so a payload that owns storage of its own cannot be
reclaimed by dropping the chunk alone: the chunk frees the node, and the node's
buffer would leak. The arena therefore keeps a teardown registry, and a payload
with managed fields registers one record per field when it is allocated:

```llvm
%4 = call ptr @nrq_cdmm_arena_allocate(ptr %1, i64 32, i64 8)
%5 = getelementptr { ptr, ptr }, ptr %4, i32 0, i32 0
%6 = ptrtoint ptr %5 to i64
%7 = or i64 %6, 1
%8 = inttoptr i64 %7 to ptr
%9 = call i32 @nrq_cdmm_arena_register_teardown(ptr %1, ptr %4, ptr %8)
```

The compiler knows where the field's pointer word sits and the object's address is
the allocation's result, so registration follows the allocation rather than riding
on it. `context` is the field's pointer-word address with the release *kind* in the
two low bits - the address is at least eight-byte aligned, so the kind fits without
displacing a bit of it: 1 is `nrq_ffi_free`, 2 is `nrq_file_text_release`, 3 is
`nrq_array_free`. One runtime destructor reads that encoding, which is why no
function pointer crosses the boundary and no thunk has to be generated per payload.

`nrq_cdmm_arena_destroy` runs the records in reverse allocation order while every
chunk is still mapped, and only then releases the chunks. A node allocated three
times therefore registers three teardowns from one site - the site is in the
recursive activation, not in the caller - and a three-node chain releases three
buffers before the chunk that held them goes away.

A registered field that was never written holds null, and the destructor treats
null as nothing to do, so a partially built chain is as safe as a complete one.

#### What the arena still refuses

A `shared` field is a reference count, not storage: no chunk release can decrement
it, and there is no field teardown to name. A bare `string` is a view of someone
else's buffer, a fixed owned array has no registry kind, and a resource handle
names a runtime destructor of its own. Payloads holding any of those keep the
collector, and an explicit allocation of one is still refused with `NRQ3015`.
"""
io.open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", "\r\n") + "\r\n")

p = "docs/VERSION_LOG.md"
raw = io.open(p, encoding="utf-8", newline="").read()
s = raw.replace("\r\n", "\n")
entry = """## Version 0.647-beta

### Summary of Changes (since `0.640-beta`)

Aggregates own their fields now, and the arena keeps a teardown registry, so a
payload that holds owned text or a container can live in a chunk without leaking
the storage its fields own. Release label `+0.007` (`0.640-beta` -> `0.647-beta`)
per the three-upgrade rule.

#### An aggregate owns its fields

- Packing a managed value into a struct literal moves the release into the
  aggregate: the literal records which field owns storage and which release that
  field needs, and a named owner that moves into the field stops cleaning itself up.
  Before this, `Holder { name: get_c_string() }` emitted the call and never freed
  the resulting buffer.
- Destruction of an aggregate is one release per managed field, and never a release
  of the aggregate itself: the binding owns the memory, the fields own what is
  inside. The release is the one the producing value needed, so a buffer C handed
  over keeps `nrq_ffi_free` while a buffer the language allocated gets
  `nrq_file_text_release`.

#### Arena-registered field teardowns

- `nrq_cdmm_arena_register_teardown(arena, object, context)` records a field's
  release on an object the arena already handed out. The runtime's existing
  destructor list runs the records in reverse allocation order on reset and
  destroy, before any chunk is released.
- `nrq_cdmm_release_managed_field` is the one destructor the records name: it
  decodes the field's pointer-word address and the release kind from `context`,
  loads the word, and does nothing when it is null. No function pointer crosses the
  boundary and no per-payload thunk is generated.
- The lowering registers one record per managed field at the arena allocation, with
  the field address computed by the compiler and the kind taken from the release
  the literal recorded.

#### Arena eligibility

- A payload may hold `string_owned` or `dynamic_array<T>` now: both have a release
  the registry can name, so `struct AstNode { string_owned identifier; owned ptr
  AstNode next; }` is arena storage and a three-node chain costs one create and one
  destroy. `shared` fields, bare `string`, fixed owned arrays and resource handles
  still keep a payload with the collector.

#### Tests

- `positive/arena_hybrid_payload_ast` builds a three-node AST in one arena and
  asserts one create, one destroy, one arena allocate, no general allocator and one
  registered teardown whose kind is the FFI deallocator.
- `positive/arena_hybrid_payload_text` runs the same shape with language-allocated
  text and proves three live buffers before the arena dies and zero after it: the
  registered teardowns are what reclaimed them.
- `positive/struct_owned_field_release` keeps the aggregate half visible: an extern
  string held in a struct field is released exactly once, at scope exit.
- `cli/inspect_cdmm_owned_string_payload` now refutes a payload holding a `shared`
  token, which the arena still refuses.

---

"""
s = s.replace("## Version 0.640-beta", entry + "## Version 0.640-beta", 1)
io.open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", "\r\n"))

p = "CMakeLists.txt"
raw = io.open(p, encoding="utf-8", newline="").read()
io.open(p, "w", encoding="utf-8", newline="").write(
    raw.replace('set(NIRQOBA_VERSION_LABEL "0.640-beta")',
                'set(NIRQOBA_VERSION_LABEL "0.647-beta")'))
print("docs and version written")
