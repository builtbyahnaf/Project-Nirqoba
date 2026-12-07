import io
p='runtime/src/gc.cpp'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
def j(lines): return nl.join(lines)

# rounding helper before take_free_span_locked
anchor = j([
"// First-fit reuse of reclaimed space. The scan visits pages in allocation order",
])
assert s.count(anchor)==1
helper = j([
"// A reservation is charged to its page in full, so ending it part way through an",
"// object leaves a remainder that no allocation of that size can use - up to a",
"// whole slab for a payload close to the slab size. Grants are therefore cut to a",
"// whole number of objects, and everything past the last one stays free space in",
"// the page, where a smaller object can still have it.",
"size_t whole_object_grant(size_t grant, size_t span) {",
"  if (span == 0) return grant;",
"  const size_t whole = (grant / span) * span;",
"  return whole != 0 ? whole : grant;",
"}",
"",
])
s = s.replace(anchor, helper + anchor, 1)

# take_free_run_locked signature + grant
old = j([
"GcPage* take_free_run_locked(size_t desired, size_t minimum, size_t& offset,",
"                             size_t& granted) {",
"  if (desired == 0 || minimum == 0 || minimum > desired ||",
"      total_free_spans == 0)",
"    return nullptr;",
])
assert s.count(old)==1
s = s.replace(old, j([
"GcPage* take_free_run_locked(size_t desired, size_t minimum, size_t multiple,",
"                             size_t& offset, size_t& granted) {",
"  if (desired == 0 || minimum == 0 || minimum > desired ||",
"      total_free_spans == 0)",
"    return nullptr;",
]), 1)

old = j([
"      const size_t candidate_before = candidate.span;",
"      unretire_page_locked(*page);",
"      const size_t span = std::min(candidate.span, desired);",
"      offset = candidate.offset;",
])
assert s.count(old)==1
s = s.replace(old, j([
"      const size_t candidate_before = candidate.span;",
"      const size_t span = whole_object_grant(std::min(candidate.span, desired), multiple);",
"      if (span < minimum) continue;",
"      unretire_page_locked(*page);",
"      offset = candidate.offset;",
]), 1)

# take_free_runs_locked signature + per-run grant
old = j([
"size_t take_free_runs_locked(size_t minimum, size_t byte_budget, size_t max_runs,",
"                             GcPage*& page, GcPage::FreeSpan* out) {",
])
assert s.count(old)==1
s = s.replace(old, j([
"size_t take_free_runs_locked(size_t minimum, size_t byte_budget, size_t max_runs,",
"                             size_t multiple, GcPage*& page,",
"                             GcPage::FreeSpan* out) {",
]), 1)

old = j([
"    const size_t grant = std::min(run.span, kGcTlabBytes);",
"    if (taken != 0 && taken_bytes + grant > byte_budget) break;",
])
assert s.count(old)==1
s = s.replace(old, j([
"    const size_t grant =",
"        whole_object_grant(std::min(run.span, kGcTlabBytes), multiple);",
"    if (grant < minimum) continue;",
"    if (taken != 0 && taken_bytes + grant > byte_budget) break;",
]), 1)

# take_run lambda passes the object span as the multiple
old = j([
"    GcPage* reused =",
"        take_free_run_locked(kGcTlabBytes, wanted_minimum, run_offset, run_span);",
])
assert s.count(old)==1
s = s.replace(old, j([
"    GcPage* reused = take_free_run_locked(kGcTlabBytes, wanted_minimum,",
"                                          minimum_span, run_offset, run_span);",
]), 1)

# batch caller
old = j([
"  const size_t taken = take_free_runs_locked(",
"      minimum_span, byte_budget, MutatorState::kSpareRunCapacity, page, runs);",
])
assert s.count(old)==1
s = s.replace(old, j([
"  const size_t taken = take_free_runs_locked(",
"      minimum_span, byte_budget, MutatorState::kSpareRunCapacity, minimum_span,",
"      page, runs);",
]), 1)

# page-tail reservation charges whole objects
old = j([
"  const size_t reserve = std::min(kGcTlabBytes, available);",
"  if (reserve < minimum_span) return false;",
])
assert s.count(old)==1
s = s.replace(old, j([
"  const size_t reserve =",
"      whole_object_grant(std::min(kGcTlabBytes, available), minimum_span);",
"  if (reserve < minimum_span) return false;",
]), 1)
io.open(p,'w',encoding='utf-8',newline='').write(s)
print('u4 done')
