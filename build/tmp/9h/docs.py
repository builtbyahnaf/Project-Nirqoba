import io

p = "docs/memory-model/cdmm.md"
raw = io.open(p, encoding="utf-8", newline="").read()
s = raw.replace("\r\n", "\n").rstrip("\n")
s += """

### Pools reuse slots, so their teardowns run on release

An arena keeps its records until the chunk goes, because an arena never hands the
same address out twice. A pool does: the slot goes back on the free list and the
next allocation receives it, so a record that outlived its object would destroy the
next occupant's fields. The registry is therefore per object, not per pool:

```
%4 = call ptr @nrq_cdmm_pool_allocate(ptr %1)
%5 = getelementptr { ptr, i64, i64 }, ptr %4, i32 0, i32 0
%6 = ptrtoint ptr %5 to i64
%7 = or i64 %6, 3                     ; kind 3 = nrq_array_free
%8 = inttoptr i64 %7 to ptr
%9 = call i32 @nrq_cdmm_pool_register_teardown(ptr %1, ptr %4, ptr %8)
```

The pool consumes the records registered for an object when that object is
released, before the slot is poisoned and put back on the free list, and it consumes
every remaining record when the pool is reset or destroyed - a pool that died with
live slots would otherwise leak exactly the buffers those objects owned. The
`context` encoding is the arena's: the field's pointer-word address with the release
kind in the two low bits, read by `nrq_cdmm_release_managed_field`.

### A dynamic array is a field

A `dynamic_array<T>` field owns its buffer, and both halves of the machinery above
can name its release, so the field is admitted. Its release kind is 3, and
`nrq_array_free` reclaims the buffer while the array's own three-word header lives
in the aggregate that holds it.
"""
io.open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", "\r\n") + "\r\n")

p = "docs/VERSION_LOG.md"
raw = io.open(p, encoding="utf-8", newline="").read()
s = raw.replace("\r\n", "\n")
entry = """## Version 0.651-beta

### Summary of Changes (since `0.647-beta`)

Phase 9 closes with the last two pieces: a dynamic array is a legal aggregate field,
and a pool runs the same field teardowns an arena runs. Release label `+0.004`
(`0.647-beta` -> `0.651-beta`) per the three-upgrade rule.

#### Dynamic array fields

- Sema no longer refuses a `dynamic_array<T>` field. Its release is kind 3
  (`nrq_array_free`), so an aggregate holding one has a teardown both halves of the
  machinery can name: the binding-level field destruction from the previous phase
  and the arena or pool registry.
- `struct AstNode { dynamic_array<int> children; owned ptr AstNode next; }` is arena
  storage, and a three-node chain reclaims all three buffers when the arena dies.

#### Pool teardown registry

- `CdmmPool` keeps a per-object record list. `nrq_cdmm_pool_register_teardown`
  registers one, a slot release runs and consumes that object's records before the
  slot is poisoned and put back on the free list, and reset or destroy runs every
  remaining record before the chunks go.
- The record is keyed by the object, not the slot: a pool hands the same address out
  again, so an inherited record would destroy the next occupant's fields.
- The lowering registers at the pooled allocation with the same encoded context the
  arena uses, so one runtime destructor serves both strategies.

#### Tests

- `positive/arena_array_field_ast` builds a three-node AST whose nodes own dynamic
  arrays and proves three live buffers before the arena dies and none after it.
- `CdmmPoolTest.RegisteredFieldTeardownRunsWhenTheSlotIsReleased` and
  `RegisteredFieldTeardownRunsForLiveSlotsOnPoolDestroy` prove the pool half
  directly: a released slot reclaims its field, the reused slot inherits nothing,
  and a pool that dies with live slots still reclaims all three.

---

"""
s = s.replace("## Version 0.647-beta", entry + "## Version 0.647-beta", 1)
io.open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", "\r\n"))

p = "CMakeLists.txt"
raw = io.open(p, encoding="utf-8", newline="").read()
io.open(p, "w", encoding="utf-8", newline="").write(
    raw.replace('set(NIRQOBA_VERSION_LABEL "0.647-beta")',
                'set(NIRQOBA_VERSION_LABEL "0.651-beta")'))
print("docs and version written")
