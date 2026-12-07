import io
import sys

src, dst = sys.argv[1], sys.argv[2]
s = io.open(src, encoding='utf-8', newline='').read()
s = s.replace(chr(13) + chr(10), chr(10))
assert 'AO_TRACE' not in s
s = s.replace("""void publish_tlab_locked(MutatorState& mutator) {
  ObjectHeader* header = mutator.pending_objects;""", """void publish_tlab_locked(MutatorState& mutator) {
  const auto trace_start = std::chrono::steady_clock::now();
  size_t trace_count = 0;
  ObjectHeader* header = mutator.pending_objects;""", 1)
s = s.replace("""  while (header) {
    ObjectHeader* next = header->tlab_next;""", """  while (header) {
    ++trace_count;
    ObjectHeader* next = header->tlab_next;""", 1)
marker = "  flush_mutator_accounting_locked(mutator);\n  mutator.pending_objects = nullptr;"
assert marker in s
s = s.replace(marker, """  if (trace_count > 1000) {
    const double elapsed = std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - trace_start)
                               .count();
    std::fprintf(stderr, "AO_TRACE publish n=%zu ms=%.3f\\n", trace_count,
                 elapsed);
  }
  flush_mutator_accounting_locked(mutator);
  mutator.pending_objects = nullptr;""", 1)
io.open(dst, 'w', encoding='utf-8', newline='').write(s)
print("wrote", dst)
