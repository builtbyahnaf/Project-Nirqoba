import io

def edit(path, pairs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in pairs:
        if s.count(old) != 1:
            raise SystemExit('%s: expected one match, found %d for %r' %
                             (path, s.count(old), old[:120]))
        s = s.replace(old, new, 1)
    io.open(path, 'w', encoding='utf-8', newline='').write(
        s.replace('\n', '\r\n') if crlf else s)
    print('updated', path)

def append(path, text):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n').rstrip('\n') + text
    io.open(path, 'w', encoding='utf-8', newline='').write(
        s.replace('\n', '\r\n') if crlf else s)
    print('appended', path)

edit('CMakeLists.txt', [
    ('project(nirqoba VERSION 0.401.0 LANGUAGES C CXX)',
     'project(nirqoba VERSION 0.403.0 LANGUAGES C CXX)'),
    ('set(NIRQOBA_VERSION_LABEL "0.401-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.403-beta")'),
])

entry = '''## Version 0.403-beta (working build)

### Summary of Changes (since `0.401-beta`):

*Opened when the owned-pointer type learned which runtime domain releases it.*

- **Resource domains live in the type.** `owned file ptr byte` now builds an
  `OwnedPointer` type that carries its `resource_domain`, so equality, mangling and
  lowering distinguish a file handle from a socket handle without a side table.
- **Construction checks the producer's cleanup domain.** A resource field accepts
  only a value that owns the same domain, a plain `owned ptr T` field rejects
  resource handles, and mismatches are diagnosed at the field initializer.
- **Destruction is domain-specific and null-safe.** `aggregate.owned_drop` calls
  `file.close`, `socket.close`, `mutex.destroy`, `memory.unmap_file` or
  `memory.secure_release` for each field, exactly once, in reverse declaration
  order, recursing through nested aggregates. Zeroed `uninit` slots hold null,
  which every destructor ignores.
- **Moves and reinitialization keep their existing rules.** Resource fields are
  move-only, a transfer invalidates the source, and a field can be reinitialized
  only after a move and only from the same domain.
- **Phase 1 closes.** All five domains are covered, and the deliberate
  conservative restriction on overwriting a partially initialized nested
  aggregate is unchanged.

The socket runtime remains unlinked in this phase, so socket fields are covered by
the semantic-check suite while the other four domains also build, link and run.

'''
edit('docs/VERSION_LOG.md', [
    ('---\n\n## Version 0.401-beta (working build)',
     '---\n\n' + entry + '## Version 0.401-beta (working build)'),
])

edit('docs/memory/management.md', [
    ('This currently covers supported aggregate ownership (including nested owned arrays), not arbitrary native resource pointer fields.',
     'This covers supported aggregate ownership, including nested owned arrays and resource-domain pointer fields.'),
    ('Owned, shared, and borrowed raw pointers cannot be embedded in aggregate fields because fields do not yet declare an ownership contract. GC-managed and raw pointer fields remain non-owning.',
     'Struct fields declare their ownership contract: `owned`, `owned <resource>`, `shared`, `borrow` and `borrow mut`. GC-managed and unqualified raw pointer fields remain non-owning.'),
])

append('docs/memory/management.md', '''

## Resource-domain owned fields (0.403-beta)

`owned file ptr byte`, `owned socket ptr byte`, `owned mutex ptr byte`,
`owned mapping ptr byte` and `owned secure ptr byte` declare fields whose release
belongs to a runtime domain. The parser records the domain on the owned-pointer
type itself, so construction, equality, mangling and lowering all see it; no
side table can drift from the field type.

Construction accepts only a value whose cleanup is the field's domain: a fresh
domain producer, a matching owned local, or a matching resource field. A plain
`owned ptr T` field rejects resource domains because its destructor is
`memory.deallocate`, and a domain field rejects raw memory. Reinitialization
follows the existing owned-field rule: the field must be moved on every path,
and the replacement must own the same domain.

`aggregate.owned_drop` walks fields in reverse declaration order and, for a
domain field, calls the matching runtime destructor instead of unregistering a
GC root and deallocating. Every destructor accepts null, so untouched `uninit`
slots and moved-out fields are safe. Nested aggregates recurse before the
enclosing field is released; each handle is released once.
''')

edit('project_context/Pre-MMM_ROADMAP.md', [
    ('nested completion propagation in `0.401-beta`. Resource-domain owned fields remain open.',
     'nested completion propagation in `0.401-beta`, and resource-domain owned fields\n  with per-domain destruction in `0.403-beta`.'),
    ('- [ ] Implement field-level move operations with source invalidation.',
     '- [x] Implement field-level move operations with source invalidation. (0.390-beta)'),
    ('- [ ] Implement safe field reinitialization after a move.',
     '- [x] Implement safe field reinitialization after a move. (0.390-beta)'),
    ('- [ ] Implement correct partial initialization and partial destruction.',
     '- [x] Implement correct partial initialization and partial destruction. (0.396-beta through 0.401-beta)'),
    ('- [ ] Support native-resource fields without allowing generic deallocation to destroy the wrong resource type.',
     '- [x] Support native-resource fields without allowing generic deallocation to destroy the wrong resource type. (0.403-beta)'),
    ('- [ ] Preserve existing whole-aggregate move behavior.',
     '- [x] Preserve existing whole-aggregate move behavior. (Unchanged; covered by the move/copy suites through 0.403-beta)'),
    ('**Completion:** Aggregate ownership and destruction are deterministic, including partial moves and reinitialization.',
     '**Completion:** Phase 1 is complete at `0.403-beta`. Aggregate ownership and destruction are deterministic, including field-level moves, reinitialization, partial initialization, nested destruction and all five resource domains.'),
])

edit('reports/pre-mmm/phase-01.md', [
    ('**Status:** In progress\n**Version:** 0.401-beta',
     '**Status:** Complete\n**Version:** 0.403-beta'),
    ('- Owned arrays as struct fields work (parser capability from 0.384).',
     '''- Resource-domain owned fields (`owned file ptr byte`, `owned socket ptr byte`,
  `owned mutex ptr byte`, `owned mapping ptr byte`, `owned secure ptr byte`) carry
  their domain on the owned-pointer type. Construction requires a matching
  producer, moves invalidate the source, reinitialization requires a prior move
  and the same domain, and `aggregate.owned_drop` calls the domain destructor in
  reverse declaration order, recursing through nested aggregates (0.403-beta).
- Owned arrays as struct fields work (parser capability from 0.384).'''),
    ('''## Open

- `shared` pointer fields: need reference-count release at field destruction.
- Resource-domain owned fields (`owned file ptr byte`): need per-domain cleanup
  (file.close, socket.close, mutex.destroy, ...) carried into lowering.
- `uninit` partial initialization and partial destruction.
- Whole-aggregate moves already work; field-level moves and reinitialization verified.''',
     '''## Open

- None for Phase 1. Ownership contracts, field moves, reinitialization, partial
  initialization, recursive destruction and resource-domain fields are implemented
  and covered by the suites below.'''),
])

append('reports/pre-mmm/phase-01.md', '''

Resource-domain field coverage (0.403-beta):

- `positive/resource_fields_all`: all five domains in one aggregate type, checked.
- `positive/resource_fields_runtime`: file, mutex, mapping and secure fields
  constructed, used and released by scope exit.
- `positive/resource_fields_nested`: nested aggregate releases secret and mutex
  before the enclosing file handle.
- `positive/resource_field_reinit`: a moved-out file field is reinitialized from a
  fresh handle.
- `negative/resource_field_domain_mismatch`: a file field rejects a socket handle.
- `negative/resource_field_plain_owned`: a plain owned pointer field rejects a
  file handle.
- `negative/resource_field_use_after_move`: reading a field after transferring it
  to an owning parameter is rejected.
- `negative/resource_field_direct_assign`: assigning a live resource field without
  a prior move is rejected.
''')

print('docs patch complete')
